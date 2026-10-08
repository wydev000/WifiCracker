# 握手包工具（格式转换 / 过滤页内信号）实现计划

> 状态：已完成（2026-10-07 初版；2026-10-08 全修收尾 `ctest` 30/30 全绿，含 QML 195 项）
> 日期：2026-10-07
> 进度同步：2026-10-08（全修：门禁/计数/预估口径收尾，明细见 §〇）
> 前置：跑包链路已稳定（`PcapConverter` + `HashMerger` + `RanApExcluder` + `PipelineRunner`），
> 字典工具两期已落地（见 `PLAN-DICT-DEDUP-2026-10-03.md` / `PLAN-DICT-TOOLS-PHASE2-2026-10-05.md`）
> 相关占位：`Main.qml:338-346` 的 `packetToolPage`（`ui/ToolPlaceholderPage.qml`，
> 提示"合并、分割、过滤、修复"）
>
> **用户已定决策（不再讨论，直接执行）**：
> 1. 输入类型不用选，只选输出类型；输出可多选，但可输出哪几种按输入动态启用/禁用。
> 2. 输入列表一次只能是同一种格式（拖拽/添加混格式拒绝），输出格式因此直观一致。
> 3. 哪种转换有弊病/有损，都必须明确说明或提示（三处一致）。
> 4. 没有独立信号列表页；信号显示在过滤页上（包表信号列 + AP 聚合），并可作为过滤条件。

---

## 〇、完成情况（2026-10-08 全修收尾 `ctest` 30/30 全绿；✅=已落地已验证）

- ✅ 抓包底座 `src/capture/`：`CaptureTypes.h/.cpp`、`PcapReader.h/.cpp`（读写+`convertCaptureFile`）、
  `RadiotapParser.h`、`Dot11Parser.h`（§六第 2 组；`Dot11Parser/RadiotapParser` 仅头文件，无 `.cpp`）。
- ✅ 转换/过滤引擎 `src/packet/`：`PacketConvertEngine.h/.cpp`、`PacketFilterEngine.h/.cpp`
  （`validate/estimate/run`，§六第 3 组）。
- ✅ Runner 门面 `src/packet/PacketToolRunner.h/.cpp`（`startConvertFromMap/startFilterFromMap/`、
  `inspectPacketsFromMap/cancel/requestEstimate` + 五信号，§六第 4 组）。
- ✅ 包表模型 `src/packet/PacketListModel.h/.cpp` + 输入列表模型 `src/packet/PacketFileListModel.h/.cpp`
  （§六第 1 组模型部分、第 5 组）。
- ✅ 外部工具薄封装 `src/tools/HcxHashTool.h/.cpp`、`HcxHash2Cap.h/.cpp`；
  `PcapConverter` 扩展 hccapx 输出拆分（已改 `src/tools/PcapConverter.h/.cpp`）；
  `main.cpp` 已按 `AppConfig.hcxTool` 同目录推导三者路径注入（§六第 6 组）。
- ✅ CMake 接线：`src/capture/*.cpp` + `src/packet/*.cpp` 已入 `WIFITOOLS_LIB_SOURCES`，
  五个含 `QML_ELEMENT` 的头已入 `qt_add_qml_module SOURCES`（§六第 1 组 C++ 注册部分）。
- ✅ `ui/PacketToolPage.qml` 真实页（转换/过滤两 Tab）已建：`Main.qml:338-344` 已挂
  `PacketToolPage`，`QML_FILES` 含 Packet 三面板——§一成功标准 1–5 已验（QML 用例覆盖）。
- ✅ `AppConfig.lastDialogDirs` `"packet"` 键已用：两面板 `savedDialogFolder/openFileDialog`
  经 `AppConfig.lastDialogDir("packet")` 读写（§五 5.2 已验）。
- ✅ C++ 测试三件套已建：`tests/test_pcap_reader.cpp/test_packet_convert.cpp/test_packet_filter.cpp`
  已存在，`tests/CMakeLists.txt` 已注册（§九 C++ 部分已验，26/27/28 号测试通过）。
- ✅ QML 测试已加：`tst_QmlComponents.qml` 有 `PacketToolTabsTests`（11 用例：test_00 真模型勾选计数
  + test_01–09 原有 + test_10 门禁/截断/合计口径），
  `tst_MainSmoke.qml` 已断言真实页两 Tab（§一 6 / §九 QML 部分已验，`WifiToolsTest` 通过）。
- ✅ 2026-10-08 全修收尾（已验证 `ctest` 30/30 全绿，QML 195 项）：Start/预览门禁只看勾选数（`PacketFileListModel::enabledCount` +
  两面板 `enabledFileCount` 经 `selectionChanged` 刷新，不再用 `ListView.count`）；过滤 `inspect` 总数/
  截断只认随后 `estimateReady(agg)` 固定文案（`onResultsReady` 包行分支不再正则旧 agg），截断条预览数取
  agg 子句"前 N 包"（不跟 `previewSpin` 实时值）；两面板结果合计/Tooltip 显示
  `共/保留（写出）/有信号` 包计数（抓包→哈希 `withSignal` 记输入侧信号规模，过滤 `withSignal` 记保留包信号数，
  哈希输入恒 0）；转换/过滤预估改为有界前缀抽样（转换每文件前 1MiB、过滤每文件前 2000 包、最多 20 文件，
  大文件按大小外推，QML 线程同步调用不卡 UI）；`PcapWriter` 输出按 `snaplen` 钳制（0→262144），
  pcapng→pcap 输出头取全文件最小 snaplen（预扫一次）。
- ✅ 2026-10-07 收尾修复：pcapng 读 `openPcapng/nextPcapng` 块头按 8 字节读
  （原 12 字节把 body 前 4 字节吞进 hdr，导致 EPB 错位、radiotap 丢失；
  `convert_pcapToPcapngKeepsRadiotap` 与 `run_pcapToPcapAndPcapngKeepsPackets` 已钉死回归）；
  过滤页 `gatePaths` 空列表首批内部混后缀整批拒绝（`mixed=true`，与转换页一致；
  `test_05_filterHashAndMixedRejected` 钉死）。`ctest` 30/30 全绿。

---

## 一、目标与成功标准

在侧栏"握手包工具"页（`workspaceStack` index 2，`objectName: "packetToolPage"` 保持不变）
建成真实 `ui/PacketToolPage.qml`，首版含两个 Tab：**转换**、**过滤**。

| Tab | 输入 | 语义 | 输出 |
|---|---|---|---|
| **格式转换** | N 个同格式文件：`pcap / pcapng / cap / hc22000 / hccapx`（自动识别，不让选输入类型） | 按输出矩阵转格式，可一次多选多种输出 | 每源 × 每输出一份结果（笛卡尔积展开），默认 `工作目录/转换/` |
| **包过滤** | N 个同格式抓包文件（`pcap / pcapng / cap`；哈希无帧结构不可进过滤页；包表只预览首个勾选文件） | 按 **BSSID / ESSID / 信号阈值 dBm / 帧类型 / 时间窗口** 筛包；包序不重排 | 每个源一份过滤后抓包文件（同容器），合法可拖回跑包页 |

**成功标准**（2026-10-08 全修收尾：6 条全部 ✅已验——`ctest` 30/30 全绿，QML 195 项）

1. 输入格式自动显示，无输入类型下拉框；输出五个复选框按矩阵自动启用/禁用，无输入时全禁用。
2. 同批输入列表只能同后缀：混拖/混选整批拒绝或拒新文件，提示文案明确，清空后可换格式。
3. 至少勾选一种输出才能开始（转换）/至少勾选一个输入文件才能开始·预览（两面板 Start/预览门禁只看
   `enabledCount` 勾选数，全去勾即禁用）；一次运行产出多个输出文件，结果表逐行
   `{源文件，输出文件，状态，共/保留/有信号包计数，说明}` 显示，合计行汇总包计数。
4. 所有有损/降级转换在"勾选处副标题+ToolTip、运行前汇总行、日志/结果表说明列"三处可见，文案见 §四。
5. 过滤页打开带 radiotap 的 `pcapng`：包表每包 `dBm` 可见（无信号显示 `—`），设最小信号阈值后
   输出包数减少且文件合法（可拖回跑包页转出同等记录）；无 radiotap 时聚合条明示"无信号信息"。
6. `ctest` 全绿（含新增 C++ 与 QML 用例），`tst_MainSmoke` 占位断言更新后通过。

---

## 二、现状结论（已实测代码与外部工具）

- 转换现状：`src/tools/PcapConverter.h/.cpp` 唯一封装 `hcxpcapngtool --all -o`（抓包→`hc22000`，
  `ConvertResult::{success,message,pairsWritten,records}`）；`PipelineRunner::runPipeline`
  负责批量转换→`recordsReady` 进 `WifiListModel`→`HashMerger::merge` 按 `(MAC,ESSID)` 留最优→
  写 `HB.hc22000`。这是"抓包→可跑哈希"的转换，不是"抓包格式互转"。
- 过滤现状：只有哈希层过滤（`RanApExcluder` 按 `normalizeMac` 规整 MAC 后以 `(MAC + 0x1F + essidText)` 复合键排除历史；
  `HashMerger` 按同键 + `HandshakeQuality::scoreOnly` 去重；`WifiListModel::filterSkipped` 只是显示过滤）。
  包级"按 BSSID/信号/信道留包"今天不存在。- 信号现状：**`hc22000` 里没有信号字段**。`src/model/Hc22000Record.h` 只有
  `type/pmkid|mic/macAp/macClient/essidHex/nonce/eapol/messagePair/sourceFile`，
  `parse/serialize` 严格 9 段 `WPA*`，加字段两边都不认。信号只能从原始抓包的
  `radiotap antenna signal dBm` 直接解析；无 radiotap（非 Monitor 抓包/已剥离）则无信号；
  `hcxpcapngtool` 转换时直接丢弃信号。
- 外部工具（已随包，实测 `--help`，`app/*/tools/MSYS2/hcxtools/` 7.1.2）：
  - `hcxpcapngtool`：输入 `*.pcap/*.pcapng/*.cap`，`-o→hc22000 / --hccapx→hccapx v4 / --hccap→hccap`；
    官方警告 `Do not edit/merge/convert pcapng files!`（只认 tshark/Wireshark；本计划不捆 tshark，自研读写）。
  - `hcxhash2cap`：`--pmkid-eapol(22000)/--hccapx/--hccap/--pmkid → -c cap`；
    官方注明含 EAPOL M3 的转不回去（有损）。
  - `hcxhashtool`：`-i/--hccapx-in/-o/--hccapx-out` 做 `hc22000↔hccapx` + 按 ESSID/MAC/类型过滤分组。
- 跑包侧已就绪：`HashcatRunner::detectMode` 已认 `.hc22000→22000 / .hccapx→2500`；
  参数面板已有 22000/2500 切换（`ui/ParametersPanel.qml:65,195`）。
- UI 参照：`ui/DictionaryToolPage.qml`（TabBar + StackLayout，共用 Runner + Log，
  模型自建、与跑包零耦合）。

---

## 三、关键决策

| 决策点 | 取值 | 理由 |
|---|---|---|
| 输入免选 | 无输入类型控件；格式 = 列表推导（后缀主规则 + 魔数校验） | 用户明确要求；少一个控件少一处口径分歧 |
| 同批单格式 | 列表为空首批必须全同后缀；非空拒异格式；`.cap` 与 `.pcap` 视为不同（只看后缀） | 输出矩阵才直观；`pcap vs cap` 算同类会有歧义，取最直观规则 |
| 输出多选 | 五个复选框，可多选，至少选一；输入为空全禁用 | 用户明确要求一次产出多种 |
| 动态矩阵 | 见 §四矩阵；禁用项必须给 ToolTip 原因 | 哈希无链路层帧，不可还原 pcap/pcapng 是硬约束 |
| 有损明示 | 三处同一套文案（§四） | 用户明确要求；避免"转完才发现跑不了"的投诉 |
| 无独立信号页 | 信号列嵌过滤页包表 + AP 聚合条 + 信号阈值条件 | 用户明确要求 |
| 抓包互转自研 | 新增 `src/capture/` 手写 `pcap/pcapng` 读写，不捆 tshark | 不新增 DLL/许可；保留 radiotap 为信号页铺路 |
| 哈希→哈希/哈希→抓包 | 薄封装 `hcxhashtool / hcxhash2cap`，不自研哈希编解码 | 已打包现成工具；自研哈希=重复造轮子且易错 |
| 与跑包解耦 | 不碰 `PipelineRunner/HashMerger/RanApExcluder/WifiListModel`；输出靠用户拖回跑包页闭环 | 沿用字典工具"零耦合"约定；不污染 `m_cacheMerged` 口径 |
| 包序/行序 | 转换互转与过滤一律保序（只删/只搬/只拼，不重排） | 沿用字典工具"只删不排"硬约定 |
| `hccap` 古董格式 | UI 不暴露 | 五种已够；`hcx` 保留参数仅作兼容 |

---

## 四、转换矩阵与有损文案

### 4.1 动态启用矩阵（`X`=启用，`—`=禁用+原因）

| 输入＼输出 | pcap | pcapng | cap | hc22000 | hccapx |
|---|---|---|---|---|---|
| pcap | X | X | X | X（有损） | X（有损/降级） |
| pcapng | X | X | X | X（有损） | X（有损/降级） |
| cap | X | X | X | X（有损） | X（有损/降级） |
| hc22000 | —（哈希无链路层帧，请用 cap） | —（同左） | X（有损） | X | X（降级） |
| hccapx | —（同上） | —（同上） | X（有损） | X（升级/部分有损） | X |

- 输入为空：五个全禁用，副标题"请先添加同一种格式的输入文件"。
- 未选输出："开始"禁用，悬停"至少选择一种输出格式"。
- 切换输入（清空重加）：记住上次勾选，仅恢复新矩阵下仍启用的项，禁用的自动取消并在日志留一行说明。
- 运行前汇总行示例：`输入 3×pcapng → 输出 pcapng + hc22000（有损），预计 6 个文件`，有损项标警告色。

### 4.2 有损/弊病文案（三处一致：勾选副标题+ToolTip、运行前汇总、日志/结果表说明列）

> 实现时以各工具 `--help` 实测为准，以下为当前 7.1.2 实测 `--help` 整理：

- 抓包→`hc22000/hccapx`："有损：只保留握手哈希，丢弃原始 802.11 帧、radiotap 信号与时序，不可逆。"
- 哈希→`cap`（`hcxhash2cap`）："有损应急导出：含 EAPOL M3 的记录无法转回；无 radiotap、无真实时序；仅供回灌验证，不做无损承诺。"
- `hc22000↔hccapx`："降级/升级：hccapx 已废弃，字段少于 22000，MESSAGEPAIR 按最坏值估算，可能变不可跑；仅为兼容旧工具链提供。"
- `pcapng→pcap/cap`："基本无损，但多 IDB 取最小 snaplen 截断、纳秒精度降级、非 EPB 块与接口注释丢弃，计数显示 truncated/skipped。"
- `pcap→pcapng`："正常无损搬运；源 snaplen 截断包保持截断，不补帧。"

---

## 五、UX 行为细节

### 5.1 输入：免选 + 单格式列表（转换/过滤共用约束）

- 推导规则：①主规则=小写后缀（`.pcap/.pcapng/.cap/.hc22000/.hccapx`，大小写不敏感）；
  ②校验规则=轻量魔数抽查（`pcap` 全局头 / `pcapng SHB` 魔数 / 文本 `WPA*` 首行 /
  `hccapx` 按"文件大小是 393 整数倍 + 首字节版本"校验——`hccapx` 无文件魔数，是定长记录拼接），
  坏文件只拒该文件并标红，不中断已有列表。
- 列表为空：首批拖入/多选必须全同后缀，否则整批拒绝："一次只能加入同一种格式，请分批转换"。
- 列表非空：新文件与现有后缀不同则拒绝新文件，保留旧列表："当前为 *.pcapng，如需转换其他格式请先清空"。
- 文件对话框 `filter` 动态收紧为当前格式；为空时放开五种全选。
- QML 层先拦（即时提示），C++ 引擎入口再做一次同格式校验（防外部调用绕过），错误码与文案统一。

### 5.2 转换 Tab 落盘

- 默认输出目录 `工作目录/转换/`，复用 `AppConfig.lastDialogDirs` 记忆目录（新增 `"packet"` 键，
  实现时 grep `lastDialogDir(` 确认与现有键无冲突）。
- 文件名 `<原名>.<新后缀>`，多输入×多输出笛卡尔积展开；`.part` 原子改名，取消删 `.part`。
- 输出与输入同格式同目录时（如 `a.cap → a.cap`）不直接覆盖源文件：强制改名（如 `a_converted.cap`）
  或弹确认，由实现时二选一并在 QML 测试钉住。
- 结果表列 `{源文件，输出文件，状态，说明}`；`hcxhash2cap` 遇 M3 逐条记 `skipped(M3)`，不判整任务失败。

### 5.3 过滤 Tab：信号嵌页内（无独立信号页）

- 布局：顶部条件区 + 中部包表（含信号列）+ 顶部聚合条 + 底部输出与日志。
- 包表列：`# / BSSID / STA / 帧类型 / 信号dBm / 信道-频率 / 时间戳 / 长度`；
  包表预览默认只加载前 N 包（`previewLimit`，默认 5000；设 0 = 全量预览，大文件会卡），
  限制生效时包表底部常驻提示条"仅预览前 N 包（共 M 包），完整结果以运行输出为准"，`inspect` 跑完才知道 M 则先显示"加载中…"；
  无信号显示 `—`；包表只预览首个勾选文件（`currentPreviewPath` 取 `enabledFiles()[0]`）。
- 聚合条：`共 N 包 / 有信号 M 包 / 最强 -x dBm(BSSID) / 最弱 -y dBm`；
  无 radiotap 显示"无信号信息（非 Monitor 抓包或已剥离）"；
  AP 聚合胶囊可点击（纯视图过滤包表，不改文件；点中已选 AP = 取消，点别的 = 切换，"全部"清除；新预览清空旧过滤）。
- 聚合条：`共 N 包 / 有信号 M 包 / 最强 -x dBm(BSSID) / 最弱 -y dBm`；
  无 radiotap 显示"无信号信息（非 Monitor 抓包或已剥离）"。
- 过滤条件（全部可关，全关=原样拷贝；与 `DictFilter` 四条件同构）：
  BSSID 白名单（多 MAC，直接复用 `RanApExcluder::normalizeMac`，大小写/冒号不敏感）/
  ESSID 关键字（先从 beacon/probe-resp 建 BSSID→ESSID 映射，建不出归"未知 ESSID"，默认保留并计数）/
  **最小信号 dBm（如 -70，只丢有信号且弱于阈值的包，无信号包保留并在日志说明）** /
  只留握手相关帧（EAPOL + beacon/probe，可选默认关）/ 时间窗口（可选默认关）。
- 点击 AP 聚合行过滤包表（纯视图过滤，不改文件；实现为聚合胶囊 + `PacketListModel.applyBssidFilter/clearBssidFilter`，保序只藏不排）。
- 过滤页输入只接受抓包三件套；哈希文件拖入过滤页时拒绝并提示"哈希无帧结构，请用转换页"。

---

## 六、实现分组

- ⬜ QML（`ui/PacketToolPage.qml` 新建，`objectName` 保持 `packetToolPage`；
  `CMakeLists qt_add_qml_module` 的 `QML_FILES` + `SOURCES` 两处注册（新 Panel 入 `QML_FILES`，
  含 `QML_ELEMENT` 的 `PacketToolRunner/PacketFileListModel/PacketListModel` 头文件入 `SOURCES`，
  否则类型注册代码缺 include；见 `CMakeLists:63-109` 注释）；
  `SideRail/workspaceStack` 索引不动：0跑包/1猜密码/2握手包工具/3字典工具）：
  `PacketConvertPanel`（输入列表 + 输出复选组 + 开始/取消 + 结果表）+
  `PacketFilterPanel`（条件区 + 包表 + 聚合条 + 输出），复用 `DictFileList/Modern*` 样式；
  输入列表模型新建 `PacketFileListModel`（照抄 `HandshakeListModel` 结构：文件名/大小/修改时间/勾选/状态，
  不复用 `DictionaryListModel`——那是字典专用，带目录项与 `PathState` 探测）+ 共用 `LogListModel`。
- ✅ 抓包底座（新增 `src/capture/`，纯 C++ 无 Qt 依赖）：`PcapReader`（`pcap全局头+包头/pcapng SHB/IDB/EPB`，
  大小端+纳秒，流式 O(1)）+ `PcapWriter`（`PcapReader.h` 同文件：互转，原样搬运包数据保留 radiotap，
  输出按 `snaplen` 钳制）+
  header-only `RadiotapParser`（取 antenna signal dBm，缺字段 nullopt）+
  `Dot11Parser`（取 BSSID/STA/帧类型，EAPOL 仅标记不做 MIC 验证）。
- ✅ 转换/过滤引擎（新增 `src/packet/PacketConvertEngine + PacketFilterEngine`）：
  `validate/estimate/run` 签名照抄 `DictFilter/DictMerge/DictSplit`（`validate` 返回 `QString`，空=通过；
  estimate 按前 1MiB 抽样（对齐 `DictToolRunner:123` 每文件 1MiB、最多 20 文件）；
  进度经 `dictio::reportProgress` 按字节口径上报，run 单遍流式，支持取消）。
- ✅ Runner 门面（新增 `PacketToolRunner: QObject QML_ELEMENT`，仿 `DictToolRunner` 后台 `std::thread` +
  `finished(bool,QString)/resultsReady(QVariantList)/logLine(QString)/progressChanged(int,QString)/estimateReady(QString)`
  五信号（签名照抄 `DictToolRunner.h:128-132`，不新增信号名）+ `running/percent/statusText` 属性与 `runningChanged`、
  `cancel/requestEstimate` 入口（对齐 `DictToolRunner.h:98-125`））：
  `startConvertFromMap/startFilterFromMap/inspectPacketsFromMap/cancel/requestEstimate`；
  `resultsReady` 行 `{sourcePath,outputPath,status,total,kept,withSignal,note}`。
  并发口径（按实现串行）：Runner 单后台线程单任务（运行中再点开始直接拒绝），
  笛卡尔积在引擎内双层循环逐个落盘，无线程并行；取消时停掉在跑的并杀掉排队的。
- ✅ 包表模型（新增 `PacketListModel: QAbstractListModel QML_ELEMENT`，角色
  `bssid/sta/type/rssi/channel/time/len`）：仅承载 `inspect` 结果作视图展示，不持久化，不进跑包页。
  `inspect` 按预览选项只解析前 N 包（限制可关，关闭=全量预览），全量只在 `run` 时流式过，避免几十万包一次进内存；
  QML 测试钉住"预览截断提示条存在"。
- ✅ 外部工具薄封装（新增 `src/tools/HcxHashTool + HcxHash2Cap`，`QProcess`；`PcapConverter` 扩展
  `--hccapx` 输出——注意 `PcapConverter::convert` 当前把 `records=Hc22000Parser::parseFile(output)` 写死在内部，
  输出 hccapx 时该解析必空（hccapx 是二进制），需拆"调工具"与"解析记录"两步，hccapx 路径跳过解析）：
  `hcx*` 为追加语义，调用前先删旧输出（沿用 `PcapConverter` 教训）；
  工具路径由调用方经 `setToolPath` 注入（对齐 `PcapConverter::setToolPath`），`main.cpp` 按 `AppConfig.hcxTool`
  同目录推导三者路径传入。
- 不改：`Hc22000Record` 字段、`HashMerger/RanApExcluder` 键、`PipelineRunner` 管线、`WifiListModel`。

## 七、公共 API / 数据流

- `wifitools::capture::{PacketInfo{bssid,sta,frameType,rssiDbm(optional<int>),freqMhz,channel,timestampUs,len},
  PcapStats{packets,withSignal,truncated,skipped}}`；
- `wifitools::packet::{PacketConvertOptions{inputs,outputs,outputDir},
  PacketFilterOptions{bssids,essidKey,minDbm,handshakeOnly,timeWin},
  PacketFileResult{src,dst,status,note}}`；
- 数据流：文件列表（QML）→ `validate`（即时）→ 转换 `run` / 过滤 `inspect→run`（后台）→
  `resultsReady+logLine`（主线程表/日志）→ 用户手动拖回跑包页（`PcapConverter::convert` 口径不变）。
- （二期可选，未定：跑包页 WIFI 行是否按 `(MAC,ESSID)` 键 JOIN 显示信号装饰列；本期 `WifiListModel` 不动。）

## 八、边角与失败模式

- 混合后缀整批拒绝时列表不变；单坏魔数文件只拒该文件。
- `snaplen` 截断、`FCS` 尾部、radiotap 版本非 0/越界→计数后按无信号/截断保留，不丢整文件。
- ESSID 映射缺失→"未知 ESSID"默认保留；中文/超长路径全经 `PathUtils`，不拼命令行字符串。
- `.part` 原子写 + 取消删 `.part`；`hcx*` 调用前删旧输出（防 `-o` 追加重复）。

## 九、测试与验收

- ⬜ C++（`tests/test_pcap_reader.cpp/test_packet_convert.cpp/test_packet_filter.cpp`，
  注册 `tests/CMakeLists.txt`，沿用 `_test_env` 的 TEMP/TMP 重定向）：
  同格式校验（混批/大小写/坏魔数）、矩阵禁用（`hc22000→pcap` 拒绝）、`pcap↔pcapng` 往返包数一致
  且 radiotap 保留、信号阈值过滤（弱包丢、无信号留）、M3 跳过计数、无工具时 `QSKIP`。
- ⬜ QML（`tst_QmlComponents.qml` 追加（当前 `PacketToolTabsTests` 11 用例：test_00 真模型勾选计数
  + test_01–09 原有 + test_10 门禁/截断/合计口径）+ `tst_MainSmoke.qml` 真实页两 Tab 断言已更新）：
  混拖提示、输出复选动态启用、零输出点开始报错且不调 runner、注入 `resultsReady` 结果表正确、
  有损副标题存在、过滤页信号列 `—` 与阈值过滤联动、预览截断提示条存在、预览限制设 0 = 全量、
  AP 胶囊点击纯视图过滤。
- 验收手册：同一 `pcapng` 一次勾 `pcapng+hc22000` 双输出落盘且 `hc22000` 记录数与直接转换一致；
  过滤页设 `-70dBm` 输出仍合法并可拖回跑包；`hc22000→cap` 在结果表看到 M3 跳过说明。

## 十、显式假设（按此做，不再问）

- 不捆 `tshark`，不新增 DLL/许可；`.cap` 即 `libpcap` 同容器；古董 `hccap` 不在 UI 暴露。
- 信号只读 `radiotap antenna signal dBm`，不做距离估算；频率→信道换算不出显示频率原文。
- 合并/拆分/修复不在本版（占位 hint 的后三项后续迭代），互转保留 radiotap 即为信号过滤铺路。
