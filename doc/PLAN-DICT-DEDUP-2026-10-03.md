# 字典去重工具（Dictionary Dedup）实现计划

> 状态：已批准，2026-10-03 起实施（本阶段已实施完毕，快照保留不改）
> 范围：本次只做**字典去重**（多文件自动去重 / 参考去重 / 合并去重）。字典过滤、字典合并、
> 字典拆分在下一阶段实现，底层 IO / 排序模块按可复用设计，届时不加新机器。
> **第二阶段计划见 [PLAN-DICT-TOOLS-PHASE2-2026-10-05.md](PLAN-DICT-TOOLS-PHASE2-2026-10-05.md)。**

**与跑包功能完全解耦**：不碰 PipelineRunner / HashcatRunner、不复用跑包页的
`DictionaryListModel` 实例、不共享任何配置项。仅复用通用底座（PathUtils、
`DictionaryListModel` 这个类、`LogListModel`）。

---

## 一、目标与验收标准

在「工具 → 字典工具」版块新增可用的**字典去重**页，顶部模式切换，两种工作流：

| 模式 | 输入 | 语义 |
|---|---|---|
| 多文件去重 | N 个字典文件/目录（勾选参与） | 同一密码在整个集合里**只保留一次**，归属给优先级最高的文件，其余文件里剔除 |
| 参考去重 | 参考来源（文件/目录）+ 目标字典（文件/目录） | 目标中命中参考集合的行被剔除 |

两种模式都带 `合并输出为单个文件` 勾选项（勾上就只产出一个固定名文件 = 需求里的「合并去重」）。

**成功标准**

1. **行顺序不变**：任一结果文件的内容是其源文件的**子序列**（保序剔除，绝不重排）；外排路径与
   内存路径产出逐字节一致。合并文件 = 各结果文件按「处理顺序」的顺序拼接。
2. **原文件默认不动**：默认写到输出目录；只有用户显式勾选「覆盖原文件」才原地替换，且原地
   替换走 `.part` + 原子重命名，取消/失败绝不留下半截源文件。
3. 未合并时结果**保留与源相同的结构与名字**（目录展开保留子目录层级）。
4. 大字典（≥ 10 GB / 数亿行）在小内存机器上不 OOM：按系统物理内存自动选内存去重或磁盘排序去重。
5. 每个选项都有鼠标悬停说明；页面底部有整功能特色说明。
6. **每个功能点都有测试用例**（§九给出功能→用例的覆盖矩阵）。
7. `ctest` 全绿（含新增 C++ 与 QML 用例）。

---

## 二、关键决策

| 决策点 | 取值 |
|---|---|
| **行顺序** | **绝不修改**。结果文件行序 = 源文件行序；目录展开只影响「文件之间的处理顺序」，不影响任何文件内部 |
| **写入位置** | 页面底部一个二选一分段控件：`输出目录`（默认）/ `覆盖原文件` |
| 覆盖原文件时 | 输出目录输入框置灰；「合并输出为单个文件」置灰并自动取消（没有地方放合并文件）；每个结果用 `源同目录/名.part` 写完后 `MoveFileExW(MOVEFILE_REPLACE_EXISTING)` 原子替换 |
| 覆盖模式下的参考去重 | 参考集合只读，目标原地替换；建索引/排序阶段全部先完成并关闭句柄后才进入写出阶段，天然安全 |
| 未合并的命名 | 保留与源相同的结构与名字；两个源产生同名相对路径时后者加 ` (2)` 前缀并记警告 |
| 合并输出 | 固定文件名，文本框可改，默认 `合并去重.txt`；内容 = 各结果文件按处理顺序拼接 |
| 结果文件已存在 | 直接覆盖；覆盖模式下若目标就是源文件，日志明示「已覆盖原文件」 |
| 大字典策略 | `自动`（默认）/ `内存去重` / `磁盘排序去重` |
| 优先保留 | `优先保留大文件` / `优先保留小文件`；大小相同按列表勾选顺序（`std::stable_sort`） |
| UI 形态 | 同一个「字典去重」页，顶部模式切换 |
| 悬停说明 | 每个选项（复选/单选/下拉/输入/按钮/分段控件）都有 Tooltip |
| 换行符 | 输入 `\r\n` / `\r` / `\n` 统一识别，**输出统一 `\n`**，末尾补换行 |
| 编码 | 全程按原始字节，不做编解码；重复判定是字节级精确相等 |
| 重复语义 | 一个密码在任务集合里最多出现一次，**文件内部的重复行也会被剔除** |
| 工具状态持久化 | 不做（输出目录每次由 `AppConfig.workDir` 派生，不改配置 schema）；对话框上次目录复用现有 `AppConfig.lastDialogDir/setLastDialogDir` |

---

## 三、C++ 底层：新增 `src/dict/`

### 3.1 `DictLineReader.h/.cpp` — 流式二进制行读取器（后续过滤/合并/拆分全部复用）

```cpp
class DictLineReader {
public:
    explicit DictLineReader(const std::filesystem::path& p);
    std::optional<std::string_view> next();   // 去掉行尾 \r，view 指向内部缓冲
    bool isOpen() const;  const std::string& error() const;
};
```

`std::ifstream` 二进制 + 1 MiB 缓冲；`std::streamoff` 64 位偏移支持 > 4 GiB；末行无换行也照常产出；
空行产出空 view（上层按选项决定丢弃）；行内容可含 `\0`。

### 3.2 `LineHasher.h`

`struct Fingerprint { std::uint64_t hi, lo; };` + `Fingerprint hashLine(std::string_view)`。
128 位 = 两个独立种子的 64 位哈希（仓内自研 xxHash64 变体，不引外部依赖）。
1e8 行规模碰撞概率 ~1e-21（64 位则 ~2.7e-4，差 17 个数量级）。

**哈希键 = 规范化后的行字节**：去 `\r` →（可选）去首尾空白 →（可选）ASCII 转小写。

### 3.3 `FingerprintSet.h` — 开放寻址集合

槽位 16 B，负载因子上限 0.75；`insert()` 返回 true=新增（应保留）、`contains()`、`reserve()`、
`bytesUsed()`；超过 `hardCapBytes` 时 `insert` 返回失败（见 §六.11）。

### 3.4 `ExternalSorter.h` — 模板：定长记录「内存分块排序 + 溢写 + K 路归并」

```cpp
template <class Rec, class Less> class ExternalSorter {
public:
    ExternalSorter(std::filesystem::path tempDir, std::size_t memoryBudgetBytes,
                   const std::atomic_bool* cancel);
    void push(const Rec&);
    void finish();
    template <class F> void merge(F&& emit);   // 逐条回调
    void cleanup();                            // 删 run 文件（析构也调）
};
```

记录按字段顺序 `memcpy` 进字节缓冲（规避结构体填充差异）；每路 run 1 MiB 读缓冲；
`priority_queue` K 路归并；run 数 > 32 时做多趟归并（每趟 32→1），保证句柄数有界；
**零溢写快速路径**（全部装得下则不产生任何临时文件）；每 N 条查一次取消标志。

### 3.5 `DedupEngine.h/.cpp` — 核心业务（纯 C++，无事件循环依赖）

```cpp
enum class DedupMode  { MultiFile, Reference };
enum class KeepPolicy { PreferLarger, PreferSmaller };
enum class Strategy   { Auto, Memory, External };
enum class WriteTarget{ OutputDir, InPlace };
enum class Normalize  : unsigned { StripCR=1, TrimBlank=2, LowerCase=4 };

struct DedupOptions {
    DedupMode  mode = DedupMode::MultiFile;
    KeepPolicy policy = KeepPolicy::PreferLarger;
    Strategy   strategy = Strategy::Auto;
    WriteTarget writeTarget = WriteTarget::OutputDir;
    bool recursive = true, extensionFilter = true, skipEmptyLines = true;
    Normalize  normalize = Normalize::StripCR;
    bool mergeToSingle = false;
    std::filesystem::path mergedFileName = "合并去重.txt";
    std::filesystem::path outputDir;
    std::size_t memoryBudgetBytes = 0;   // 0 = 自动探测
};

struct SourceFile { std::filesystem::path src, rel; std::uint64_t size = 0; };

struct FileResult { QString sourcePath, outputPath, status;
                    std::uint64_t total=0, kept=0, removed=0, inBytes=0, outBytes=0; };

class DedupEngine {
public:
    static std::vector<SourceFile> expand(std::span<const std::string> inputs,
                                          bool recursive, bool extensionFilter);
    static std::filesystem::path outputPathFor(const SourceFile&, const DedupOptions&);
    static Estimate estimate(const std::vector<SourceFile>& files, const DedupOptions&,
                             std::size_t budgetBytes,
                             std::size_t sampleBytesPerFile = 1u<<20,
                             std::size_t maxSampledFiles = 20);
    static DedupReport run(const std::vector<SourceFile>& files,
                           const std::vector<SourceFile>& referenceFiles,
                           const DedupOptions&,
                           const std::function<void(int, std::uint64_t, std::uint64_t)>& progress,
                           const std::function<bool()>& isCancelled);
};
```

**算法 A：多文件去重**

1. 按 `policy` 对 `files` 做 `std::stable_sort`（键=文件大小）→ **处理顺序**；`fileIdx` = 处理顺序下标。
2. 内存路径：全局 `FingerprintSet seen`，按处理顺序流式扫，命中即丢（**保持该文件的原始行序**）。
3. 磁盘路径：
   - 记录 `RecKey{ fp(16B), roleRank(1B: 参考=0/目标=1), pad(1B), fileIdx(4B), lineSeq(8B) }` = 32 B 定长；
   - 比较器 `(hi, lo, roleRank, fileIdx, lineSeq)`；本模式 roleRank 恒为 1，故每组首元素 =
     `(最小 fileIdx, 最小 lineSeq)` = **归属行**；
   - 组内其余记录产出 `RecDel{ fileIdx(4B), lineSeq(8B) }` = 12 B；
   - `RecDel` 再走一遍 `ExternalSorter` 按 `(fileIdx, lineSeq)` 全局有序输出。
4. 写出：按处理顺序逐文件流式读源，用「本文件删除序列游标」判定保留/剔除 → 写出。
   **行序天然等于源文件行序**（只做删除、不重排），无论内存还是磁盘路径。

**算法 B：参考去重**

参考文件记 `roleRank=0`，目标记 1，其余同 A。归并时每 fp 组：首元素 role==0 ⇒ 组内**全部目标
记录**都是删除项；否则整组保留。写出阶段与 A 相同。

两条算法共用同一套记录布局与同一段归并/写出代码，只差 `roleRank` 赋值与删除项判定。

**写出规范**

- 统一写 `<目标>.part` → `MoveFileExW(..., MOVEFILE_REPLACE_EXISTING)` 原子替换；失败删 `.part`。
  `InPlace` 时 `.part` 建在**源同目录**（保证同卷原子替换）。
- 输出 `\n`，末尾补换行；0 行结果也照常生成 0 字节文件。
- `mergeToSingle` 时每保留一行同时追加进合并文件 → 合并文件顺序 = 处理顺序拼接。

### 3.6 `DictToolRunner.h/.cpp` — QML 门面（`QML_ELEMENT`，与 `PipelineRunner` 同构）

```cpp
class DictToolRunner : public QObject {
    Q_OBJECT QML_ELEMENT
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
public:
    Q_INVOKABLE void setConfigMap(const QVariantMap& map);
    Q_INVOKABLE void startDedup();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void requestEstimate(const QVariantMap& options);   // 异步
signals:
    void logMessage(const QString& line);
    void progressChanged(int percent, const QString& msg);
    void resultReady(const QVariantList& rows);
    void estimateReady(const QVariantMap& info);
    void finished(bool ok, const QString& summary);
    void runningChanged();
    void errorOccurred(const QString& message);
};
```

`std::thread` 后台执行 + `std::atomic_bool` 取消标志，析构 join。
配置键：`mode`(0/1)、`policy`(0/1)、`strategy`(0/1/2)、`writeTarget`(0/1)、`sources`、
`references`、`recursive`、`extensionFilter`、`skipEmptyLines`、`trimBlank`、`lowerCase`、
`mergeToSingle`、`mergedFileName`、`outputDir`。

---

## 四、内存自适应（自动档判定）

1. **预算** `budget = clamp(QSysInfo::totalPhysicalMemory() / 4, 256 MiB, 8 GiB)`
   （8 GB 机 → 2 GB 预算；16 GB → 4 GB；上限 8 GiB 防止大机器无节制吃内存）。
2. **估算行数**：每个源读头部最多 1 MiB（最多 20 个文件）统计换行得平均行长（无换行按 12 B），
   `estimatedLines = 总字节 / 平均行长`。
3. **估算内存**：内存路径 ≈ `lines × 24 B`；磁盘路径 ≈ `min(budget, lines × 32 B)` + 读缓冲 ≈ 64 MiB。
4. **选型**：`估算内存 × 1.5 ≤ budget` → 内存路径，否则磁盘路径。
5. **UI 展示**：列表/选项一变即 `requestEstimate()`，一行灰字显示
   `预计 1.2 亿行 · 内存去重约 2.9 GB · 自动选择：磁盘排序去重`。
6. **手动覆盖**：下拉可强制内存/磁盘。强制内存路径运行中超硬上限 → 中止并提示改用磁盘排序
   （不做运行期迁移）。

---

## 五、QML UI（四个新文件 + 一处接线）

### 5.1 `ui/DictFileList.qml`（可复用列表卡）

属性：`themeManager`、`model`(DictionaryListModel)、`namePrefix`、`showCheck`、`showSize`、
`emptyHint`、`running`。
组成：26px 工具条（`[+ 文件] [+ 目录] [清空]`）+ 表头 + `ListView`（行高 28，`+ DropArea`）。
行：`ModernCheck` + 文件名（`ElideMiddle`）+ 完整路径 + 大小 + 行内 `✕`；目录条目用模型新增的
`isDir` 角色渲染 `📁 文件夹` 标记。语义色沿用 `DictionaryPanel`（`unreadable`→warning，
其余异常→error）与 Tooltip 原因文案。可见性变化时 `refreshExists()`；`running` 时禁用全部交互。
所有可交互元素带 `objectName`（`namePrefix + "AddFileButton"` 等）供测试定位。

### 5.2 `ui/OptionRow.qml`（**悬停说明的载体**，全部选项统一走它）

```qml
Item {
    property string help: ""     // 悬停说明文案
    property string label: ""
    default property alias content: holder.data
    // 内部把 ToolTip.text: help + ToolTip.visible: hovered + ToolTip.delay: 600
    // 鼠标进入行内任一子项都触发（HoverHandler 铺满整行）
}
```

**每个选项行都用它包一层**，保证「每个选项鼠标放上去都有说明」是结构性保证而不是逐处自觉。

### 5.3 `ui/DictionaryToolPage.qml`（页面壳，替换 `dictToolPage` 占位页）

`objectName: "dictToolPage"` **保持不变**（`tst_MainSmoke.qml` 依赖）。壳内放标题行 + `DedupPanel`；
将来加入过滤/合并/拆分时在此壳内插入子 `TabBar`，本页结构不变。

### 5.4 `ui/DedupPanel.qml`（去重表单本体）

```
┌ 模式  ( ●多文件去重  ○参考去重 )        处理策略 [自动 ▾]  ┐
│ ┌ 左列（填充剩余宽度）────────────┐ ┌ 右列（固定 330）─────┐ │
│ │ 模式A：字典列表                 │ │ 写入位置              │ │
│ │  [+文件][+目录][清空]           │ │ (●输出目录 ○覆盖原文件)│ │
│ │  ☑ 1 a.txt   12 MB  J:\dict\a  │ │  重复项归属(●大)(○小)  │ │
│ │  ☑ 2 b/  📁 文件夹              │ │  ☐合并输出为单个文件   │ │
│ │ 模式B（仅参考模式显示）：         │ │    文件名[合并去重.txt]│ │
│ │  参考来源 [+文件][+目录]         │ │  ── 处理选项 ──       │ │
│ │  目标字典 [+文件][+目录]         │ │  ☑跳过空行            │ │
│ │ （各自一张 DictFileList）        │ │  ☐忽略大小写          │ │
│ │                                │ │  ☐去首尾空白          │ │
│ │                                │ │  ☑目录仅常见字典扩展名 │ │
│ │                                │ │ ┌结果摘要（表）──────┐ │ │
│ │                                │ │ └────────────────────┘ │ │
│ │                                │ │ ┌日志 LogListModel────┐ │ │
│ └────────────────────────────────┘ └────────────────────────┘ │
├─────────────────────────────────────────────────────────────┤
│ ▸ 功能说明（灰字，2–3 行 wrapMode）                             │
│   「多文件去重 / 参考去重…」+「行顺序与原文件一致」+「默认不改动原文件」│
├─────────────────────────────────────────────────────────────┤
│ 输出目录 [_______________][浏览][打开]  [开始去重][停止]  ▓▓░ 65% │
│ 预计 1.2 亿行 · 磁盘排序去重 · 正在读取 b.txt…                     │
└─────────────────────────────────────────────────────────────┘
```

- 输出目录字段**置底**（覆盖原文件时置灰并给 Tooltip 说明）。
- 模式相关控件的 `visible`/`enabled` 由 `mode` 驱动：模式 A 显示「字典列表」，模式 B 显示
  「参考来源 + 目标」两张列表。
- 控件全部复用 `ModernCheck` / `ModernCombo` / `ModernSpinBox` / `ModernField` /
  `ModernProgress`，色板取 `themeManager`。
- 结果表用 `ListView` + `QVariantList` 数组（`resultReady` 填充），列：源 → 输出、
  总行/保留/剔除/状态；状态色 完成=success，出错=error，已取消=warning，已覆盖原文件=info。
- 底部「功能说明」块为 `Label` + `wrapMode: Text.WordWrap`，文案随 `mode` 与 `writeTarget` 微调。
- 参数校验（仿 `Main.qml::startCrack` 的 `errorDialog` 模式）：模式A 至少 1 个勾选且可用条目；
  模式B 参考与目标各至少 1 个；输出目录为空/不可创建；合并文件名空。
- `FileDialog` / `FolderDialog` 声明在本文件内，目录记忆复用 `AppConfig.lastDialogDir("dicttool")`。

### 5.5 接线与模型小改

- `ui/ToolWorkspace.qml`：把 `dictToolPage` 的占位页换成 `DictionaryToolPage`（`packetToolPage` 保留）。
- `DictionaryToolPage.qml` 内部**自建** `DictionaryListModel`（来源/目标/参考各一）与 `LogListModel`，
  **不使用** `Main.qml` 的 `dictionaryModel` ⇒ 与跑包页零耦合、勾选互不干扰、也不会被
  `Main.qml::saveDictList()` 回写进配置。
- `src/ui/DictionaryListModel.h/.cpp`：**仅追加**角色 `IsDirRole`（roleName `"isDir"`）。

---

## 六、边界与失败模式

1. **覆盖原文件是显式选项**：默认 `WriteTarget::OutputDir`，原文件一个字节都不动。
2. **覆盖模式原子性**：`.part` 建在源同目录 → `MoveFileExW(MOVEFILE_REPLACE_EXISTING)`。
   取消/异常/磁盘满都只删 `.part`，**源文件绝不会被写成半截**。
3. **合并 × 覆盖 互斥**：选中「覆盖原文件」时，「合并输出为单个文件」置灰并自动取消勾选。
4. **重复源去重**：`expand()` 按绝对路径去重，同一文件被直接添加又落在某目录下时只处理一次。
5. **同名相对路径冲突**：输出目录下自动加 ` (2)` 前缀并记警告；覆盖模式下不会发生。
6. **行序**：任何路径下结果都是源的子序列；有专门测试逐行断言。
7. **路径过长**：复用 `DictionaryListModel::probePath` 的 `kMaxLegacyPathChars`（>259 判 `pathError`）。
8. **磁盘满 / 写失败**：删 `.part`，已完成结果保留，错误含目标路径与系统错误码。
9. **取消**：写出与排序循环都查标志；已完成结果保留（状态「已取消」），在写的 `.part` 删除，
   临时目录清空。
10. **临时文件**：`<输出目录>/.dicttool_tmp/`（同卷、免系统 Temp —— 已知 X 盘写系统 Temp 会被
    OS 拒绝）；成功/失败/取消都在 `cleanup()` 删除。
11. **强制内存路径超限**：达 `budget × 1.5` 时中止，提示改用「磁盘排序去重」。
12. **空文件 / 空目录**：照常生成 0 字节结果；空目录展开出 0 个文件记一条警告。
13. **超长单行 / 含 `\0`**：不截断，按字节处理。
14. **确定性**：目录展开按 path 字典序；同样输入永远同样输出（含字节级）。
15. **并发**：页面 `running` 时禁用全部输入控件；引擎无共享静态状态，可多实例并存。

---

## 七、构建接线

`CMakeLists.txt`

- `WIFITOOLS_LIB_SOURCES` += `src/dict/DictLineReader.cpp`、`src/dict/DedupEngine.cpp`、
  `src/dict/DictToolRunner.cpp`
- `qt_add_qml_module` `QML_FILES` += `ui/OptionRow.qml`、`ui/DictFileList.qml`、
  `ui/DictionaryToolPage.qml`、`ui/DedupPanel.qml`
- `SOURCES` += `src/dict/{DictLineReader,LineHasher,FingerprintSet,ExternalSorter,DedupEngine,DictToolRunner}.h`
- `target_include_directories` += `${CMAKE_CURRENT_SOURCE_DIR}/src/dict`

`tests/CMakeLists.txt`

- `wifitools_add_test(test_dict_line_io test_dict_line_io.cpp)`
- `wifitools_add_test(test_dict_dedup   test_dict_dedup.cpp)`
- `wifitools_add_test(test_dict_runner  test_dict_runner.cpp)`

---

## 八、文件清单

**新增**：`src/dict/{DictLineReader,LineHasher,FingerprintSet,ExternalSorter,DedupEngine,DictToolRunner}`
（`.h` + `.cpp`，其中 LineHasher / FingerprintSet / ExternalSorter 为 header-only）

**新增 QML**：`ui/{OptionRow,DictFileList,DictionaryToolPage,DedupPanel}.qml`

**修改**：`ui/ToolWorkspace.qml`、`src/ui/DictionaryListModel.{h,cpp}`、`CMakeLists.txt`、
`tests/CMakeLists.txt`、`tests/tst_QmlComponents.qml`、`tests/tst_MainSmoke.qml`

**文档**：`doc/DESIGN.md`、`doc/UI-DESIGN.md`、`doc/CHANGELOG.md`、`AGENTS.md`

---

## 九、测试（功能 → 用例覆盖矩阵）

### 9.1 C++ — `tests/test_dict_line_io.cpp`

| # | 用例 |
|---|---|
| 1 | CRLF / 裸 CR / 无末尾换行 / 空行 / 空文件 |
| 2 | 含 `\0` 与多字节 UTF-8 的二进制行原样读出 |
| 3 | 跨 1 MiB 缓冲边界的超长行 |
| 4 | 文件不存在 / 是目录 → `isOpen()==false` 且 `error()` 非空 |

### 9.2 C++ — `tests/test_dict_dedup.cpp`（核心）

| # | 功能点 | 用例 |
|---|---|---|
| 1 | **两策略等价** | 同一批数据分别 `Memory` 与 `External`（budget 压到极小强制溢写），结果**逐字节相同** |
| 2 | **行序不变** | 每个结果文件是源的子序列（逐行断言）；合并文件 == 各结果按处理顺序拼接 |
| 3 | 优先保留大文件 | 归属落在最大文件，同密码在其余文件中被剔除 |
| 4 | 优先保留小文件 | 归属落在最小文件 |
| 5 | 大小相同 | 按勾选顺序归属（stable_sort） |
| 6 | 文件内重复 | 单文件内重复行只留一条 |
| 7 | 参考去重 | 只剔除命中参考的行；参考集内部重复不影响结果；参考目录递归 |
| 8 | 写入位置=输出目录 | 源文件字节级不变；结果落在 `outputDir/rel`，结构与名字一致 |
| 9 | **写入位置=覆盖原文件** | 源被新内容替换；`.part` 已删除；输出目录字段被忽略 |
| 10 | 覆盖模式中途失败/取消 | 源文件仍是完整旧内容（无半截），无 `.part` 残留 |
| 11 | 合并输出 | 只产出一个固定名文件；内容 == 各结果拼接；名字可改 |
| 12 | 覆盖 × 合并互斥 | 引擎收到该组合时合并字段强制 false，并有断言 |
| 13 | 跳过空行 开/关 | 空行去留 |
| 14 | 忽略大小写 开/关 | `Abc` 与 `abc` 在开时互相剔除、关时各自保留 |
| 15 | 去首尾空白 开/关 | `" x "` 与 `"x"` 在开时互相剔除 |
| 16 | 目录递归 开/关 | 子目录文件只在开时进入；`rel` 保留子目录层级 |
| 17 | 目录扩展名过滤 开/关 | `.txt/.dic/.lst/.list` 与其他文件的取舍 |
| 18 | 重复源去重 | 同一文件既被直接添加又落在目录下 → 只处理一次 |
| 19 | 同名相对路径冲突 | 加 ` (2)` 前缀，报告里可见 |
| 20 | 空文件 / 空目录 | 生成 0 字节结果；空目录记警告 |
| 21 | 取消 | `isCancelled` 中途返回 true → 正常返回、临时目录清空、无 `.part`、不抛异常 |
| 22 | `expand()` 确定性 | 同样输入两次 expand 结果完全一致 |
| 23 | `estimate()` | 行数估算误差 < 5%；给定 budget 下策略分界正确（自动档） |
| 24 | 超大行 / 含 `\0` 行 | 保序剔除正确 |

### 9.3 C++ — `tests/test_dict_runner.cpp`

| # | 用例 |
|---|---|
| 1 | `setConfigMap` 键解析（含 `writeTarget`、`strategy`、三态开关） |
| 2 | `startDedup` → `finished(true)` 且 `resultReady` 统计（total/kept/removed）正确 |
| 3 | 运行中 `cancel()` → `finished(false, "已取消")` |
| 4 | 参数非法（无输入）→ `errorOccurred`，不发 `finished(true)` |
| 5 | `requestEstimate` 异步回 `estimateReady`，`strategyText` 非空 |

### 9.4 QML — `tests/tst_QmlComponents.qml` 新增 `DedupPanelTests`

| # | 用例 |
|---|---|
| 1 | `DedupPanel` / `DictionaryToolPage` / `DictFileList` / `OptionRow` 均可实例化 |
| 2 | **每个选项都有悬停说明**：遍历全部选项行，`OptionRow.help` 非空（防止漏写） |
| 3 | 模式切换：模式A 显示「字典列表」、隐藏「参考来源/目标」；模式B 反之 |
| 4 | 写入位置=覆盖原文件 → 输出目录输入框 `enabled==false`、「合并输出」`enabled==false` 且 `checked==false` |
| 5 | 勾选「合并输出」→ 合并文件名输入框可见；取消 → 隐藏 |
| 6 | 优先保留两个单选互斥 |
| 7 | 「+ 文件」「+ 目录」分别打开对应 `FileDialog` / `FolderDialog` |
| 8 | `running=true` 时「开始」禁用、「停止」可用、全部输入控件禁用 |
| 9 | 无输入点「开始」→ 弹错误框且不触发 runner |
| 10 | 注入 `resultReady` 后结果表行数与内容正确 |
| 11 | `estimateReady` 注入后底部估算行文本更新 |
| 12 | 页面底部存在「功能说明」块且 `wrapMode` 为 `WordWrap`、文本非空 |

### 9.5 回归

- `tst_MainSmoke.qml`：`dictToolPage` 断言不变；新增「占位页已被真实页替换」断言。
- 手工验收：构造 2 GB 样本，确认自动选型文案正确、外排路径实际速度可接受。

---

## 十、文档更新

- `doc/DESIGN.md`：新增「字典工具层（src/dict）」——模块职责、两种模式算法、记录布局、
  内存自适应选型、去重与保序语义定义、写入位置语义。
- `doc/UI-DESIGN.md`：新增「工具版块 → 字典工具 → 字典去重」页布局（含底部输出栏与功能说明块）。
- `doc/CHANGELOG.md`：追加用户可见条目（不写 `ExternalSorter`/指纹这类内部实现名）。
- `AGENTS.md`：模块一览补 3 行，并写明「字典工具与跑包完全解耦」「行顺序绝不修改」两条约定。

---

## 十一、明确不做（下一阶段）

> 前三项已由 [PLAN-DICT-TOOLS-PHASE2-2026-10-05.md](PLAN-DICT-TOOLS-PHASE2-2026-10-05.md)
> 接手（字典过滤 / 字典合并 / 字典拆分），本文档保持「仅去重」阶段的原始快照。

- 字典过滤（汉字 / 位数区间，不去重、保序）—— 同样带「覆盖原文件」选项与保序保证
  → 已由 [PLAN-DICT-TOOLS-PHASE2-2026-10-05.md](PLAN-DICT-TOOLS-PHASE2-2026-10-05.md) 接手并实施完毕。
- 字典合并（合并不去重、单独页面）
  → 已由 [PLAN-DICT-TOOLS-PHASE2-2026-10-05.md](PLAN-DICT-TOOLS-PHASE2-2026-10-05.md) 接手并实施完毕。
- 字典拆分（按份数 / 每份大小）
  → 已由 [PLAN-DICT-TOOLS-PHASE2-2026-10-05.md](PLAN-DICT-TOOLS-PHASE2-2026-10-05.md) 接手并实施完毕。
- 工具页文件列表与设置跨会话持久化
- 结果压缩包输出（`.gz`）、哈希白/黑名单

---

## 十二、实施顺序

1. `src/dict/` 底层五件（LineHasher → FingerprintSet → DictLineReader → ExternalSorter → DedupEngine）
2. `tests/test_dict_line_io.cpp` + `tests/test_dict_dedup.cpp`
3. `src/dict/DictToolRunner` + `tests/test_dict_runner.cpp`
4. `DictionaryListModel` 追加 `isDir` 角色
5. CMake 接线 → 编译 → `ctest` 全绿
6. QML：`OptionRow` → `DictFileList` → `DedupPanel` → `DictionaryToolPage` → `ToolWorkspace` 接线
7. `tests/tst_QmlComponents.qml` 新增 `DedupPanelTests`，QML 测试全绿
8. 文档四份更新；手工跑 2 GB 样本验证自动选型与外排路径实际表现