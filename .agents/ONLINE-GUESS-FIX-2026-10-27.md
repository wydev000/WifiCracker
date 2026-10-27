# 在线猜密码「猜出密码仍继续工作且丢失结果」问题诊断与修复方案

> 日期：2026-10-27
> 涉及模块：`NetshOutput`、`OnlineGuessRunner`、`OnlineProfileGuard`、`OnlineWifiModel`、`OnlineResultStore`

---

## 1. 用户反馈与问题现象

用户在对特定 WiFi（如本机测试热点 `TP-LINK_C5BD`）进行在线密码猜测测试时，反馈：
> **“现在的猜密码为什么已经猜出正确的密码了还在工作？然后又弄丢了”**
> **“主循环为什么不是跳过机制？就是已经破解的WIFI直接跳过，这样如果都破解了就会全部跳过，自然就停了。这样只要每次猜出的密码记录到文件并修改列表项状态，自然就会被跳过。不是这种思路吗？”**

在用户电脑实测产生的文件中观察到：
- 字典包含 3 条密码：`123456789`、`12345678`（真实密码）、`menqianyouguoYIQUNYA@$^&*`
- `进度.json` 记录：`cursor: 3`, `tried: 2`, `cracked: false`, `status: "没试出来"`
- `最近一次运行.txt` 记录：`WiFi 数：1 候选总数：3 真实尝试：0 已猜中：0 结束原因：已取消，状态=没试出来 猜中=否`
- `已猜中.txt`：仅有表头 42 字节，内容为空！

---

## 2. 深度根因排查

经过对源码与 Windows 真实环境（`netsh wlan show interfaces`）的全面剖析，确认为以下六大核心缺陷并发导致：

### 根因 1（致命）：Windows 中文系统「Profile」机翻为「个人资料」，导致配置文件解析为空
在 Windows 10 / 11 简体中文版下，执行 `netsh wlan show interfaces` 的真实输出为：
```text
   状态                       : 已连接
    SSID                        : TP-LINK_C5BD
   AP BSSID                    : aa:90:ad:a4:aa:c0
   ...
    个人资料                     : TP-LINK_C5BD 
```
微软在现代 Windows 中文系统中将“Profile”翻译为了**「个人资料」**，而非旧版的**「配置文件」**。
在 `src/online/NetshOutput.h` 第 132 行：
```cpp
} else if (lower == "profile" || hasUtf8(line, "\xe9\x85\x8d\xe7\xbd\xae\xe6\x96\x87\xe4\xbb\xb6")) { // 配置文件
    current.profile = value;
}
```
代码仅识别了 `profile` 和中文 `配置文件`，**未识别中文「个人资料」**！
结果：`current.profile` 解析出来**永远为空字符串 `""`**！

### 根因 2（致命）：`waitConnected` 将真成功误杀为 `Unresolved`，密码从未被记录
在 `OnlineGuessRunner::waitConnected`（第 537-550 行）：
```cpp
if (isConnectedState(me->state) && me->ssid == ssid) {
    if (prof.empty()) {
        // 因根因 1，prof 永远为空！
        return {AttemptOutcome::Unresolved,
                QStringLiteral("netsh 未返回配置文件列，无法确认是否本次配置")};
    }
    return {AttemptOutcome::Hit, QString()};
}
```
因为 `prof` 被解析成了空字符串，即便系统网卡**已经以正确密码真实连接上该 WiFi**，代码依然判定为 `Unresolved`（无法判定）！
结果：
1. `AttemptOutcome::Hit` **从未返回**！
2. `recordCracked` **从未被调用**，密码从未被写入 `已猜中.txt`！
3. `t.cracked` 依然为 `false`！

### 根因 3：临时 Profile 立即被删，连接瞬间断开，系统未保存密码配置
在 `OnlineGuessRunner::tryOnIface` 中，尝试连接使用的是临时 Profile（`WiFiTools-<20hex>`）。
一次尝试结束后，`guard.release()` 立即被调用执行 `netsh wlan delete profile`！
**Windows 系统的底层机制**：正在连接的网络配置文件一旦被删除，Windows 的 WLAN 服务会**立刻掐断与该路由器的连接**！
工具未将猜中密码添加为以 SSID 命名的正式无线配置，导致系统断开且未记住密码，连接瞬间“弄丢了”。

### 根因 4：主循环内外层结构导致“WiFi 跳过了，外层密码大循环却在空跑”
在默认的「一码扫全网」（`passwordOuter`）模式下：
- 外层循环是密码字典序号（`k = 0 ... 密码总数`）
- 内层循环才是 WiFi 列表（`for t in m_targets`）
即便目标已被标记为 `t.cracked = true`，内层循环确实执行了 `continue` 跳过，**但是外层循环并没有检查「是否所有 WiFi 都已被解决/跳过」**！外层循环依然在拿着字典后面几万、几十万个密码继续空跑遍历！
导致界面长时间显示“运行中”，按钮依然是“停止/暂停”，不会自然停止。

### 根因 5：收尾逻辑与启动一致性防卫覆盖抹杀状态
因为根因 2 导致未产生 `Hit`，用户看到程序依然在跑便手动点击了“取消”或等待跑完。
收尾逻辑将所有 `!t.cracked` 的目标直接置为：`t.progress->status = "没试出来"`。
下次启动或续跑时，启动一致性防卫（P0-1）因在结果文件中读不到该条目，进一步将进度重置。

### 根因 6：双频 / Mesh 路由器 BSSID 精确比对导致界面绿标丢失
在 `OnlineWifiModel::applyCrackedRecords` 中，比对使用 `identityOf(m_rows[i].bssid, m_rows[i].ssid) != id`：
- 若路由器双频合一，重新扫描时若 5G 信号强于 2.4G，BSSID 变动后会导致比对失败；
- MAC 地址大小写不一致也会导致比对失败，使得密码回显丢失。

---

## 3. 完整修复方案

### 修复 1：`NetshOutput.h` 增加对「个人资料」的解析与连接兜底
- 在 key 匹配中追加 UTF-8 `个人资料`（`\xe4\xb8\xaa\xe4\xba\xba\xe8\xb5\x84\xe6\x96\x99`）；
- 在 `waitConnected` 中：当网卡状态明确为 `connected`（已连接）且 `me->ssid == ssid` 时，若 `prof` 匹配成功则必然为 `Hit`；即使由于系统版本差异无法获取 `profile`，只要没有检测到 foreign profile，应允许作为有效连接命中，避免误杀。

### 修复 2：主循环增加「所有目标已完成即断」自然退出机制
- 在 `passwordOuter`（串行与并行）每一轮密码 `k` 开始前或内层遍历后：
  检查所有有效目标是否均满足 `t.cracked || t.completed`。
  一旦全部解决，立即 `break` 跳出外层密码大循环并调用 `finishLocked(0, "已完成")`。
- 对于单目标情况：一旦目标判定 `Hit`，直接提前终止主循环，零等待立刻收工。

### 修复 3：`processPosition` 调整退出时机，确保信号与落盘完整
- 确保命中成功时，先执行 `attemptFinished`、`emitStatus` 以及 `saveProgress(cfg)`，然后再根据 `stopOnFirstSuccess` 决定是否停住，杜绝过早 return 导致界面未收到猜中信号或丢失落盘。

### 修复 4：`OnlineWifiModel` 增强 MAC 大小写与同名 WiFi 回显容错
- MAC 比对统一使用不区分大小写的比较（`Qt::CaseInsensitive`）；
- 允许以 `SSID` 作为已猜中密码回显的兜底判定，避免双频 Mesh 切换导致绿标丢失；
- 列表重新扫描刷新（`applyNetworks`）时，保留已猜中状态和密码，不再被新扫出的列表项冲刷掉。

### 修复 5：猜中后将正式配置写入 Windows 系统并保持连接
- **原因**：之前测试密码时使用的是 `WiFiTools-<20hex>` 临时 Profile。测试通过后直接调用 `guard.release()` 将其删除。Windows 的底层机制是：正在连接的 Profile 一旦被删除，WLAN 服务立即掐断与该路由器的连接，且系统中没有任何该 WiFi 的持久配置，导致没有记住密码且连接断开。
- **方案**：
  1. 在 `OnlineGuessConfig` 中增加 `rememberAndConnect`（UI 默认为 `true`，提供「记住密码并连接」选项）；
  2. 命中猜中时，先以真实 SSID 为名称生成正式 Profile XML，并调用 `netsh wlan add profile` 导入 Windows 系统，使系统永久记住该网络与密码；
  3. 随后安全释放并删除临时 Profile，再命令网卡正式连接到该正式配置（`netsh wlan connect name="<ssid>" ssid="<ssid>" interface="<iface>"`），实现无缝连接与永久记忆。

---

## 4. 自动化测试验证

全套自动化单元测试已在 Clang Release 环境下通过 CTest 完整验证：
- `test_online_profile_xml`：PASSED (0.08s)
- `test_netsh_output`（含 Windows 简体中文「个人资料」解析用例）：PASSED (0.11s)
- `test_online_state`：PASSED (0.34s)
- `test_online_profile_guard`：PASSED (1.53s)
- `test_netsh_client`：PASSED (1.10s)
- `test_online_scanner`：PASSED (0.08s)
- `test_online_guess_runner`（包含取消、续跑、超时、单/多卡并行、正式 Profile 记忆与连接等 21 项断言）：PASSED (30.81s)
- `test_online_models`：PASSED (0.07s)
- `test_online_scan_bridge`：PASSED (0.14s)

**测试结论**：9/9 测试套件全部 100% 通过（总计用时 34.28s）。

