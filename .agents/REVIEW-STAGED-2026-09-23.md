# 暂存代码全面审查报告（2026-09-23）

> 审查范围：`git diff --cached` 的全部暂存更改（cracked.txt 键集化重构 + LogListModel 有界化 + LogPanel 重写 + ParametersPanel 重构 + 测试更新）。
> 审查手段：`qt-cpp-review` + `qt-qml-review` 两个技能（确定性 lint + qmllint）＋ 12 个并行子子代理深析。
> 结论：无高危回归；C++ 侧 1 项确认 bug + 若干数据完整性 investigation target；QML 侧 2 项必改布局/度量问题。

---

## 1. 审查范围

| 语言 | 文件 |
|------|------|
| C++ | `src/pipeline/PipelineRunner.h/.cpp`、`src/ui/LogListModel.h/.cpp`、`src/ui/WifiListModel.h/.cpp`、`tests/test_hashcat_run.cpp`、`tests/test_wifi_list_model.cpp` |
| QML | `Main.qml`、`ui/LogPanel.qml`、`ui/ParametersPanel.qml`、`ui/WifiPanel.qml`、`tests/tst_QmlComponents.qml` |
| Markdown | `doc/UI-DESIGN.md`（LogListModel 接口行） |

变更主题：
1. **绿标唯一真相源 = cracked.txt 键集**：移除 potfile 密码学校验判绿（`PotfileExporter::match`、`mergePotfileToCrackedFile`、`m_potfileKeys` B1 保护），`crackedRecordsReady` 载荷改为 `{line, password, mac, key}`，`exportCracked` 改从 password.txt/cracked.txt 两个 5 字段清单借密码。
2. **LogListModel 内存有界**：新增 `maxRows`（默认 5000）+ `trimFromFront`，`plainText` 属性移除，新增 `allText()`/`copyAll()`。
3. **LogPanel 重写**：Flickable+TextArea → ListView 逐行 delegate（分级着色）、空行渲染、跟随底部逻辑、复制按钮。
4. **参数面板布局重构**、tab 顺序调整、hashcat 交互块间空行分隔。

---

## 2. Qt C++ Code Review Report

**Files reviewed**: 8
**Issues found**: 2 lint + 10 deep + 5 investigation（另见 2.4 验证通过清单）

### 2.1 Lint findings（仅新增行；既有风格项注明未计入）

#### [L-CPP-1] `trimFromFront` 无 first>last 防御
- **File**: `src/ui/LogListModel.cpp:104`
- **Rule**: **MDL-4**
- **Finding**: `beginRemoveRows(0, count-1)` 未内嵌守卫。当前调用方均保证 `count≥1 且 count≤size`（append 后 excess≤1；setMaxRows 已 `qMax(1, rows)` clamp），但函数本身不自证，未来误用即违反 QAIM 契约。
- **Mitigation**: 入口加 `if (count <= 0 || count > m_items.size()) return;`

#### [L-CPP-2] `qMax` 用于整数 clamp
- **File**: `src/ui/LogListModel.cpp:91`
- **Rule**: **DEP-7**
- **Finding**: `qMax(1, rows)` 建议改 `std::max`（本项目 C++23 + 编码约定优先新特性）。
- **Mitigation**: `std::max<int>(1, rows)`。

**未计入的既有 lint**（不在变更行内）：PipelineRunner.cpp:737/830/847 PAT-12 非 const range-for；PipelineRunner.h:190-221 VAR-3 直接花括初始化；LogListModel.h:32 / WifiListModel.h:32 ENM-2 无底层类型枚举；LogListModel.cpp:31 / WifiListModel.cpp:65 MDL-7 data() default case；tests/test_wifi_list_model.cpp:103/181/203 ERR-1 QFile::open 未检查。

### 2.2 Deep analysis findings

#### [D-CPP-1] `copyAll()` 空剪贴板解引用 —— 确认 bug
- **File**: `src/ui/LogListModel.cpp:86`
- **Category**: Error Handling | **Confidence**: 90/100
- **Finding**: `QGuiApplication::clipboard()` 在无剪贴板平台/headless 下可返回 null，直接 `->setText()` 崩溃。Windows 部署与 offscreen 测试平台均有效（QOffscreenClipboard），属健壮性缺口。
- **Trace**: 复制按钮 → `LogListModel::copyAll()` → `clipboard()->setText`。
- **Mitigation**: 判空后优雅跳过或记日志。

#### [D-CPP-2] `autoExportCracked=false` 时本轮新破解不再变绿 —— 行为回归
- **File**: `src/pipeline/PipelineRunner.cpp:616-654`
- **Category**: Data/Behavior | **Confidence**: 70/100
- **Finding**: `emitCrackedRecords` 只取 `m_crackedKeys`（仅 `appendNewCrackedFromOutfile` 更新，而它以 `autoExportCracked` 为门先短路）。旧 potfile 路径在关停开关时仍保留「会话内临时绿标」；新路径开关注销时，hashcat `-o` 仍写 password.txt（不受开关控制）但 worker 缓存从不并入，`crackedRecordsReady` 永不触发，WIFI 行整轮不变绿。测试仅覆盖 autoExport=true 流（`testCrackedFileDrivenGreen`）。
- **Trace**: `emitCrackedRecords → appendNewCrackedFromOutfile(early-return on !autoExportCracked) → m_crackedKeys.count(key)` 查不到 → 无 infos → 无 applyCrackedInfos。
- **Mitigation**: 确认是否有意简化；若非有意，开关关闭时也做一次不依赖开关的 password.txt 尾部并入（或收尾兜底并入），补 toggle-off 测试。

#### [D-CPP-3] 锁内写入 vs 无锁读 —— cracked.txt 快照短暂失真
- **File**: `src/ui/WifiListModel.cpp:415-425`（exportCracked ingest）、`src/pipeline/PipelineRunner.cpp:562-575`（loadCrackedFileState）
- **Category**: Thread Safety | **Confidence**: 65/100
- **Finding**: 写侧两侧均持 `PathUtils::historyWriteMutex()`（worker `appendNewCrackedFromOutfile`、主线程 `RanApListModel::persistPending`）；读侧（`loadCrackedFileState`、`exportCracked` 的 `parseFile`）不持锁。最坏读到写入瞬间的半截快照：键集整轮失真、导出漏掉刚 flush 行的密码。无字节撕裂、自愈。
- **Mitigation**: 读文件也取同一互斥锁，或 size 校验双读。

#### [D-CPP-4] worker 去重缓存盲视主线程插入 —— cracked.txt 同键重复
- **File**: `src/pipeline/PipelineRunner.cpp:497-505`
- **Category**: Thread Safety | **Confidence**: 60/100
- **Finding**: `appendNewCrackedFromOutfile` 只对内存 `m_crackedKeys`（管线启动快照）去重；主线程「标记为已破解 → persistPending」先写空密码行，worker 后追加真实密码行 → 同键落两行、密码分叉；两侧都只读内存集、不重读文件当前键集。违反 v0.2「按 key 去重」不变式。
- **Mitigation**: 两个追加路径都在同一互斥锁内先重读文件键集，或主线程写后驱动 worker 缓存失效。

#### [D-CPP-5] `exportCracked` 首遇优先 `emplace` 永久遮蔽新密码
- **File**: `src/ui/WifiListModel.cpp:413-425`
- **Category**: API/Data | **Confidence**: 68/100
- **Finding**: 先 ingest cracked.txt 再 password.txt，`emplace` 首胜不覆写——旧会话键的旧密码永远盖住 password.txt 中的更新密码；worker 缓存 `m_crackedPwdByKey` 同样只在「新键插入」时写入。导出可长期输出过期密码，且会话内无刷新。
- **Trace**: `exportCracked → ingest(crackedTxt) → emplace → ingest(passwordTxt)` + `appendNewCrackedFromOutfile` 的 `if (m_crackedKeys.count(key)) continue;`。
- **Mitigation**: 证据优先级改为「越新越好」（按 mtime 或 password.txt 后到覆盖），或文档明示首胜冻结 + 提供手动覆盖。

#### [D-CPP-6] 绿标但无密码状态本次运行永久存在
- **File**: `src/pipeline/PipelineRunner.cpp:627-650`、`src/ui/WifiListModel.cpp:437-443`
- **Category**: Data Integrity | **Confidence**: 65/100
- **Finding**: 密码只来自 5 字段清单，键命中但两文件都无该键密码（历史 potfile-only 破解、手动空密码行）→ 整轮绿标无密码、导出只写名字。旧 potfile 逐块密码学重推导可每次恢复；新路径 `loadCrackedFileState` 只填非空密码、`emitCrackedRecords` 命不中即空。符合文档化「cracked.txt 为唯一真相」设计，但需产品确认。
- **Mitigation**: 若需恢复，管线入口一次性从 potfile 播种缓存（非逐块）。

#### [D-CPP-7] `LogListModel` 满额后每 append O(N) 前移 + 双模型通知
- **File**: `src/ui/LogListModel.cpp:56-58, 102-107`
- **Category**: Performance | **Confidence**: 72/100
- **Finding**: 5000 满额后每行 append = `beginInsertRows/endInsertRows` + `beginRemoveRows(0,count-1)/endRemoveRows`，`QVector::remove(0,1)` 前移全部元素并让 ListView 每行索引平移一次。hashcat 流式状态块下放大（实际每状态块 ~10-15 行，有界但热路径无谓翻滚）。
- **Trace**: `append → trimFromFront → QVector::remove + 2× begin/end*Rows → ListView relayout`。
- **Mitigation**: 迟滞批量修剪（如超限 64 才一次删 64），或改环形缓冲使前移 O(1)；保持逐行插入通知以维持贴底。

#### [D-CPP-8] `crackedRecordsReady` 的 `mac` 字段无人消费
- **File**: `src/pipeline/PipelineRunner.cpp:647`
- **Category**: API | **Confidence**: 68/100
- **Finding**: 载荷四处字段文档化（PipelineRunner.h:130），`applyCrackedInfos` 只读 line/password/key，`mac` 死字段，契约不对称。
- **Mitigation**: `applyCrackedInfos` 用 `mac` 做规范化 MAC 兜底匹配，或从 emit 处与头文档删除。

#### [D-CPP-9] `syncCrackedFromKeys` 清空密码、非管线刷新后绿行无密码
- **File**: `src/ui/WifiListModel.cpp:251-263`
- **Category**: Model Contracts | **Confidence**: 68/100
- **Finding**: 移除 `m_potfileKeys` 后 `else` 分支无条件 `password.clear()`，`if` 分支不回填。非管线路径触发 `refreshWifiStates()`（QuanAppConfig 拖入清单、手动改 cracked.txt、启动转换）后绿行密码为空，须等下一状态块 `applyCrackedInfos` 才回填。`dataChanged({CrackedRole, PasswordRole})` 发射正确，属数据空缺非信号违约。
- **Trace**: `refreshWifiStates → syncCrackedFromKeys(crackedModel.allKeys())` → `password.clear()`。
- **Mitigation**: `syncCrackedFromKeys` 携带 5 字段密码 map，同一遍补回。

#### [D-CPP-10] 追加打开 cracked.txt 失败时静默返回且不回滚预插键
- **File**: `src/pipeline/PipelineRunner.cpp:523-525`
- **Category**: Error Handling | **Confidence**: 65/100
- **Finding**: `ofstream` 打开失败直接 `return`，不记日志、不回滚 `insertedKeys`；下轮重读会误判「已见」而永久跳过该行。与写失败（含 rollback + emitLog）路径不一致。
- **Mitigation**: 与写失败一致：打开失败回滚预插键并记错误日志。

### 2.3 Investigation targets

#### [I-CPP-1] `allText()` 契约 vs 行为：空分隔行被跳过
- **File**: `src/ui/LogListModel.h:49`（头注释）/ `.cpp:74-78`（实现）
- **Confidence**: 62/100
- **Finding**: 头注释承诺「每行 HH:mm:ss 内容」全量；实现显式跳过 `text.isEmpty()` 行。这些空行是 `runPipeline` 状态块分隔符（PipelineRunner.cpp:1008）并由 LogPanel 渲染为可见空行——复制的纯文本与所见视图不一致。
- **Unverified**: 产品是否要求复制结果带空行。
- **How to verify**: 查看复制按钮用途；若需所见即所得，保留空行（时间戳+空内容）而非跳过。

#### [I-CPP-2] `setMaxRows` 先 emit `maxRowsChanged` 再 trim
- **File**: `src/ui/LogListModel.cpp:89-100`
- **Confidence**: 60/100
- **Finding**: 通知发布在 excess 计算/修剪之前；若 QML handler 重入 append，外层 excess 基于变更后状态计算。追踪显示嵌套路径恰好收敛正确，但顺序邀请重入 bug。
- **Unverified**: 无实际 handler 连 maxRowsChanged，重入仅在理论上。
- **How to verify**: 给 maxRowsChanged 接一个会 append 的 handler 跑压力测试。

#### [I-CPP-3] `exportCracked` 无条件全量解析两个清单文件
- **File**: `src/ui/WifiListModel.cpp:413-425`
- **Confidence**: 72/100
- **Finding**: 即使 `m_items` 全带密码或为空，也 `parseFile` 整个 password.txt + cracked.txt（每条都做 MAC 归一化 + ESSID 解码分配）。
- **Unverified**: password.txt 实际规模未知（长期运行可达数十 MB）。
- **How to verify**: 先扫 `m_items` 是否有绿标空密码项，无则直接写盘。

#### [I-CPP-4] `allText()` `reserve(m_items.size()*32)` 魔法数
- **File**: `src/ui/LogListModel.cpp:73`
- **Confidence**: 60/100
- **Finding**: 时间戳 10 字节，但 hashcat 状态行远超 32，常低估导致扩容再分配；短行又高估。纯启发式、无正确性影响。
- **How to verify**: 无；建议按 40 或去掉魔法数。

#### [I-CPP-5] password.txt 读尾 ifstream 打开失败静默返回
- **File**: `src/pipeline/PipelineRunner.cpp`（`appendNewCrackedFromOutfile` 读 password.txt 尾段处）
- **Confidence**: 60/100
- **Finding**: 与 cracked.txt 追加打开失败同类的静默失败：`ifstream::open` 失败直接 return 不记日志。影响轻于 D-CPP-10（读失败仅漏一轮轮询，下轮再读），但同为「失败无痕迹」模式。
- **Unverified**: 未确认读侧是否与写侧同一打开错误路径。
- **How to verify**: 核对函数中 ifstream 打开成功判定后是否 `emitLog`；与 D-CPP-10 一并加统一错误日志。

---

### 2.4 审查确认无问题（非问题清单）

以下代理已逐一核查、确认非缺陷，供回归时参考（不重复上报）：

- **单 worker 线程模型**：`runPipeline` 跑在唯一 `std::thread`（start 先 join、finalize 先 detach 再重建），`m_crackedKeys`/`m_crackedPwdByKey`/`m_recordsAll` 无需额外锁。
- **跨线程信号均为排队连接**：`crackedRecordsReady`/`crackedLinesAdded`/`crackedFileUpdated`/`logMessage` 走 AutoConnection（发送方 worker、接收方主线程），payload 为已注册队列元类型，无直连死锁风险。
- **写侧互斥有效**：worker `appendNewCrackedFromOutfile` 与主线程 `RanApListModel::persistPending` 两条写 cracked.txt 路径均持 `historyWriteMutex`，不会行交错/截断损坏（读侧才无锁，见 D-CPP-3）。
- **worker 侧 potfile 读取已彻底移除**：`PotfileExporter.h` 包含、`m_potfileKeys`、`mergePotfileToCrackedFile` 全仓库无残留引用（grep 零命中）；唯一 potfile 写入方为 hashcat 子进程本身。
- **RAII 与失败回滚**：ofstream/ifstream 均为栈对象；写失败路径含 rollback + `emitLog` + flush 校验（D-CPP-10 只差打开失败分支）。
- **变更无新跨线程裸指针/共享 allText 等静默契约破坏**：Agent2/Agent4 复核通过。

### 2.5 C++ 汇总表

| Category | Lint | Deep | Investigate | Total |
|----------|------|------|-------------|-------|
| Model Contracts | 1 | 1 | 1 | 3 |
| Thread Safety | - | 2 | 0 | 2 |
| Error Handling | - | 2 | 1 | 3 |
| API/Data | - | 2 | 1 | 3 |
| Performance | 1 | 1 | 2 | 4 |
| Data Integrity/Behavior | - | 2 | 0 | 2 |
| **Total** | **2** | **10** | **5** | **17** |

---

## 3. QML Code Review Report

**Files reviewed**: 5
**Issues found**: 0 确认崩溃 bug + 7 deep + 2 investigation
**qmllint**: ran（6.11.2，`C:\Qt\6.11.2\mingw_64\bin\qmllint.exe`）

### 3.1 Lint findings（Phase 1 + 1b）

**Python linter（47 规则）：**
- `ui/LogPanel.qml:35` ORD-1 `blankRowHeight` 属性声明在子对象之后（绑定构造后求值，无害）。
- `ui/LogPanel.qml:71` PRF-3 `clip: true`（ListView 场景可接受）；`:79` ORD-1 id after attached。
- `ui/LogPanel.qml:82` STY-3 anchors 点记法（应组记法）。
- `ui/LogPanel.qml:116` **JS-2 误报**：该行实为 `visible: model.text !== ""`（严格不等，`!==`），linter 正则把 `!==` 中的 `!=` 误判为宽松比较，已人工核对。
- `ui/ParametersPanel.qml` 整片 ORD-1 / STY-3（61-288 行 property 在 attached 之后、anchors 点记法等）——绝大多数为重构前既有风格，仅 61-65 行为新增。
- `ui/WifiPanel.qml:16/17` BND-2 命令式赋值破坏绑定（既有，`showExportHint` 内），`:149` LAY-2 布局内 width/height（既有）。
- `tests/tst_QmlComponents.qml`：新增测试沿用既有 `Qt.createQmlObject`（LDR-3）与 `model.roleName`（DEL-1）风格，与全文件既有模式一致，未新增新债。
- `Main.qml`：变更行无 lint。

**qmllint（类型级）关键项：**
- `ui/LogPanel.qml` delegate 内 `model.text/time/level`、`root.*` 全部 **未限定访问**：无 `required property var model` 声明、文件无 `pragma ComponentBehavior: Bound`。运行时可解析（id 链 + QQmlDelegateModel 注入），但拼写错误静默变 undefined（`:112` 空行判定错当普通行、`:141` 颜色回退默认），qmllint/qmlsc 无法静态捕获（见 D-QML-7）。
- `ui/ParametersPanel.qml`、`ui/WifiPanel.qml`、`Main.qml` 的 `AppConfig.*` 未限定访问为全项目既有模式，不在本次 diff 引入，未计入。
- `Main.qml` 的 import 未找到（WifiTools 为 C++ 模块，需完整构建环境解析）为工具环境噪音，非代码问题。

### 3.2 Deep analysis findings

#### [D-QML-1] 竖直滚动条被 reparent 进 ColumnLayout —— 布局引擎覆盖 anchors（必改）
- **File**: `ui/LogPanel.qml:78-87`
- **Category**: Layout & Anchoring | **Confidence**: 88/100
- **Finding**: `ScrollBar.vertical { parent: logView.parent ... }` 现在 reparent 到**顶层 ColumnLayout** 本体。Qt Quick Layouts 对每个子项做几何管理（`QQuickLayoutBase::itemChange` 捕获 `ItemChildAddedChange`），下一布局 pass 将覆盖 `anchors.top/bottom/left` —— 滚动条不再贴 `logView.right`，而是作为一块隐式尺寸内容排在列底部、并挤掉 ListView 一个布局行高。旧实现 reparent 到普通 `Item` 包装层，本次改写删掉了该层。AsNeeded 出现时功能可用但视觉错位。
- **Trace**: `ScrollBar.vertical` → `parent: logView.parent`（ColumnLayout）→ `ItemChildAddedChange` → 布局几何覆盖 anchors。
- **Mitigation**: 仿照 ParametersPanel 的 `paramScroll` 写法：ColumnLayout 内先包一层普通 `Item`（非布局）承载 ListView，滚动条 reparent 到该包装 Item。

#### [D-QML-2] 空行高度基准与真实行度量不一致（必改）
- **File**: `ui/LogPanel.qml:26-35, 112`
- **Category**: Layout & Delegates | **Confidence**: 88/100（5 个独立代理命中同一处）
- **Finding**: `rowHeightSample` = 隐藏 `TextEdit`，`font.pixelSize: 11`、无 padding；真实行 = `Label/TextEdit` 于 `font.pixelSize: 12` + `padding: 2`。空分隔行高度 ≈ 11px 行高 ≈15px，普通单行 ≈ 12px 行高 + 4 ≈21px，系统性偏短约 4-6px，与注释「与单行日志行高一致」相悖。新测试 `tst_QmlComponents.qml:2206` 断言 `d1.height === d0.height` 仅在偶然字体度量下成立（多环境必挂的假阳性断言）。且 `blankRowHeight` 是一次性静态绑定，主题/字体运行时变化不更新。
- **Trace**: `root.blankRowHeight → rowHeightSample.implicitHeight`（11px/无 padding） vs `rowContents.implicitHeight`（RowLayout=Label 12px/pad2 + TextEdit 12px/pad2）→ delegate `height: model.text==="" ? blank : rowContents.implicitHeight`。
- **Mitigation**: 让采样 TextEdit 的 font/padding 与 `logRowText` 完全一致（12px、padding 2），或直接测量一条真实单行 delegate 的 `rowContents.implicitHeight` 作基准；再跑 `test_blankLineRendersAsGap` 验证。如需响应主题变化，改用每条空行真实行内同参渲染。

#### [D-QML-3] `Qt.callLater` 闭包在面板销毁后仍解引用 `logView`
- **File**: `ui/LogPanel.qml:102-106, 173`
- **Category**: Component Loading & Lifecycle | **Confidence**: 74/100
- **Finding**: `scheduleFollow()`（`rowsInserted`/`contentHeightChanged` → callLater）与 `Component.onCompleted: Qt.callLater(positionViewAtEnd)` 都跨事件循环捕获 `logView`。生产环境 LogPanel 常驻 StackLayout（左栈页切换不销毁），主要是窗口销毁瞬间 worker 仍在 emitLog 时风险；测试 `panel.destroy()` 同路径。属关停窗口，不常触发但仍应防御。
- **Trace**: `rowsInserted → scheduleFollow → Qt.callLater → panel.destroy() → 闭包读 logView.followingTail`。
- **Mitigation**: 闭包内对 `logView` 访问前判空/早期返回，或 `Component.onDestruction` 撤销挂起标记；最快做法是把 `followingTail` 快照进闭包并在对象已销毁时跳过 `_followScheduled` 写入。

#### [D-QML-4] 前删（trimFromFront）可与 atYEnd 竞序，把「跟随底部」锁死为关（补测缺口）
- **File**: `ui/LogPanel.qml:168-170` 配合 `src/ui/LogListModel.cpp:102-107`
- **Category**: ListView & Delegates | **Confidence**: 62/100
- **Finding**: `followingTail` 仅在 `contentYChanged → atYEnd` 时更新。两个竞序触发源都会把「跟随」锁死为关：
  - **前删布局竞序**：trim 删前删行的同一布局 pass 中 `contentHeightChanged` 与 `contentYChanged` 相对顺序未定义——若 `contentYChanged` 先到而 contentHeight 仍为删前行大值，`atYEnd` 瞬时 false → `followingTail=false`；随后 `scheduleFollow` 被开关短路、无 `atYEndChanged` 连接兜底 → 整场不再自动贴底。
  - **手动 positionViewAtEnd 回弹**：`Qt.callLater(positionViewAtEnd)` 执行时 re-emit `contentYChanged`，同样出现 true→false→true 瞬时窗口，第二次回 true 时若 `followingTail` 已被写 false 则恢复失败。
  - 顺序一旦确定则行为确定，但脆。新增测试只 append 到 360 行（默认 maxRows=5000），**前删路径零覆盖**。
- **Trace**: `append → beginInsertRows/endInsertRows → beginRemoveRows(0,count-1)/endRemoveRows → ListView 位置管理 → contentYChanged → followingTail=atYEnd(瞬时 false) → contentHeightChanged → scheduleFollow(被门短路)`。
- **Mitigation**: 改由 `atYEndChanged` 信号驱动跟随态（该信号每次真实底部转换才发一次），或在 `Qt.callLater` 闭包内重新求 `atYEnd` 作门；并补「小 maxRows（如 20）下贴底 + 连续 append 触发前删后仍贴底」与「滚离底部 + 前删后不跟随」两个回归测试。

#### [D-QML-5] 整行宽 `selectByMouse` TextEdit 吞掉 ListView 拖拽滚动
- **File**: `ui/LogPanel.qml:132-145`
- **Category**: ListView & Delegates | **Confidence**: 75/100
- **Finding**: delegate `TextEdit` `Layout.fillWidth: true` + `selectByMouse: true`，行面上除 8px 时间戳列与 8px 滚动条外全为文本抓取区——用户在日志文本上按住拖动触发文本选择而非列表滚屏；拖动滚动态仅剩时间戳/滚动条。滚轮与滚动条仍可用，属 UX 危害。
- **Mitigation**: 接受现状（滚动条/滚轮为主）并在设计文档注明；或在行上叠 `DragHandler`/透明层承接拖拽；或按平台门控 `selectByMouse`（触摸开、桌面依需求）。

#### [D-QML-6] 附加品质项
- `cmdPreview` 移出滚动区并固定为 Flickable 之下、高度无上限（`ui/ParametersPanel.qml:277-304`，Conf 62/100）：窗口过矮时 ColumnLayout 压缩参数 Flickable（fillHeight），预览溢出裁切、滚动区可缩到近零。Mitigation：预览区设最大高度（elide/自带滚动）。
- `persistentSelection: true` + 前删复用：delegate 复用后选择/光标范围不显式重置，可能有瞬态残留高亮（Conf 60/100）。
- `Text.Wrap` + `elide: ElideMiddle` 组合：换行时省略无效，`elide` 为死代码（Conf 60/100，行为无害）。
- **验证通过项（非问题）**：tab 重排后按钮序（握手包/已跑过/字典/参数/日志）与 StackLayout 子序一致、`currentIndex: leftTabBar.currentIndex` 是唯一耦合（Main.qml:307），无按页号索引的守卫/自动启动逻辑；`WifiPanel.qml:288-289` 导出参数序与 C++ 新签名（filePath, passwordTxtPath=AppConfig.outFile, crackedTxtPath=AppConfig.crackedFile）一致；`.`plainText`/`logTextArea`/`logScroll` 仓库已清（grep 零命中）；LogPanel/ParametersPanel 无 states/transitions 残留。

#### [D-QML-7] delegate 未限定 `model`/`root` 访问 · 无类型契约
- **File**: `ui/LogPanel.qml:96-150`（delegate 范围）
- **Category**: Bindings & Properties | **Confidence**: 64/100
- **Finding**: delegate 内 `model.text/time/level` 与 `root.*`/`logView.*` 全部依赖 id 链 + QQmlDelegateModel 注入解析，文件缺 `pragma ComponentBehavior: Bound`、缺 `required property var model`（及 `property ListView logView`/`property QtObject root` 等显式声明）。当前拼写正确故运行正常，但契约脆弱：任何 role 名拼错（如将来 `model.lebel`）静默变 `undefined` 而非编译/加载期报错，`:112` 空行判定错当普通行、`:141` `levelColor` 回退默认色；qmllint/qmlsc 全盲。ParametersPanel/WifiPanel 同理但为既有模式，本 diff 只对 LogPanel 有效。
- **Trace**: delegate 内 `model.text`（未声明）→ QQmlDelegateModel 隐式注入 → qmllint 无 `required` 声明 → 拼写错误时运行时 undefined。
- **Mitigation**: delegate 顶部加 `required property var model`；`root.*` 访问收敛为显式传入的 `required property ListView logView`（或直接用 id 但保持拼写纪律）；文件顶部加 `pragma ComponentBehavior: Bound` 以便 qmlsc 类型检查。

### 3.3 Investigation targets

#### [I-QML-1] `blankRowHeight` 对主题/字体动态变化不响应
- **File**: `ui/LogPanel.qml:26-35`
- **Confidence**: 60/100（随 D-QML-2 修复一并解决）
- **Finding**: 一次性绑定采样值，运行时改 font/theme 字号后空行高度不跟随。
- **How to verify**: 运行时切换主题字号，观察空行分隔是否错位。

#### [I-QML-2] 逐行包装 TextEdit 在 delegate 复用时的实时换行成本
- **File**: `ui/LogPanel.qml:132-145`
- **Confidence**: 61/100
- **Finding**: 每 delegate 行一个 `Layout.fillWidth` + `Text.Wrap` 的 TextEdit（`logRowText`），滚动前删/复用（见 D-QML-4/D-QML-6）会反复触发逐行文本重排（wrap/measure），日志高频流下 delegate 面动态重排增加 relayout 压力。ListView 滚动非绑定重排，但新行插入 + 前删同时发生时测量成本叠加。
- **Unverified**: 未做 QML 性能 profiling，实际帧耗未知。
- **How to verify**: 大 maxRows + 高速流式日志下 `qmllint`/`qmlprofiler` 测量 delegate 重排占比；若高，可改 `Text.Wrap` → 固定行高裁剪或按需 Loader。

---

### 3.4 QML 汇总表

| Category | Lint* | Deep | Investigate | Total |
|----------|-------|------|-------------|-------|
| Layout & Anchoring | 2 | 2 | 1 | 5 |
| ListView & Delegates | 1(误报) | 2 | 1 | 4 |
| Component/Lifecycle | - | 1 | 0 | 1 |
| Performance/结构 | 8 既有 | 1 | 0 | 9 |
| Bindings | - | 1 | 0 | 1 |
| **Total** | **11** | **7** | **2** | **20** |

*Lint 列仅计差异范围内；余下为既有风格项，未计入。

---

## 4. 优先处理建议（合并两报告）

| 优先级 | 编号 | 问题 | 动作 |
|--------|------|------|------|
| 必改 | D-QML-1 | 滚动条 reparent 进 ColumnLayout 被布局覆盖 | 包回普通 `Item` 包装层（ParametersPanel 同款） |
| 必改 | D-QML-2 | 空行高度 11px/无 padding ≠ 行 12px/pad2 | 采样参数对齐实际行；跑 QML 测试验证断言 |
| 必改 | D-CPP-1 | `copyAll()` 空剪贴板崩溃 | 判空 |
| 强烈 | D-CPP-2 | `autoExportCracked=false` 新破解不变绿 | 确认/兜底并入 password.txt + toggle-off 测试 |
| 强烈 | D-CPP-7 | LogListModel 满额逐行 O(N) 前移 + 双通知 | 迟滞批量修剪 |
| 建议 | D-CPP-5/4/10, I-CPP-5 | 密码首胜遮蔽 / 跨线程去重盲视 / 两文件打开失败静默（含 password.txt 读尾） | 数据完整性四件套：统一错误日志 + 回滚 |
| 建议 | D-QML-4 | 前删路径 atYEnd 竞序锁死跟随 | 改 `atYEndChanged` 驱动 + 补前删回归测试 |
| 建议 | D-CPP-8/9 | `mac` 死字段 / sync 清密码不回填 | 消费或删字段；sync 带密码 map |
| 低 | D-QML-7 | delegate 未限定访问无类型契约/- Bound pragma | 加 `required property var model` + `pragma ComponentBehavior: Bound` |
| 低 | L-CPP-1/2 | trimFromFront 防御 + std::max | 顺手 |

**测试覆盖率缺口（本次审查发现）**：
- LogPanel QML 测试未覆盖前删（>maxRows）路径。
- `autoExportCracked=false` 路径无测试。
- `test_blankLineRendersAsGap` 的 `d1.height === d0.height` 断言为偶然性断言（受字体度量影响）。

---

## 5. 审查方法附录

1. **Phase 1 确定性 lint**：
   - C++：`qt-cpp-review` 的 `qt_review_lint.py`（60+ 规则）于 8 个 C++ 文件。
   - QML：`qt-qml-review` 的 `qt_qml_lint.py`（47+ 规则）于 5 个 QML 文件 + `qmllint 6.11.2`。
2. **Phase 1b**：系统 qmllint（类型级，`-I` 指向 Qt 6.11.2 qml 目录与 ui/）。
3. **Phase 2 深析**：每语言 6 个并行子子代理，相互不重复（lint 输出作为上下文输入）；置信度门槛 `>80` 确认、`60-79` investigate、`<60` 抑制。
4. **Phase 3 汇总**：跨代理去重（同文件+行+issue 合并）、按上述格式输出。