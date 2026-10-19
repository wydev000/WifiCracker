# 猜密码功能横向对比：WifiTools（本仓库）vs WiKey 跑包工具

> 对比对象：`X:\Code\WiKeyCrackTool\CrackTool_python` 的「网卡猜密码」模块
> 对比基准：本仓库 `src/online/`（OnlineGuessRunner 等 12 个文件）+ `ui/OnlineGuessPage.qml`
> 结论日期：2026-10-19
>
> 阅读方式：第 0 节看结论，第 4 节看我们缺什么，第 5 节看该抄什么。
> **实施状态：已按 §5/§7 全部落地（2026-10-19），含 P1-1 多网卡并行与 P2-10 诊断文件；`ctest` 39/39 通过，`AGENTS.md` 与 `doc/CHANGELOG.md` 已同步。**
> 附录 A 是逐条证据（文件:行号），附录 B 是**对方也别照抄**的部分。

---

## 0. 结论摘要

两边做的是同一件事（用本机无线网卡对一组 SSID 逐个试字典口令），但**工程假设完全不同**：

| | WiKey | WifiTools（我们） |
|---|---|---|
| 单次尝试靠什么判定 | WLAN 原生通知 + 三要素核验 | `netsh` 轮询 + SSID/state 两要素 |
| 多网卡 | 每卡一个线程，目标分派，**真并行** | 同一组合内**串行轮试**各卡 |
| 结果状态 | 9 态（等待/正在试/已找到/没试出来/待重试/目标不可用/配置不匹配/暂不支持/安全信息未确认/试连异常） | 2 态（连上 / 没连上） |
| 进度模型 | **每个 BSSID 一个游标** | 全局单一组合计数器 |
| 不确定结果 | 有专门通道（parked / indeterminate），游标不推进 | 一律记「已试」，永不重试 |
| 持久化 | 原子写 + 主副本 + 镜像 + previous 回滚 + 损坏拒跑 | 就地截断覆盖，损坏静默当空 |
| 字典 | 流式，O(1) 内存 | 全量载入内存，2M 条封顶 |

**一句话总结**：我们把「能跑通的路径」做完了，对方把「跑不对的时候怎么办」做完了。

六个最该立刻修的（详见 §4 P0）：

1. **取消/瞬时故障会把候选密码永久吞掉**（`didTry` + `markAttempted` 语义错误）；
2. **成功判定不可靠**——只看 `SSID + connected`，同 SSID 多 BSSID 或本机已有配置都会误判；
3. **会删掉用户自己的无线配置**——profile 名就是 SSID，先 `delete profile` 再写入（且失败路径还会残留我们的）；
4. **企业级/OWE/未知安全类型会被当成 WPA2-PSK 盲猜整本字典**，最后给出「没试出来」这个**错误结论**
   （`classify()` 写好了但从未接线；详见 P0-5 / P0-5b）；
5. **已试/已破解/已存密码按 SSID 聚合**，同名不同 AP 互相污染 → 换一个同名 WiFi 就一条都不真试
   （P0-6，中国环境下 CMCC/ChinaNet/TP-LINK 遍地重名，这条实际杀伤面很大）。

**现状量级（实测推导，见 §3.1）**：单次失败组合典型 ≈ 14 秒（1 张网卡）。1000 条字典 × 3 个 WiFi = 3000 组合 ≈ **11.7 小时**；换 2 张网卡按当前**串行**实现 ≈ **23 小时**（是乘不是除）。这是评估优先级时最该记住的数字。

> 📌 **本报告经过三轮排查**（人工通读 + 两次独立源码审计）。
> 第一轮漏掉的、后来补上的重点有：`classify()` 死代码（P0-5）、SSID 当身份（P0-6）、
> 进度双计数器（P1-6）、日志分级失效（P2-23）。
> 其中 P0-5 曾在本报告初稿里被**错列为我们的优势**，已在 §6 标注纠正。

---

## 1. 对比范围与文件对应

| 能力 | WiKey | WifiTools |
|---|---|---|
| 编排/状态机 | `modules/wifi_guess_services/service.py` (898 行) | `src/online/OnlineGuessRunner.cpp` (1098 行) |
| 单次尝试 + 结果分类 | `candidate_trials.py` + `platform_services/windows_wifi.py` + `windows_wlan_notifications.py` | `tryCombo()` / `waitConnected()` + `NetshClient` |
| 多卡分派 | `assigner.py` | 无（组合内 for 循环轮试） |
| 字典流 | `dict_stream.py` | 全量 `std::vector<std::string>` |
| 进度存储 | `guess_store.py` + `crack_services/atomic_json.py` | `writeProgress()` 内联 JSON |
| 设置 | `settings.py` | `AppConfig` 的 `online*` 字段 |
| 诊断 | `diagnostics.py` | 只有 `logMessage` |
| 界面 | `main_pages/wifi_guess/page.py` (1141 行) | `ui/OnlineGuessPage.qml` (803 行) |
| 测试 | 112 个用例（`test_scan_contracts.py` 71 + `test_candidate_progress.py` 41） | 20 个 C++ + 11 个 QML |

---

## 2. 架构总览

### 2.1 WiKey

```
WifiGuessService(QObject)          ← 唯一可变状态持有者
  ├─ _records{bssid → record}      ← 权威进度账本（游标/tried/total/pending/status/result_file）
  ├─ snapshot: GuessSnapshot       ← 不可变 UI 投影，整体替换，0.5s 节流
  ├─ 线程：wifi-adapters / wifi-scan / wifi-guess-{guid} × N
  └─ 信号：snapshotChanged / messageGenerated / passwordFound / adaptersChanged / activityChanged
```

要点：**界面上永远拿不到可变对象**；后台只发信号，绝不弹窗；每个网卡一个线程，线程名参与生命周期判断。

### 2.2 WifiTools

```
OnlineGuessRunner(QObject, QML_ELEMENT)
  ├─ m_mutex + m_config            ← 配置
  ├─ 单个 m_worker (std::thread)   ← 全部逻辑串行
  ├─ m_done / m_total / m_cracked  ← 全局计数
  └─ 信号：logMessage / progressChanged / guessStatusChanged / networkCracked / attemptFinished / finished
```

要点：**单线程串行**，多网卡只是组合内的一个 for 循环。这套骨架照抄自 `PipelineRunner`（离线跑包），对离线跑包是对的，对在线猜密码不是——离线跑包的多设备是 hashcat 自己在内部并行，在线猜密码的多网卡必须由我们并行。

---

## 3. 逐项对比

### 3.1 连接判定机制（最根本的差异）

**WiKey：profile 用 netsh 建，连接与结果用 WLAN API 原生通知。**

```
写入 %TEMP%\WiKey-<uuid20>.xml
  → netsh wlan add profile           (超时 10s)
  → WlanRegisterNotification(ACM|MSM)  ← 先注册，后连接
  → WlanConnect(指定单 BSSID)
  → 等通知（timeout_s，默认 8s；一旦开始关联再给 30s 认证预算）
  → 三要素核验：SSID + **本次唯一 profile 名** + **期望 BSSID**
  → finally: netsh wlan delete profile name=<uuid名>  (cancel=None，取消也要清)
```

判定规则极严：

- 只有 `KEY_MISMATCH` **且** 失败 BSSID 等于期望 BSSID → 才敢说「密码错」；
- `PSK_MISMATCH_SUSPECTED` → 一律「未确认」；
- 没收到通知 → 重读网卡状态：匹配本次试验则算成功，有别的 SSID 连着则「无法判定」，否则「未确认」；
- 同一个 `0x2800B`，**已关联**读作「配置不匹配」，**未关联**读作「目标暂时不可用」。

**WifiTools：`netsh` 五连 + 轮询。**

```
disconnect → delete profile name=<ssid> → 写 XML → add profile → connect
  → 每秒 show interfaces 轮询，直到 state==connected && ssid==目标（12s 上限）
```

判定规则只有一个布尔：`e.name == want && e.ssid == ssid && isConnectedState(e.state)`（`OnlineGuessRunner.cpp:517`）。

**差距与后果：**

| 场景 | WiKey | 我们 |
|---|---|---|
| 同 SSID 多 BSSID（mesh / 双频同名） | 指定 BSSID，连错就判失败 | 连到任意一台都算成功 → **误报** |
| 本机原本就自动连着该 SSID | 已连接 → `PROFILE_MISMATCH`，拒绝判定 | `state==connected && ssid==目标` → **立刻误判成功** |
| 驱动/系统静默失败 | 有具体 reason code（key mismatch / 密钥交换超时 / 关联超时） | 只能看到一个超时 |
| 单次尝试的子进程开销 | 1 次 add + 1 次 delete | **5 次 netsh 进程**（disconnect/delete/add/connect/show×N） |

**我们单次失败组合的真实开销（本机实测 `netsh` 每次约 105 ms，5 次平均）**：

| 阶段 | 进程数 | 典型 | 最坏 |
|---|---|---|---|
| `disconnect` | 1 | 0.1 s | 0.1 s |
| `waitDisconnected`（超时 5 s，轮询 0.5 s；SSID 一空即返回） | 1~10 | 0.1 s | 5.0 s |
| `delete profile` | 1 | 0.1 s | 0.1 s |
| `add profile` | 1 | 0.1 s | 0.1 s |
| `connect` | 1 | 0.1 s | 0.1 s |
| `waitConnected`（超时 12 s，轮询 1 s，**跑满预算**） | ~12 | 13.3 s | 13.3 s |
| **合计** | **~17~26** | **≈ 14 秒** | **≈ 19 秒** |

`waitConnected` 是绝对大头：错误密码必然等满 12 秒预算，再加 12 次轮询的进程开销。而 §3.2 的串行轮试把这个数字**乘以网卡数**——**2 张网卡时一个失败组合 ≈ 28 秒（典型）**。此外 `netsh` 的结构化信息全在文本里，系统一改版解析就碎。

> **建议**：不必一步到位上 WLAN API 通知（CTypes/COM 封装成本高），但**三要素核验是必须补的**：把 profile 改成唯一名，成功判定加上 `profile 名 == 本次 profile 名`。

### 3.2 多网卡调度

**WiKey：** 开始前一次性分派（constrained-first + 最小负载 + 最强信号 tiebreak），每卡一线程跑自己的目标队列，一卡同时只处理一个候选。不适配任何卡的目标兜底给最空闲的卡，并提示「N 个 WiFi 换了卡试」。

**我们：** `for (const auto& nic : cfg.interfaces)`（`OnlineGuessRunner.cpp:598`）——**同一个密码依次在每张卡上试一遍**。

后果很直接：2 张网卡时，一个必然失败的组合要付 2 次「断开 + 12 秒超时」≈ 25 秒；而且第二张卡对同一个 SSID 大概率也是同一个结果（除非信号原因）。**网卡越多越慢**，这与「多网卡提效」的用户预期正好相反。WiKey 是网卡越多越快（近似线性）。

若想保留现有骨架、只做低风险改造，最小可行方案是：**把「同一密码轮试多卡」改成「按目标分派到不同卡，各卡并行」**——但这就等于重写 `run()`，见 §7 路线建议。

### 3.3 候选来源与内存模型

| | WiKey | 我们 |
|---|---|---|
| 读取方式 | 生成器按行号流式读，O(1) 内存 | 启动时全量读入 `std::vector<std::string>` |
| 规模上限 | 无（受磁盘限制） | 200 万条，超出静默截断（`:771`） |
| 去重 | 无（同一密码出现两次就试两次） | 有，全字典去重（`:925-937` 的 `unionSeen`） |
| 编码 | **严格 UTF-8**，非 UTF-8 直接报错 | UTF-8 优先、GBK 回退归一化（`:76-87`） |
| 指纹 | `文件名:大小:mtime` 的 SHA-256 | **字典内容**的 SHA-1 |

我们赢编码（中文用户 GBK 字典很常见，WiKey 这块会直接「字典不可读」）。我们输内存：200 万条 × (string 24~32B + 堆分配) 再加去重 `unordered_set`，实测数亿字节量级；而所谓「上限」是**静默截断**——用户以为跑了 300 万条，实际只跑了 200 万条。

### 3.4 结果状态机

WiKey 把「没试出来」拆成 7 种互不相同的结局，每种给不同建议：

| 状态 | 含义 | 用户该做什么 | 游标 |
|---|---|---|---|
| `success` | 已找到 | — | 推进 |
| `failed` | 字典跑完没中 | 换字典 | 到头 |
| `unavailable` | 目标暂时不可用 | 等会儿再试 | **不推进** |
| `mismatch` | 配置不匹配（如已连着该 SSID） | 改设置 | 不推进 |
| `security-unavailable` | 没读到认证/加密方式 | 重扫 | 不推进 |
| `unsupported` | 企业版/OWE/不支持的加密 | 换目标 | 不推进 |
| `error` | 真实故障（网卡消失、写盘失败） | 看诊断/换硬件 | 不推进 |
| `retry` | 还有密码待重试 | 再跑一次 | 到头但有待办 |

我们只有「连接成功」与「连接失败」两个出口，全部归到「已试跳过」。用户看到的日志是「连接失败：xxx 未确认连接」，这句话既不说是不是密码错，也不说该不该重试。

### 3.5 进度与断点模型

**WiKey：每个 BSSID 一条记录**：

```
{bssid, ssid, status, dict_fp, dict_index, line_offset, tried, total,
 indeterminate, pending, result_file}
```

好处：
- 多目标互不干扰——加一个 WiFi 不会让别的 WiFi 的进度失效；
- 每个目标可以停在不同位置；
- `tried/total` 能直接显示成「已试 120/5000」；
- 只存**位置**，不存密码，文件极小且与字典大小无关。

**我们：全局一个 `{fingerprint, doneCombos, total}`**（`OnlineGuessRunner.cpp:302-321`）。

问题：
- 指纹把**目标集合、字典内容、循环顺序、超时值**全部算进去 → 用户多勾一个 WiFi，**全部进度作废**；
- 无法表达「A 已经找到、B 才试到第 3 个」；
- 断点续跑靠「重放组合编号并 `continue` 跳过」（`:975-979`），组合编号一旦变化就错位。

### 3.6 不确定结果与重试

**WiKey 有三层：**

1. **原地重试**：`TARGET_UNAVAILABLE` 同一密码原地再试，最多 3 次，间隔 2 秒，游标不推进；
2. **parked 目标**：仍不可用 → 标记 `unavailable`，本轮最后**再回访一次**，还不行的记「本次不再处理，下次从当前位置继续」；
3. **pending 区间**：`(dict_index, start, end)` 的有界重试队列（上限 4096 段，相邻自动合并，纯函数，可单测），先跑新候选、后跑重试。

> ⚠️ 诚实说明：WiKey 的 `add_pending()` **在生产代码里没有任何调用者**（只有单测在用），实际「不确定」走的是 `indeterminate` 计数器 + 游标推进。也就是说**第 3 层是设计完但没接线的半成品**，第 1、2 层是真的。

**我们：一层都没有。** `tryCombo` 返回布尔，失败即 `markAttempted`，永久跳过。10 秒超时、网卡瞬时断开、驱动重载，都会永久吞掉一个候选密码——而且这个「已试」还会跨次生效。

### 3.7 节流与退避

| | WiKey | 我们 |
|---|---|---|
| 尝试间隔 | `interval_s`，默认 **3 秒**，1~10 可调；<2 秒时警告「容易被路由拉黑」 | **无任何间隔**，连打 |
| 原地重试间隔 | 2 秒 | 无重试 |
| 「失败退避」档位 | 有下拉（弱/中/强）→ **但参数传进 `run_trials` 后完全没用到** | 无 |
| 进度信号节流 | 0.5 秒，状态变化时强制发 | 按百分比整数变化节流（`m_statusCachePct`） |

我们的行为是「一次失败立刻下一次」，在真实 AP 上很容易触发防护/限流（表现为「全都连不上」），而用户完全看不出是这个原因。

### 3.8 持久化健壮性

| | WiKey | 我们 |
|---|---|---|
| 写文件方式 | `mkstemp` + `fsync` + `rename` 原子替换 | `QFile::WriteOnly \| Truncate` 就地覆盖 |
| 备份 | 主副本 + 镜像 + `.previous.json` + `.recovery.json`，按 `revision` 取最新 | 无 |
| 损坏处理 | **拒绝启动**并保留原文件（`_store_broken`） | **静默当空**（`return;`） |
| 保存失败 | 返回 `False`，调用方**停止该网卡队列**，绝不谎报「进度已存」 | 忽略返回值 |

第三条是真实数据风险：`OnlinePasswordStore::load()` 解析失败直接 `return`，把已存密码当空；`OnlineAttemptedStore` 同理。用户看到的是「密码记录全没了」「已试记录清零了」，而且**没有任何提示**。再叠加第一条（就地截断），断电/崩溃正好落在写入中间就能稳定制造这个结果。

### 3.9 隐私

| | WiKey | 我们 |
|---|---|---|
| 日志里的密码 | 永不落盘；诊断里目标用加盐 SHA-256 占位 | 也不落盘（只记「第 k/n 个」），**这点我们做得对** |
| SSID/BSSID 打码 | 列级眼睛开关 + 全局隐私开关，`••••••` 定长不泄漏长度，tooltip 也打码 | 无 |
| 明文密码落盘 | 只写「找到的」到结果 txt，**不存已试密码** | `online_attempted.json` 是 **{SSID: [明文密码...]}**，无限增长 |
| 界面显示 | 运行中「结果」列显示正在试的密码 | 不显示 |

我们最该改的是 `online_attempted.json`：为了「跨次跳过已试」把**所有试过的明文密码**写进 JSON，还每次全量重写。字典 10 万条 × 5 目标就是 50 万条明文密码的文件，且每次尝试 O(n) 重写 → O(n²) 写放大。这个文件本身就是一份「弱口令清单」，是纯粹的隐私负债。

### 3.10 诊断

WiKey 每次异常/超时就落一个独立诊断文件：动作、目标（哈希）、原因、建议、版本、系统版本、网卡名/驱动，以及**分阶段耗时**（`capability_read_s` / `interval_wait_s` / `target_elapsed_s` / `attempts` / `same_password_retries`）。导出日志时会二次脱敏。

我们只有一行 `logMessage`。用户报「猜不动」时，我们没有任何可回传的证据——不知道卡在断开、导入 profile、还是等连接。

### 3.11 界面表达

| | WiKey | 我们 |
|---|---|---|
| 目标表列 | 状态 / SSID / BSSID / 信道 / 强度 / **网卡数** / **已试** / 加密方式 / 结果 | 勾选 / SSID / 信号 / 已破解 |
| 排序 | SSID、BSSID、强度、网卡数（数值排序） | 无 |
| 拖拽调序 | 有，且**拖动顺序就是尝试顺序** | 无 |
| 每目标状态 | 10 种文字 + 备注 | 只有绿标 |
| 已用时间 / 剩余时间 | 有（ETA 按 90 个样本窗口算） | 只有全局 ETA |
| 结果操作 | 双击复制密码、打开结果目录 | 无（密码只在 JSON 里） |
| 结果落盘 | 每个成功一个 `xxx-wifi.txt`（SSID/BSSID/密码），原子写，不覆盖 | 只写 `online_passwords.json` |

我们最缺的是**「每个 WiFi 现在到哪了」**。用户勾了 5 个 WiFi，界面只告诉他「第 3/500 个密码」——第几个 WiFi、哪个 WiFi 已经放弃、为什么放弃，全都没有。

### 3.12 测试

WiKey 的 112 个用例里，绝大多数在钉「出问题时的行为」，例如：

- 取消时**不许**跳过当前密码；
- 保存失败时**不许**说「进度已存」；
- 只有一个明确的 key mismatch **才能**判密码错；
- 未知安全类型时**一次连接都不许发起**；
- 同一 reason code 在已关联/未关联下必须读作两种意思；
- 诊断文件里**不许**出现字典词、SSID、BSSID。

我们的 20 个 C++ 用例覆盖的是「顺序正确、去重正确、续跑正确」——**正常路径**。异常路径（取消、超时、半途掉卡、写盘失败、配置损坏）几乎没有。

---

## 4. 我们的缺点（按严重度）

### P0 — 正确性，会给出错误结论或损坏用户数据

**P0-1 取消会把当前密码永久记为「已试」**
`waitConnected()` 在取消时返回 `false` → `didTry = true`（`:638`）→ 块尾 `markAttempted`（`:665`）。这个候选**没被真正验证过**，却被永久跳过。下次跑也不会再试。
WiKey 有专门测试钉住「取消不跳过当前密码」。

**P0-2 任何失败都记「已试」且永不重试——把瞬时故障当密码错误**
`:645`、`:665`。超时、网卡瞬断、驱动抖动、AP 暂时不可达，全部变成「这个密码试过了」。
在线猜密码本身就是**高丢包、高不确定**的场景，把「不确定」当「确定失败」是这类工具最典型的错误。WiKey 只有 `KEY_MISMATCH` + BSSID 匹配才敢判否。

**P0-3 成功判定不可靠，会误报「已破解」**
判定只有 `ssid + state==connected`（`:517`）。
- 本机原本就自动连着该 SSID（用户以前存过配置）→ 第一次尝试就「成功」；
- 同 SSID 多 BSSID（mesh、双频同名）→ 连到任意一台都算成功，密码可能是错的。

**P0-4 会删除并覆盖用户自己的无线配置**
`ops.deleteProfile(qSsid, qNic)`（`:599`）+ profile 名就是 SSID（`OnlineProfileXml.h:12` 注释明说）。
后果：用户机器上该 WiFi 的既有配置被删掉，再被临时密码覆盖。WiKey 用 `WiKey-<uuid>` 唯一名，并只清理自己 journal 过的。

**P0-4b 跑完/取消后可能把我们的 profile 残留下来**（P0-4 的孪生问题）
`tryCombo` 里 `addProfile` 成功后，若 `connect` 失败或被取消就 `continue` 下一张卡，
**不会 `deleteProfile`**（`:625-636`）。那个以 `<SSID>` 为名、装着错误密码的 profile 就留在系统里了。
叠加 P0-4（开跑前已删了用户的真配置），结果是**用户原来的配置没了，剩下一个我们的残留**。
WiKey 用 `finally` 无条件清理（`cancel=None`，取消也清），并额外有 `ProfileOwner` 崩溃恢复日志。

**P0-5 企业级/OWE/未知安全类型没有任何拦截，全部盲猜成 WPA2-PSK**
`AuthClass::classify()` 写好了、有单测、文件头注释还写着「Unsupported 目标 Runner 直接跳过」——
**但生产代码里从来没有调用过它**（全树只有定义与 `tests/test_online_profile_xml.cpp` 引用）。
Runner 只判 `isOpenAuth()`（`:799`），其余一律走 PSK 分支，再由 `authFromScan()`
把 `WPA2-Enterprise` 映射成 `WPA2PSK`、把 `OWE`/空串落到缺省 `WPA2PSK`。
后果：对这类网络把**整本字典跑完**（1000 条 ≈ 3.9 小时），最终报「没试出来」——
**这是一个错误结论**：密码可能在字典里，只是这种方式永远连不上。
WiKey 有专门测试 `test_unknown_or_unsupported_security_never_launches_connection`，
枚举 `("","")`、`("WPA2-Personal","")`、`("WPA2-Enterprise","CCMP")`、`("Open","None")` 等六种组合，
断言**一次 `netsh` 都不许发起**。

> ⚠️ 这条也推翻了本报告初稿 §6 把 `classify()` 列为「我们的优势」的说法——**那是错的，已更正**。
> 更要紧的是 `OnlineProfileXml.h:5-7` 的注释在描述一个**不存在的行为**，
> 会持续误导后来维护者（比缺功能更糟）。

**P0-5b 即使接上 `classify()`，中文系统仍拦不住**
`classify()` 只认 ASCII 的 `ENTERPRISE` / `EAP` / `OWE` / `WPA-NONE`（`OnlineProfileXml.h:90-95`），
而 zh-CN 的 netsh 输出是 `身份验证 : WPA2-企业`——「企业」两个字匹配不上，仍然落回 `Psk`。
更麻烦的是 `tests/data/show_networks_cn.txt` 这份「中文 golden」里身份验证值写的是**英文**
`WPA2-Personal`，**所以现有测试永远抓不到这类 locale 问题**——这也解释了它为什么一直没被发现。
修：`classify()` 补中文 token（`企业` / `802.1X` / `开放式`），并且**未知串一律按 Unsupported 处理**
（用白名单而非黑名单）；同时把那份 golden 换成真实中文值。

**P0-6 已试 / 已破解 / 已存密码三份数据全部按 SSID 聚合 → 同名不同 AP 互相污染**
`OnlineAttemptedStore` 的落盘结构是 `{SSID: [密码...]}`（`OnlineAttemptedStore.h:27-28`），
`contains(ssid, ...)` / `markAttempted(ssid, ...)`（`OnlineGuessRunner.cpp:569, 645, 665`）都用 SSID 当键；
`OnlinePasswordStore` 同样是 `{SSID: password}`；`m_cracked` 也是 `insert(ssid)`（`:649`）。
但 **SSID 不是身份，BSSID 才是**——「CMCC」「ChinaNet」「TP-LINK_5G」「Xiaomi_XXXX」这类名字
在全国是成千上万个完全不同的 AP。

场景：在公司楼下对某个 `CMCC` 试了 10 万条（都失败）→ 换到商场另一个 `CMCC` →
那 10 万条全被 `contains()` 判为「已尝试过，跳过」，**一条都没真试**，最后报「没试出来」。
跨次永久的，因为 attempted 是持久化的。叠加 P0-2（失败即永久标记）后果更重。

而且这跟 P2-22 **必须一起修**：现在绿点只存内存所以看不出污染；一旦按 P2-22 做了启动回灌，
「在 A 地破解的 CMCC 密码」会让 B 地的 CMCC 直接显示成**已破解绿点**——从「悄悄漏试」升级成
「明确错报」。所以**修 P2-22 之前必须先把键换成 BSSID**（或 `BSSID+SSID+加密方式` 复合键）。

修：三份数据的键统一改为 BSSID；`OnlineGuessTarget` 增加 `bssid` 字段并透传
（解析侧已经拿到了，见 §6-9，只差往上传）。旧格式做一次迁移，按 SSID 兜底但不参与新键。

### P1 — 效率与判断正确性，规模上去就不可用

**P1-1 多网卡串行轮试，网卡越多越慢**（`:598`）
按 §3.1 实测口径，一个失败组合典型 14 秒；N 张卡串行 = N × 14 秒，**2 卡时约 28 秒/组合**。而第二张卡对同一 SSID 大概率同结果，这 14 秒基本是纯浪费。应为「每卡一线程 + 目标分派」。

**P1-2 密码外层循环是 O(密码数² × 目标数)**
`:945-969`：对每个密码 k、每个目标，**线性扫描** `c.candidates` 判断该密码是否属于该目标。
1 万密码 × 3 目标 ≈ 3×10⁸ 次字符串比较；10 万密码直接不可用。应为「每目标一个游标」。

**P1-3 字典全量入内存 + 静默截断**（`:736`、`:771`）
大字典爆内存；超 200 万条静默丢弃且用户只看到一行日志。

**P1-4 「已试」记录导致 O(n²) 写放大 + 明文密码落盘**
`OnlineAttemptedStore::markAttempted` 每次都全量重写整个 `{SSID:[密码...]}` JSON。

**P1-5 写 Profile 失败时整轮「什么都没做」，却报「已完成」+ 退出码 0**
`writeProfile` 失败只 `continue`（`:605-611`），**不置 `didTry`**；`didTry==false` 就不计数、不发
`attemptFinished`（`:660-666`）；收尾再无条件打「所有选中 WiFi 均连接失败」「任务结束」「已完成」
并 `finishLocked(0, ...)`（`:1080-1095`）。
场景：TEMP 被重定向到只读盘 / 磁盘满 / 无权建目录 → 每个组合只打一行「写入 Profile 失败」，
`m_done` 恒 0，几百毫秒「跑完」整本字典，UI 显示**已完成、进度 0%**，用户以为密码或网卡不对。
修：统计写入失败数；全部失败时以非 0 退出并明确报「临时目录不可写」。

**P1-6 进度与断点是两个不同源计数器 → 百分比永远到不了 100%**
`m_total` 是所有目标候选数之和（`:819-828`），`m_done` 只在**真正尝试**时 +1（`:660-661`）；
所有跳过分支都不加：已破解（`:956-958`）、候选不含该密码（`:961-969`）、attempted 命中（`:569-572`）。
于是默认 `stopOnFirstSuccess=false` 时，第 3 条命中后剩下 997 个组合静默跳过 →
最终「已完成」配 **0.0%** 进度条，速度/ETA 冻结在第 3 次。
attempted 有存量时同理会卡在 50% 上不去。
断点写的是 `m_done`（`:993`），续跑却拿 `comboCursor` 比（`:986-987`）——两者不同源，续跑会重走若干段。
修：加独立的 `comboTraversed` 计数器供进度/断点用，所有跳过分支同样推进它。

**P1-7 点「开始」时在 GUI 线程把整本字典完整哈希两遍 → 大字典下界面冻结**
`hasResumableProgress()` 与 `resumeInfoText()` 连续调用（`ui/OnlineGuessPage.qml:181-183`），
两者都走 `progressFingerprint()`，而它对每本字典做**全量 SHA-1 读盘**（`:248-260, 331-365`）。
2 GB 字典 + 存在断点 → 主线程读约 4 GB，窗口「未响应」数秒，且正好发生在用户最想「继续」的那一刻。
修：指纹改缓存（路径+size+mtime，即第七批那条），或挪到 worker 里算。

**P1-8 ETA / 速度量纲错：样本是「单网卡单次连接」，剩余量是「组合数」**
`m_samples` 每张网卡各 push 一次（`:626, :635`），且只覆盖 connect + waitConnected，
不含 disconnect / waitDisconnected / delete / add（`:593-621`）；
而 `etaSec = avgMs × (m_total − m_done)` 用的是组合数（`:469-472`）。
勾 2 张网卡 → 组合真实耗时约 2× 样本 → **ETA 少报约一半、「次/分」虚高约 N 倍**。
连接命令秒失败时还会记入 ~100 ms 样本 → 显示「约 3000 次/分 · 约 0 秒」。
修：样本按「组合」累计（跨全部网卡），ETA 用组合耗时。

### P2 — 健壮性与体验

| # | 问题 | 影响 |
|---|---|---|
| P2-1 | 三个 JSON 都是就地截断覆盖，无原子写 | 崩溃/断电得半截文件 |
| P2-2 | 损坏即静默清空（`return;`） | 已存密码、已试记录无声消失 |
| P2-3 | 无主副本/镜像/回滚 | 单文件坏了就没了 |
| P2-4 | 无尝试间隔 | 易触发 AP 防护，且用户看不出原因 |
| P2-5 | 无逐目标状态与「已试/总数」 | 用户不知道每个 WiFi 进展 |
| P2-6 | 无 BSSID/信道/加密方式列 | 无法区分同名 AP |
| P2-7 | 结果只进 `online_passwords.json`（`{SSID: 密码}`），无 BSSID/加密/时间，人不可读、无导出 | 用户拿到的东西不可用；且该文件与跑包数据同处 `跑过的/`，边界不清 |
| P2-8 | 无隐私打码 | SSID/BSSID 明文 |
| P2-9 | 不校验密码格式（8–63 或 64 hex） | 每个非法候选白烧 12 秒；64 位十六进制密钥恒用 `passPhrase`（WiKey 用 `networkKey`） |
| P2-10 | 无诊断文件 | 用户报「猜不动」时无可查证据 |
| P2-11 | 启动前不探测磁盘空间/输出目录可写 | 跑完才发现写不进去 |
| P2-12 | `DESIGN.md` / `UI-DESIGN.md` 完全没写这个模块 | 只有一份 CHANGELOG 段落，后续维护无据可依 |
| P2-13 | `trimAscii` 把字典行的**首尾空格/Tab 也裁掉**（`OnlineGuessRunner.cpp:26-39`） | WPA2 口令允许含空格，`" password "` 被悄悄改成 `"password"`，合法候选永远试不中 |
| P2-14 | `DictLineReader` **不剥 UTF-8 BOM** | 记事本存的带 BOM 字典，第一条密码变成 `\uFEFFxxx`，白烧 14 秒且永远不中 |
| P2-15 | 窗口关闭时没有 `onClosing` 拦截 | 正在跑时直接析构 runner（析构里 cancel+join，不至于崩），但残留 profile 问题同 P0-4b。⚠️ 注意：对方的退出拦截**也没覆盖猜密码**（见附录 B-13），所以这不是我们独有的缺陷 |
| P2-16 | 续跑对话框按 **Esc** = 删断点 + 从头重跑（`OnlineGuessPage.qml:227-247` → `onRejected` → `beginRun(false)` → `discardProgress()`） | 用户按 Esc 本意是「取消这次操作」，结果断点被 `std::filesystem::remove` 删掉并立刻开跑。应为三态：继续/重来/取消 |
| P2-17 | 临时 XML 名固定为 `profile_<网卡名>.xml`，不含 SSID/PID/序号（`OnlineGuessRunner.cpp:392-402, 603-604`） | 同机开两个实例 → 互相覆盖，可能把对方的密码导入进来，造成错误密码被判成功 |
| P2-18 | UI 允许添加字典**文件夹**，但 Runner 用 `DictLineReader(dir)` 必然失败（`:749-754`） | `DictionaryListModel` 把目录判为 Ok（hashcat 支持文件夹词表），预检放行 → 运行 0 秒 → 「没有可用密码」退出码 1，且报错文本是英文原文 |
| P2-19 | 跳过路径每个组合刷一行日志（`:570`、`:957`），`LogListModel` 上限 5000 行 | 上次跑过 20 万条 → 再点开始，20 万条日志瞬间排队，真结果（连接成功/任务结束）一秒内被挤出窗口 |
| P2-20 | `run()` 无 try/catch，且候选表按目标整本复制（`:810-814`）+ 并集再复制（`:925-936`） | 8 目标 × 200 万条 ≈ 500 MB+，`bad_alloc` 直接 terminate 闪退，断点不落、临时 XML 残留 |
| P2-21 | `OnlineScanBridge` 析构**没有 cancel**，直接 `join`（`OnlineScanBridge.cpp:21-29`），单次 netsh 超时 25 s | 扫描中关窗 → 窗口挂住最长 25 秒。Runner 有这个 cancel，扫描桥漏了 |
| P2-22 | 启动时从不把 `online_passwords.json` 回灌界面（`markCracked` 只写内存，`Main.qml` 只监听实时信号） | 重启后已破解的 WiFi 又变灰；而 runner 会先用存档密码预跑一轮，用户不明白为什么「第一次尝试就成功」。⚠️ 修这条**之前必须先修 P0-6**，否则会立刻变成「错误的已破解绿点」 |
| P2-23 | **日志分级形同虚设**：`level=1` 靠 `line.includes("成功")`，`level=2/3` 靠「警告」「错误」子串（`Main.qml:195-198`） | Runner 从不发「警告」，全文件唯一两处「错误」是 `opDetail` 的**兜底参数**而非发出的文本 → 警告/错误两级**永不触发**，所有「连接失败：…」与「开始任务」同色，用户看不出失败 |

> **P2-23 展开**：项目其实**有**日志文字约定——`PipelineRunner` / `HashcatRunner` 会主动在文本里加
> `[警告]` / `[错误]` 前缀（`PipelineRunner.cpp:460, 633, 644, 1065, 1182, 1225, 1241`；
> `HashcatRunner.cpp:431, 496, 535`），所以那三行子串判定在**跑包侧是有效的**。
> 缺陷在于**猜密码模块完全没遵守这个既有约定**：`OnlineGuessRunner` 一条 `[警告]` 都没加，
> 全文件唯一两处「错误」还是 `opDetail` 的兜底参数，于是 level 2/3 在猜密码页永不触发，
> 所有「连接失败：…」与「开始任务」同色，用户看不出失败。
> 另外这三行判定在 `Main.qml` 里被**复制了两份**（`:97-103` 跑包 / `:195-201` 猜密码），改约定得改两处。
> 绿色判断还在最前面，所以哪天失败文案里出现「未成功」就会被染绿——
> §6 那条「失败行措辞规避『成功』子串」本质是补丁，不是优点。
> **最小修法**：给 `OnlineGuessRunner` 的失败日志补齐 `[警告]` / `[错误]` 前缀，与全应用保持一致。
> **更好的修法**：`logMessage` 增加显式 level 参数，别让 UI 去猜文本语义。

---

### ⚠️ 影响面提示：这几条的根因在共享代码，不只影响猜密码

本节的缺陷绝大多数位于 `src/online/*` 与 `ui/OnlineGuessPage.qml`（猜密码模块自己的代码），
但下面几条的**根因在共享组件**，动手前先评估波及面：

| 条目 | 根因位置 | 谁在用 |
|---|---|---|
| P2-14 BOM 未剥离 | `src/dict/DictLineReader.cpp`（共享） | 猜密码 + 去重/过滤/合并/拆分 四个字典工具 |
| P2-18 目录当字典 | `src/ui/DictionaryListModel.cpp`（共享；目录判 Ok 是为 hashcat 文件夹词表） | 猜密码 + 跑包 |
| P2-19 日志刷屏 | `src/ui/LogListModel.h` 的 5000 行上限（共享） | 全应用日志 |
| P2-23 日志级别 | `Main.qml` 两处重复的判定（`:97-103` / `:195-201`） | 跑包、猜密码各一份 |
| P2-15 关窗未拦截 | `Main.qml` 没有 `onClosing` | 全应用 |

两点判断：

1. **P2-14 的真实影响面比听上去小。** `DictLineReader` 原样返回行内容，字典工具也是「原样搬运行」，
   所以 BOM 只会让**去重**把首行与后面相同的一行判成两条（少去一条），不会损坏数据；
   真正会「永远试不中」的只有猜密码——首条密码带上 U+FEFF 就变成一个不存在的口令。
2. **P2-18 的修法不该动共享模型。** 目录判 Ok 在**跑包**场景是正确的（hashcat 原生支持文件夹词表），
   问题在于猜密码页复用了一个契约不匹配的模型。应该在猜密码页禁用目录入口，或由 Runner 展开目录，
   **不要**把 `DictionaryListModel` 改成把目录判失败——那会连累跑包。

---
## 5. 修补方案（按投入产出排序）

> **本节是「修补清单」，不是「移植清单」。**
> WiKey 的实现里有一批半成品和有争议的设计（见附录 B），一律不跟：
> 它的「失败退避」档位不生效、重试区间只消费不生产、静默续跑不告知用户、
> 运行中明文显示正在试的密码——这些都不是可借鉴的做法。
> 我们只从它那里取**经过验证的判定语义**，实现按本仓库的既有约定重写。
>
> **硬约束：在线猜密码与跑包模块零共享数据文件。**
> 不读、不写 `跑过的/cracked.txt`、`跑过的/ran.hc22000`、potfile、
> 跑包页的字典列表等任何跑包侧数据；本功能的已猜中、已试、进度、字典列表
> 全部是**自己独立的文件**。理由见 §5 第四批。

### ⚡ 第零步：接上已经写好却没接线的 `classify()`（修 P0-5，成本最低、收益最大）

这条单独列，因为它**不是新功能，只是把已有代码接上**，大约十几行：

1. 在构造 `CandTarget` 的循环里（`OnlineGuessRunner.cpp:796-800` 附近）加一次
   `OnlineProfileXml::classify(t.authentication, t.encryption)`；
2. `AuthClass::Unsupported` → **不进候选列表**，`emit logMessage("跳过 %1：企业级/OWE 无法用密码猜解")`，
   并在界面上把该行标成「不可猜」；
3. **空/未知认证串也要拦**：`authentication` 为空时不要落到 `WPA2PSK` 缺省值，
   而是当作「安全信息未确认」，提示用户重扫而不是盲猜（见 §4 P0-5 里 WiKey 的六组断言）；
4. **`classify()` 补中文 token 并改成白名单**：加 `企业` / `802.1X` / `开放式`，
   且只放行**明确认识**的口令型（PSK / SAE），其余一律 Unsupported。
   见 P0-5b——光接线不够，只认 ASCII 的话中文系统照样拦不住；
5. 顺带把 `OnlineProfileXml.h:5-7` 那段**描述不存在行为**的注释改对；
6. 补测试：① `Unsupported` 的目标**一次 netsh 都不许调用**（照 WiKey 的
   `test_unknown_or_unsupported_security_never_launches_connection` 写法）；
   ② 把 `tests/data/show_networks_cn.txt` 里那条**英文**的 `WPA2-Personal` 换成真实中文
   `WPA2-个人` / `WPA2-企业` / `开放式`，否则这类 locale 问题永远测不出来。

> 为什么排在最前：现有单测已经覆盖 `classify()` 本身，接线风险几乎为零；
> 而它挡掉的是「跑 4 小时给出错误结论」这种最伤信任的失败。

### ⭐⭐⭐ 第一批：正确性补丁（改动小、收益大，不动架构）

**1. 三要素成功核验**
- profile 改名：`profile_<hash>.xml` 里的 `<name>` 从 SSID 改为 `WiFiTools-<短 uuid>`；
- `addProfile` / `connect` / `deleteProfile` 全部改用这个唯一名（注意：`netsh wlan connect` 的
  `name=` 用 **profile 名**、`ssid=` 用 **真实 SSID**，两者必须分开传——现在
  `NetshClient::connectArgs()` 把同一个 SSID 塞给了两个参数，改名后必须同步改这里）；
- 成功判定加上 profile 名核对：⚠️ **`OnlineInterface` 目前根本没有 `profile` 字段**
  （`NetshOutput.h:19-29`），`netsh wlan show interfaces` 的 `配置文件 / Profile` 那行被直接忽略。
  要先在结构体加字段、在 `parseInterfaces` 加一个中英双 key 的分支
  （`keyContains(lower,"profile") || hasUtf8("配置")`，注意别让它抢走「名称」那行的匹配），
  才能拿到它来比对；
- 可选：`WlanConnect` 指定单 BSSID（要上 WLAN API，成本较高，可后置）。

顺带解决 P0-3 和 P0-4。**再加上 P0-4b**：把 `addProfile` 成功后的每条 `continue` 路径
都补上 `deleteProfile`，或直接用 RAII/作用域守卫保证「加了就一定会删」。

> **好友建议：临时 profile 要有「所有权日志」，光改名还不够。**
> 改名只能保证「不误删用户的」，保证不了「我们自己的一定删掉」——进程被 kill、断电、
> 或取消发生在 add 和 delete 之间，profile 就留在系统里了。对方的做法值得整套借鉴：
> 1. 每个临时 profile 旁边放一个 marker：`{schema:1, name, pid, interface, active}`，
>    读写两侧都校验（`windows_wifi_profile_owner.py:23-35, 117-131`）；
> 2. **只清「车主已死」的**，且存活判断是保守的——除 `ERROR_INVALID_PARAMETER` 外任何
>    `OpenProcess` 失败都当「还活着」，即**拿不准就不删**（`:94-105`）；
> 3. 删之前**复核**：当前接口快照里还能看到这个 profile 就跳过，记为 deferred（`windows_wifi.py:475-486`）；
> 4. 删除**有序**：`.xml` → `.owner.recovery.json` → `.owner.json`，失败就把 marker 留给下一轮；
>    `release()` 先把 `active` 置 false，即使 Windows 那边删不掉，下次也能自清（`:70-79`）；
> 5. 删除**限名**：只认自己命名规则（他们是 `WiKey-[0-9a-f]{20}`），「找不到」(1168) 视为成功，幂等；
> 6. 路径逃逸 / 符号链接 / 重解析点一律拒绝（`:38-49`）；
> 7. 扫描**有界**（最多 1024 个 marker），防止临时目录被刷后刷新网卡无限慢（`:134-141`）。
>
> 另外一条边界很值得抄：**临时 profile 删失败不影响已确认的命中**——
> `password_verified` 为真时不抛异常，只把 `temporary_profile_cleanup_failed` 记进 timings
> 并落诊断（`windows_wifi.py:645-670`）。

**2. 引入「不确定」三态**
把 `tryCombo` 的 `bool` 改成枚举：

```
enum class AttemptOutcome { Hit, Rejected, Unresolved, TargetUnavailable, ProfileMismatch, Unsupported };
```

规则（只取它的判定语义，**不照搬它的 9 个 outcome 字符串**——对内 6 个值够用，
对用户呈现再合并成更少的可见状态，见第四批）：
- 只有「明确拿到 key mismatch」才 `Rejected` → 才 `markAttempted`；
- 超时/无状态/别的 SSID → `Unresolved` → **不写 attempted**，计入「待重试」；
- 取消 → 不写 attempted，也不推进（修 P0-1）；
- 网卡级故障 → `TargetUnavailable` → 换卡或停放。

在「不确定」不是密码错这件事上，这是整个模块最重要的单点改进。

**3. 尝试间隔 + 原地重试**
- 新增 `intervalMs`（默认 3000，范围 1000~10000），组合之间 `sleepSlice`；
- `TargetUnavailable` 时同密码原地重试最多 3 次、间隔 2000ms。

### ⭐⭐⭐ 第二批：进度模型（中等改动，解决 P1-2 / P2-5）

**4. 每目标游标取代全局计数器**

把进度文件从
```json
{"fingerprint":"...","doneCombos":123,"total":4567}
```
改成（照 WiKey，但只保留真正需要的字段）
```json
{"version":1,"targets":{
  "aa:bb:cc:dd:ee:ff":{"ssid":"x","tried":120,"total":5000,
                       "pending":[{"start":118,"end":120}]}
}}
```
键用 **BSSID**（不是 SSID，解决同名 AP 合并问题）。这样：加/减目标不影响别人的进度、能显示「已试 120/5000」、能精准知道每个目标停在哪。

同时把密码外层循环改成「每目标一个游标」，顺带消掉 P1-2 的二次方开销。

**5. 有界的「待重试」区间**
`(start,end)` 半开区间，相邻自动合并，上限若干段（WiKey 用 4096），纯函数 + 单测。先跑新候选、最后跑重试区间。

**注意**：WiKey 自己的 `add_pending` 没接线，我们**要做就做实**——`Unresolved` 就把该行号加入 pending。

### ⭐⭐ 第三批：持久化（小改动，解决 P2-1/2/3）

**6. 原子写 + 镜像**
- 所有状态文件统一走 `writeTmp → flush → fsync → rename`（本仓库 `DictIo` 已有 `.part` 原子写的先例，可直接复用思路）；
- 主副本（工作目录）+ 镜像（配置目录）；
- 损坏**不静默当空**：保留现场、置 `storeBroken`、拒绝开始并提示，而不是把用户数据清空。

**7. 字典指纹改为 `文件名:大小:mtime`**
现在是对整个字典做 SHA-1 内容哈希——大字典启动要完整读一遍。WiKey 的做法便宜得多，且「文件被动过就重头」的语义对用户更可预期。

### ⭐⭐ 第四批：界面与数据归属（解决 P2-5/6/7/8）

**8. WiFi 表加列**：BSSID、信道、加密方式、状态、已试/总数、结果。
**9. 每目标状态文字**（由第一批的 `AttemptOutcome` 加过程态派生，**不照搬对方的 10 态**）：
`等待 / 正在试 / 已找到 / 没试出来 / 待重试 / 目标不可用 / 不可猜（附原因）/ 异常`。
把「配置不匹配、安全信息未确认、暂不支持」合并成一个「不可猜」桶，原因写进备注列——
它们对用户的动作是一样的（改设置或换目标），没必要占三个独立状态。
**10. 双击复制密码 + 「打开结果目录」**（打开的是本功能自己的目录，见第 11 条）。
**11. 数据文件全部独立，与跑包零共享**（详见下方专节）。
**12. 隐私打码**：SSID/BSSID 列加全局开关，定长 `••••••`。

#### 为什么要独立文件：不并入 `跑过的/cracked.txt`

报告初稿曾建议「复用 `CrackedListParser` 的 5 字段格式，把猜到的密码并进 `跑过的/cracked.txt`，
这样跑包页绿标、导出、过滤都能用上」。**这个建议是错的，撤回**，理由如下：

1. **语义对不上，字段是假的。** 5 字段行的 `field1` 是 hc22000 记录的 PMKID/MIC，
   是「我持有这个握手包」的密码学证据。在线猜密码**根本没有握手包**，这个字段无法真实填写——
   要么伪造一个，要么留空破坏解析。数据的可信度比「统一入口」重要。
2. **去重键冲突。** 跑包按 `apmac + '\x1F' + essidText` 去重；在线猜密码的身份是 **BSSID**。
   两套键混在一个文件里，同名 SSID 的不同 AP 会互相覆盖，且 `RanApExcluder` 的
   「排除已跑 AP」会把在线猜过的 AP 也当成「已跑过」而跳过——**直接污染跑包的输入**。
3. **生命周期相反。** `cracked.txt` 是「历史累计、只追加、永不自动清」；
   在线猜密码的记录要跟随「清理已试进度」「重扫」「换字典」变化。混在一起就没法清、也没法重算。
4. **并发写冲突。** 跑包正在跑时用户切去猜密码，两个后台同时追加/重写同一文件。
5. **统计失真。** 跑包页的绿标语义是「有握手包且已破解」。在线猜到的没有握手包，
   混进去会让「已破解数量」这类统计和后续导出全部失去意义。

**结论：本功能拥有自己的文件，宁可多几个文件，也不做跨模块共享。**

> 成本折中：若不想动现有路径，**留在 `跑过的/` 但保持文件独立也可以**（现有
> `online_passwords.json` / `online_attempted.json` / `online_progress.json` 本身已经是独立文件）。
> 硬要求只有一条——**不共享文件**；换目录是为了让归属一眼可辨，属于可选项。

#### 建议的文件布局

在现有 `onlinePasswordFile` / `onlineAttemptedFile` / `onlineProgressFile` 的基础上，
集中到本功能自己的子目录，文件名用中文、语义自明（与「跑过的/」彻底分开）：

```
<工作目录>/在线猜密码/
├─ 已猜中.txt        ← 唯一结果真源（人可读、可导出、可手工编辑）
├─ 已试.json         ← 已试记录（改造后只存位置，见 §5 第六批）
├─ 进度.json         ← 断点进度（v2，每 BSSID 游标）
└─ 诊断/             ← 可选：诊断日志
```

**`已猜中.txt` 格式**（Tab 分隔，避免密码含 `:` 的歧义；不含任何跑包字段）：

```
<SSID>\t<BSSID>\t<加密方式>\t<密码>\t<猜中时间 ISO8601>
```

- 第一行写带 `#` 的列名注释，未知列跳过（向前兼容）；
- 密码含 Tab 的概率极低，但仍需转义（`\t`→`\\t`）并在读回时还原；
- 写入用原子写（同 §5 第三批），天然追加去重键 = `BSSID + 密码`；
- 它同时充当「已猜中」界面的数据源和「导出」的数据源，**不需要再维护一份 JSON**。

> ⚠️ 迁移：现有 `跑过的/online_passwords.json`（`{SSID: password}`）首次启动时转成
> `在线猜密码/已猜中.txt`（BSSID 未知则留空，时间未知留空），转换成功后再删旧文件；
> 转换失败保留旧文件并提示，**不要静默丢弃用户已猜到的密码**。
> 现有的 `online_attempted.json` / `online_progress.json` 同理迁移，或按 v1 兼容读取后重写。

#### 明确禁止清单

| 不许 | 原因 |
|---|---|
| 读写 `跑过的/cracked.txt` | 见上述 5 条，尤其是 `field1` 无真实来源、`RanApExcluder` 污染 |
| 读写 `跑过的/ran.hc22000` | 同上，会让在线猜过的 AP 被跑包跳过 |
| 读写 hashcat potfile | 在线猜密码不经过 hashcat |
| 复用跑包页的字典列表 / `HashcatConfig` | 与本功能无关；本功能已有独立的 `onlineDictionaryEntries` |
| 复用 `CrackedListParser` | 它的 5 字段契约专为握手包记录设计，套用会引入假字段 |

### ⭐⭐ 第五批：可观测性（解决 P2-10）

**13. 诊断文件**：每次异常/超时写一个独立文件，包含动作、目标（哈希占位）、原因、建议、版本、系统版本、网卡驱动、**分阶段耗时**（断开/导入配置/连接/等待）。密码永不入文件。

> 这一条对「用户说猜不动」的场景价值极高——现在我们什么都拿不到。

### ⭐ 第六批：候选与规模

**14. 流式读字典 + 行号游标**（解决 P1-3）
去掉 200 万条上限；如果短期不改，至少把「静默截断」改成**启动前明确告知并让用户确认**。

**15. 已试记录瘦身**（解决 P1-4）
不要写明文密码集合。用「每目标游标 + pending 区间」就能表达「试到哪了」，文件从几十 MB 降到几百字节，且不含密码。

**16. 字典行保真**（解决 P2-13 / P2-14，两行代码的量级）
- `trimAscii` 只该剥 `\r\n`（以及可选的尾部 `\0`），**不要剥空格和 Tab**——WPA2 口令允许含空格；
- 加载字典时剥掉文件头 UTF-8 BOM（或直接在 `DictLineReader` 首行剥），否则第一条永远是错候选；
- 补两条测试钉住：`" pass "` 必须原样保留；带 BOM 的文件第一条等于不带 BOM 的同内容第一条。

### ⭐ 第七批：工程细节（各自独立，可挑着做）

> 这批不是必须项，但每条都是对方踩过坑后的结论，单独成本都很低。

**配置与持久化**
- 配置**双副本**，且用**写在 JSON 里的时间戳**判新旧，不是文件 mtime（`config_store.py:103-140`）。
  理由很实在：安装器会覆盖 `config/`，绿色版还可能被盘还原，mtime 不可信；平手时取主副本。
- 单一 `normalize()` 同时服务「读取 / 回填界面 / 真正执行」三处（`settings.py:41-72`），
  避免界面显示的和实际执行的不是同一个值。
- 原子写有四个细节值得抄：① 按路径共享 `RLock`，防两个实例写同一文件（`atomic_json.py:14-42`）；
  ② `revision = max(time_ns(), revision+1)`，时钟回拨也不会让新快照丢掉「最新」身份；
  ③ **旧快照本身是坏的就不许轮换成 `.previous`**（`atomic_json.py:94-97`）——
  否则等于拿好备份换坏文件；④ 区分「文件只读」和「未知权限错误」，给不同建议（`:145-153`）。
- 进度记录**字段级归一化 + 版本迁移 + 拒绝截断**（`guess_store.py:16-51`）：超上限直接抛
  「拒绝丢弃记录」。我们现在的做法是静默丢。

**结果与输出**
- **命中的密码不进状态文件**：记录只存 `result_file`，重扫时从那个 txt **读回**密码
  （`service.py:311-324`）。状态文件因此永远干净、可自由分享，密码全局只有一份落盘。
  ——这条正好解答「怎么既不丢结果又不把密码写进状态」。
- 命中后结果文件写不进去 = **不丢命中**：先存游标，状态置 error，密码留在内存并显示，同时落诊断
  （`service.py:581-591`）。
- 输出目录**真写一个 `.write-test` 再删除**来验证可写（`service.py:422-431`），比只看权限位可靠。
- 结果文件名消毒 + 冲突自增 `-wifi-N`、**绝不覆盖**（`results.py:7-30`）；密码里的 CR/LF 压平。

**提示与文案**
- **原因与建议分开存**：`reason` 是给诊断文件的技术细节（异常类型 / WLAN 错误码 / 阶段），
  `suggestion` 是给用户的下一步（`service.py:86-98`）。我们现在把两者混在同一行日志里。
- 结束总结**按结局分组给不同建议**，而不是一句「失败了」（`service.py:778-812`）。
- 一条硬文案规则：**没被系统证明是错的密码，永远不说它错**（`service.py:548-549`）。
- **诊断文件写不出来要明确告知**，而不是默默降级（`service.py:95-97`）。

**导出与隐私**（若我们做日志导出）
- 导出时**再脱敏一次**，且按文档类型分派（`log_export_filter.py:130-201`）；未知类型走保守文本过滤。
- **fail-closed**：隐私控制器缺失或脱敏抛异常时，整行变成「内容已省略」，绝不原样输出
  （`log_export.py:49-65`）。
- 导出**只读、不改证据**；裁剪是另一条独立路径（`log_export.py:1-6, 222-269`）。
- 文件名注入防护：类别走白名单，用户名剔控制字符与 `<>:"/\|?*`（`log_export.py:28-46`）。
- 一个聪明的设计：**「只进导出、不进界面」的证据通道**（`info_panel.py:61-64, 190-196`）——
  诊断行被收集并引用，但不在滚动区渲染。既有审计线索，又不吵用户。

**扫描健壮性**
- 安全信息**冲突就置空、宁可不猜**（`assigner.py:63-77`）：只有恰好存在一个完整且无冲突的
  `(auth,cipher)` 对时才发布，否则三个字段全部留空，下游自然拒跑。
- 原生扫描**按 SSID 原始字节 join**，不按名字；同一 BSSID 出现两种 `(ssid,security)` 就丢弃；
  全零 BSSID 丢弃；非 UTF-8 的 SSID 保留 BSS 证据但名字留空
  （`windows_wlan_metadata.py:135-205`）。
- **频率→信道**的换算连特例都写了（14 信道 = 2484、6 GHz 5935 → 信道 2）
  （`windows_wlan_metadata.py:152-164`）。
- 原生结构体**每次解引用前校验边界**，回调里绝不让异常抛回 Windows
  （`windows_wlan_metadata.py:90-99`、`windows_wlan_notifications.py:318-321`）。
- **「输出里有 `SSID n:` 但解析不出东西」要报错**，而不是报「没有信号」
  （`windows_wifi.py:298-299`）——把「真的没信号」和「我们解析挂了」区分开。
  **这条特别值得抄**：我们现在两者都表现为空列表，用户完全无法判断。
- netsh 解码**打分选编码**：用「能产出多少结构化标签」评分，**绝不拿值来猜**
  （`windows_wifi.py:89-107`，源码注释原话是 never interpret SSIDs/passwords）——
  比我们现在 OEM→ANSI→utf-8-sig→UTF-8 的顺序硬试更稳。
- 位置权限失败从三个独立信号识别，并给可操作文案（`windows_wifi.py:269-276`）。

**可测试性**
- **平台模块作为参数传入**，而不是全局 import（`service.py:517-525`）；测试传一个假模块对象，
  就能在任意 OS 上跑完整引擎（`test_candidate_progress.py:77-81`）。
- 引擎对 `service` 是**鸭子类型**，只需要一个裸 `QObject`，不需要 QApplication/QWidget，可无头跑。
- 平台 DLL **惰性加载且只加载一次**（`lru_cache` + `os.name` 守卫），
  所以模块级 import 在非 Windows 上也安全。
- 取消用**一个共享 Event 穿透到子进程**：轮询 `communicate(timeout=0.2)` 并在 `finally` 里 kill，
  不需要额外线程（`windows_wifi.py:110-139`）。我们已是 200ms 切片，思路一致，这条只是佐证。

### 可选：不急着做

- **WLAN API 原生通知**（`WlanRegisterNotification`）：收益是判定精度和速度，成本是 ctypes/COM 封装。建议放在「三要素核验」之后作为二期。
- **多卡并行**：收益最大但等于重写 `run()`。建议等第 4 项（每目标游标）落地后再做，因为并行天然需要「目标 → 线程」的分派结构，而现在的全局计数器无法支撑。

---

## 6. 我们的优势（对方没有，别丢）

1. **GBK 字典归一化**（`:76-87`）：WiKey 严格 UTF-8，中文用户拿 GBK 字典直接报错。
2. **字典全局去重**：WiKey 不做去重，重复行会重复试。
3. **跨次「已试」去重**：WiKey 只有游标，没有独立于游标的已试集合。我们的思路是对的，只是实现方式（存明文、全量重写）要换。
4. **字典逐行处理比较讲究**：逐行 trim、跳过空行、跨文件去重；WiKey 会把空行当成「确定的错误密码」计一次已试，重复行也会重复试。
5. **取消能即时打断 in-flight netsh**（`NetshClient` 200ms 切片 + kill）：WiKey 的注释自己也承认旧实现最坏卡 25 秒。
6. **断点续跑有显式确认对话框**：用户知道自己要续跑，不会莫名其妙从中间开始。WiKey 是静默续跑。
7. **「首个成功即停」与两种循环顺序**：给了用户策略选择。
8. **失败行措辞小心规避了「成功」子串**：确实防住了一次染色误判。
   ⚠️ 但这只是**补丁而非优点**——项目既有约定是给日志加 `[警告]` / `[错误]` 前缀，
   跑包侧（`PipelineRunner` / `HashcatRunner`）遵守了，**猜密码侧没遵守**（见 P2-23）。
   最小修法是把前缀补齐；更好的修法是给 `logMessage` 加显式 level 参数。
9. **BSSID / 信道 / 加密方式其实已经解析了**（`NetshOutput.h:32-42, 126-135, 184-187`，中英双语 key 都认），
   只是没往上传、没进界面、也没当身份用。改造 §5 第二批时**不用从零加解析**，接管道就行。

> 🔍 **自查纠正**：初稿在这里列过一条「认证类型预检 `classify()`」，**是错的**——
> 它从未被调用（见 §4 P0-5）。这也提醒：本项目里「写了 + 有测试」不等于「接线了」，
> 评审时要顺着调用链确认到真正的执行点。

---

## 7. 建议落地路线

| 阶段 | 内容 | 风险 | 预期收益 |
|---|---|---|---|
| **一期** | 三要素核验（唯一 profile 名）+ 三态结果 + 取消不吞候选 + 尝试间隔 + 原子写 | 中 | 修掉两个 P0，误报和「密码被吞」消失 |
| **二期** | 每目标游标 + 待重试区间 + 进度文件 v2 + 流式字典 | 中高 | 消掉 P1-1/2/3/4 的大部分，界面能显示进度 |
| **三期** | 多卡并行（每卡线程 + 目标分派 + visible_on 矩阵） | 高 | 吞吐近似 ×N |
| **四期** | UI 扩列 + 状态机渲染 + **独立结果文件 `已猜中.txt`（与跑包零共享）** + 隐私打码 | 低 | 可用性 |
| **五期** | 诊断文件 + 导出 | 低 | 可支持性 |
| **可选** | WLAN API 原生通知 | 高 | 精度与速度 |

> ⚠️ **三期有个前置坑：现在的扫描数据撑不起目标分派。**
> `OnlineScanner::scanForInterfaces` 是**串行**遍历网卡（`OnlineScanner.cpp:82`），
> 且 `mergeNetworks` 只按 **SSID** 合并、把各网卡的 BSSID 列表直接拼在一起
> （`:209-213`），**丢掉了「这个 BSSID 是哪张卡看到的、信号多少」**这一层信息。
> 而 WiKey 的分派完全依赖这张 `visible_on = {guid: rssi}` 矩阵。
> 所以三期真正的第一步是：扫描结果按 `(adapter, bssid)` 保留可见性，再谈分派与并行。
> 好消息是 `OnlineBssid` 已经有 `signal` 字段（`NetshOutput.h:32-35`），只是没带上网卡身份。

> ⚠️ 一期和二期会改进度文件格式，建议**一开始就带 `version` 字段**，旧文件按 v1 读、无法映射就明确提示「本次将从头开始」，不要静默清空。

---

## 附录 A · 证据索引

### 我们的关键位置

| 事实 | 位置 |
|---|---|
| 多网卡串行轮试 | `src/online/OnlineGuessRunner.cpp:598` |
| 删除用户配置（profile 名=SSID） | `OnlineGuessRunner.cpp:599` + `src/online/OnlineProfileXml.h:12,131` |
| `didTry` 在任何失败上置位 | `OnlineGuessRunner.cpp:616, 629, 638` |
| 失败即 `markAttempted` | `OnlineGuessRunner.cpp:645, 665` |
| 成功判定 = ssid + state | `OnlineGuessRunner.cpp:517` |
| 全局进度（非原子写） | `OnlineGuessRunner.cpp:302-321` |
| 字典全量入内存 / 2M 截断 | `OnlineGuessRunner.cpp:736, 771` |
| 密码外层 O(n²) 扫描 | `OnlineGuessRunner.cpp:945-969` |
| 已试 JSON 全量重写 | `src/online/OnlineAttemptedStore.cpp:93-107` |
| 损坏静默当空 | `src/online/OnlinePasswordStore.cpp` `load()` |
| 无格式校验 / 恒 passPhrase | `src/online/OnlineProfileXml.h:123` |

### 对方的关键位置

| 事实 | 位置 |
|---|---|
| WLAN 通知 + 三要素核验 | `modules/platform_services/windows_wifi.py:494`、`windows_wlan_notifications.py` |
| 只有 KEY_MISMATCH 判否 | `windows_wifi.py:39`（`KIND_RETRY_LIMITS`）+ `candidate_trials.py:11` |
| 九态结果 / 游标不推进 | `candidate_trials.py`、`guess_store.py` |
| 每 BSSID 游标 + pending 区间 | `guess_store.py:27-38`、`candidate_progress.py` |
| 多卡分派（每卡一线程） | `service.py:433`（`_assign`）、`:494-497` |
| 间隔 / 原地重试 | `service.py:519`、`candidate_trials.py:8` |
| 原子写 + 镜像 + 回滚 | `crack_services/atomic_json.py`、`settings.py:79` |
| 损坏拒跑 | `service.py:76-84`、`:340-346` |
| 诊断（哈希占位、无密码） | `diagnostics.py` |
| 唯一 profile 名 + finally 清理 | `windows_wifi.py:494` 段、`cleanup_owned_profiles` |
| 112 个契约测试 | `test_scan_contracts.py`、`test_candidate_progress.py` |

---

## 附录 B · 对方也不必照抄的部分

诚实起见，WiKey 这些地方是**半成品或有缺陷**的，别当成最佳实践照搬：

1. **`BACKOFF_STEPS`（失败退避）完全没生效**——参数一路传进 `run_trials` 后丢弃；界面上的「失败退避」下拉是装饰品，且有测试专门钉住「退避不生效」。
2. **`add_pending()` 生产代码零调用**——「可重试区间」只被消费不被生产，实际走的是 `indeterminate` 计数 + 游标推进。
3. **`pick_interface()`（动态最强空闲卡）死代码**；`iter_passwords()`（哈希去重）死代码；`MESSAGES` 里三条消息未被引用。
4. **严格 UTF-8 读字典**——中文用户 GBK 字典直接失败，这点不如我们。
5. **界面明文显示正在试的密码**（「结果」列 `正在试：xxx`）——与它自己列级打码的隐私姿态自相矛盾，且没有测试禁止。
6. **无过滤/搜索框**——同项目其他表格都有，这张没有。
7. **`_finish_guess_thread` 的 if/elif 让部分汇总永远不可达**（有错误状态时，`indeterminate` 和 `pending` 的提示被吞）。
8. **取消后可能落盘 `status:"running"`**（`except InterruptedError` 分支没降级状态），靠重扫时映射成 `waiting` 掩盖过去。
9. **ETA 混用并发量**：剩余量按目标求和、进度按全局差值，多卡不同字典长度时估算偏差大。
10. **已用时间每次重跑归零**（`_elapsed_base` 从不累加），不是累计用时。
11. **磁盘空间检查量错了卷**：`shutil.disk_usage(Path(paths[0]).anchor)`（`service.py:414-419`）
    量的是**第一个字典**所在的盘，不是输出目录的盘。默认字典在 `{APP_DIR}\bin`、输出在
    `{USER_DOWNLOADS}\WiFiGuess`，跨盘时这个检查等于没做。**抄思路，别抄这个 bug**——
    要锚定到输出目录。
12. **`info_splitter_sizes` 是装饰品**：界面把刚读出来的值又原样写回，没有任何地方消费
    （`page.py:593`）。与上面的「失败退避」是同一类问题：配置项存在但没有执行点。
13. **退出拦截建好了却没接上猜密码**：`WifiGuessService.has_activity` / `activityChanged`
    都存在（`service.py:54, 104-110`），但退出确认只枚举跑包自己的槽
    （`crack_service.py:444-470`）。结果是**猜密码运行中不在退出确认列表里**，
    关闭窗口时会在 GUI 线程做 ≤12 秒/线程的 join（`service.py:874-884`）。
    所以「退出前拦截」这件事对方也没做对，**别以为换了它的架子就自动有了**。

**小结**：对方真正值钱的是**失败语义的枚举**和**持久化的洁癖**，
不值钱的是**配置项接线**（三处配置项/信号存在但无执行点）。
我们借鉴时按这个分界取舍。

---

## 附录 C · 缺失的测试（按缺陷归档）

> 我们现有 20 个 C++ 测试方法 + 11 条 QML 测试，但下面这些**关键行为一条都没被钉住**——
> 这正是上面那些缺陷能长期存活的原因。补测试的性价比普遍高于补代码。

| # | 缺的用例 | 覆盖的缺陷 |
|---|---|---|
| 1 | 目标为 `WPA2-Enterprise` / `OWE` / 空认证时，Runner **一次 netsh 都不调用** | P0-5 |
| 2 | 中文真实 netsh 值：`WPA2-个人` / `WPA2-企业` / `开放式`（现有 golden 写的是英文） | P0-5b |
| 3 | 两个**同名不同 BSSID** 的 AP：在 A 试过的密码，B 必须重新真试 | P0-6 |
| 4 | `writeProfile` 返回 false 时（Fake 目前恒 `return true`），任务必须**非 0 退出**并报「临时目录不可写」 | P1-5 |
| 5 | `stopOnFirstSuccess=false` 且已命中后，最终 `progress` 必须到 100 | P1-6 |
| 6 | attempted 有存量 + 取消 + 续跑，断言「续跑起点 == 实际开工位置」 | P1-6 |
| 7 | 存在断点时点「开始」不得卡住 GUI（或指纹走缓存） | P1-7 |
| 8 | 两网卡用例（Fake 目前恒 1 个 iface），断言 ETA 不随卡数失真 | P1-1 / P1-8 |
| 9 | 取消后 `online_progress.json` 仍存在且可续跑 | P2-16 |
| 10 | 扫描中关闭窗口不得挂住 | P2-21 |
| 11 | 字典是**目录**时的行为（要么展开，要么预检就拒） | P2-18 |
| 12 | 字典行含首尾空格：`" pass "` 必须原样试 | P2-13 |
| 13 | 带 UTF-8 BOM 的字典：首条 == 无 BOM 时的首条 | P2-14 |
| 14 | 临时 XML 清理断言（Fake 现在从不落盘，等于没测） | P2-17 / P2-20 |
| 15 | 重启后已破解绿点回灌，且必须按 BSSID 不能按 SSID | P2-22 / P0-6 |

**一条方法论建议**：把「一次 netsh 都不许调用」做成 Fake 层面的**全局硬断言**
（记录调用次数、每个用例结束统一检查），而不是每个用例自己判断。
WiKey 那 71 条契约测试的价值主要来自这个统一底座，不在于用例数量。

**结论：抄它的「语义与状态机」，不要抄它的「实现完成度」。** 它的价值在于把在线猜密码的**失败模式**枚举清楚了，而不是它的代码本身有多干净。
