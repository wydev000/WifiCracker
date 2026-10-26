# 字典工具第二阶段（字典过滤 / 字典合并 / 字典拆分）实现计划

> 状态：待批准
> 前置：[PLAN-DICT-DEDUP-2026-10-03.md](PLAN-DICT-DEDUP-2026-10-03.md) 已实施完毕（多文件去重 / 参考去重 /
> 合并去重，见 `src/dict/DedupEngine.*`、`ui/DedupPanel.qml`）
> 承接：旧计划 §十一「明确不做（下一阶段）」的前三项
>
> **为什么单独开一份文档**：旧计划是「已实施」的原始快照，追加第二阶段会让同一文件里
> 「已完成」与「待实施」混杂，执行者必须逐段判断哪些是历史、哪些要动手。新文档自包含、
> 状态单一，旧文档 §十一已加一行指向本文档。
>
> **与跑包功能完全解耦**（延续第一阶段的约定）：不碰 `PipelineRunner` / `HashcatRunner`、
> 不复用跑包页的 `DictionaryListModel` 实例、不共享任何配置项。仅复用 `PathUtils`、
> `DictionaryListModel`（类）、`LogListModel`、`DictLineReader`、去重页已建的
> `DictFileList.qml` / `OptionRow.qml` / 右列卡片样式。

---

## 一、目标与验收标准

在「工具 → 字典工具」页顶部加一个功能页签，把三种新能力并进去（**每种一个独立面板，不做成
「去重页的一个选项」**——用户明确要求合并有独立 UI）：

| 面板 | 输入 | 语义 | 输出 |
|---|---|---|---|
| **字典过滤** | N 个字典文件/目录 | 按**长度区间 / 汉字 / 包含文本 / 排除文本**筛选行；**不去重**、行序不变 | 每源一份结果（保留相对目录结构）；可选「覆盖原文件」 |
| **字典合并** | N 个字典文件/目录 | 按处理顺序**原样拼接**成 1 个文件；**不去重、不重排** | 1 个固定名文件（默认「合并字典.txt」，可改名） |
| **字典拆分** | N 个字典文件/目录 | 每个文件按**份数**或**每份大小**切成多片；行内不切断 | 每源 N 份 `xxx_partNNN.txt` |

**成功标准**

1. **行顺序绝不修改**：过滤与合并的结果文件，其行序列都是源文件的**子序列**（只做删除/拼接，
   不重排）。拆分同样保持原有顺序（按源顺序切段）。
2. **原文件默认不动**：默认写到输出目录；过滤页额外提供「覆盖原文件」选项（走去重页已验证的
   `.part` + 原子重命名，取消/失败绝不留半截文件）。**合并 / 拆分永远只写输出目录**，不提供覆盖
   （合并必然写到别的文件；拆分的源文件与产物同名同目录会互相打架）。
3. 过滤语义对**字节与字符混排**同样正确：长度按 **UTF-8 字符数**计，汉字判定覆盖 CJK 统一表意文字
   与扩展 A/B/兼容表意文字，中文**标点不算汉字**。
4. 三个功能**均为单遍或两遍流式**，内存 O(1)（拆分按份数时第一遍只统计行数，不建任何索引）。
   **不引入** `LineHasher` / `FingerprintSet` / `ExternalSorter`——这三个功能没有去重，没有排序需求。
5. 大文件不退化：≥10 GB 字典下内存占用不超过 64 MiB（+ IO 缓冲），进度条按**字节**口径平滑推进。
6. 每个选项都有鼠标悬停说明（全部选项行走 `OptionRow.qml`，`help` 为空则不渲染 ToolTip，
   是结构性保证而非逐处自觉）；左栏列表标题下方有该功能的整块说明文字（位置与去重页一致）。
7. **每个功能点都有测试用例**（§九给出功能→用例覆盖矩阵），`ctest` 全绿（含新增 C++ 与 QML 用例）。
8. 原有去重页**行为零变化**：现有 3 个字典测试与 QML 用例不因本次改动而修改。

---

## 二、关键决策

| 决策点 | 取值 | 理由 |
|---|---|---|
| **文档落点** | 新增本文档；旧计划 §十一加交叉引用 | 旧文档是已实施快照，追加会混淆状态（见文首） |
| **UI 落点** | `DictionaryToolPage.qml` 顶部加 `TabBar`：去重 / 过滤 / 合并 / 拆分；下面 `StackLayout` | 旧计划 §5.3 已预留此插入口；`objectName: "dictToolPage"` 与去重面板的 `dedupPanel` 均不变，回归零成本 |
| **一行一个功能页** | 4 个独立 `*Panel.qml`，共用 `DictFileList` / `OptionRow` / 新增 `DictResultPane` | 用户要求合并是独立功能；也避免在 1182 行的 `DedupPanel.qml` 上继续叠加条件分支 |
| **合并是否提供「跳过空行」** | **不提供**。原样拼接（含空行） | 合并的语义就是「原样拼接」；要丢空行请用去重页的「跳过空行」或过滤页。少一个选项少一处口径分歧 |
| **合并是否保留目录结构** | 不保留（本来就只产出 1 个文件）；源之间的**顺序** = 列表勾选顺序，目录内按相对路径字典序 | 与 `DedupEngine::expand` 的既有顺序一致，去重页的「合并去重」也是这个顺序 |
| **过滤长度定义** | **UTF-8 字符数**；非法字节序列按「1 字节 = 1 字符」计（不报错、不丢行） | 用户按「几位密码」思考；非法字节兜底保证任何输入都能跑完 |
| **过滤汉字判定** | U+4E00–9FFF、U+3400–4DBF（扩展 A）、U+F900–FAFF（兼容）、U+20000–2A6DF（扩展 B 片段）；**中文标点/全角符号不算汉字** | 「只保留含汉字的密码」是真实诉求（中文弱密码字典）；标点归入汉字会误伤 |
| **过滤写入位置** | 提供「输出目录（默认，不改原文件）」/「覆盖原文件」二选一 | 旧计划 §445 就写了「同样带覆盖原文件选项」；默认行为仍满足用户「不修改原文件」的要求 |
| **合并 / 拆分写入位置** | 只写输出目录，无覆盖选项 | 见成功标准 2 |
| **拆分命名** | `<源 stem>_partNNN<源 ext>`，NNN 默认 3 位（`a_part001.txt`）；超过 999 片自动加宽为 4 位 | 与去重页「保留源名字」风格一致；同目录多文件时保留 rel 的父目录层级 |
| **拆分-按份数** | **两遍**：第一遍用 `DictLineReader` 读一遍只取 `lineCount()`，第二遍写 | 平均分必须先知道总行数；复用 reader 而不是自写扫换行，是为了行数口径与写出遍逐字节一致（见 §3.2） |
| **拆分-按每份大小** | **单遍**：写满 S 字节（按行边界切）就换新分片；单行本身 > S 时独占一片并记警告 | 无需预读总量 |
| **分片数护栏** | 预计 >10000 片：记警告继续；>50000 片：**拒绝执行**并提示调大每份大小 | 防 20 GB × 1 MB 把输出目录炸成 2 万个文件 |
| **换行 / 编码** | 输入 `\r\n` / `\r` / `\n` 统一识别（`DictLineReader` 已做）；**输出统一 `\n`**，末尾补换行；全程按原始字节，不做编解码 | 与去重页完全一致。⚠️ 已知行为：CRLF 源会被转成 LF（去重页同此），文档里写明，不当 bug |
| **行内不切断** | 拆分/合并/过滤都不改行内字节（含 `\0`、超长行） | 与去重页一致 |
| **进度口径** | 一律按**字节**推进（`已处理字节 / 总字节`）；拆分按份数时第 1 遍占 0–50%、第 2 遍 50–100% | 去重页是按文件数推进；新三页按文件数会在单文件大字典上「卡在 0%」，必须换口径 |
| **并发** | 四个面板共用**同一个 `DictToolRunner` 实例**，`runner.running` 是唯一真源；运行中所有面板的开始按钮禁用、输入控件禁用 | 引擎无共享静态状态，但一个实例一次只跑一个任务；四个独立实例反而要多套线程与状态同步 |
| **结果表** | 过滤：每源一行；合并：每源一行 + 顶部显示合并文件路径；拆分：**每分片一行**（虚拟 ListView 扛得住万级行） | 拆分的产物才是用户关心的东西 |
| **预估行** | 过滤：抽样 1 MiB/文件（≤20 个）算**通过率**→ 预计保留行数；合并：总字节 + 总行数；拆分：预计片数（按份数模式提示「需先统计行数，耗时约一遍读取」） | 复用去重页 `requestEstimate` 的采样思路 |
| **持久化** | 不做。输出目录每次由 `AppConfig.outputDir()` 派生；对话框上次目录复用 `AppConfig.lastDialogDir("dicttool")` | 延续第一阶段；不扩 `app_config.json` schema |
| **版本号** | 三个功能追加进 `doc/CHANGELOG.md` 现有「未发布」区块，与字典去重同版发布；发版版本号由用户定（建议 0.4.0） | 避免同一批功能拆成两个版本条目 |

---

## 三、C++ 底层：新增 `src/dict/`

### 3.1 `DictTypes.h`（新）— 把跨引擎共用类型从 `DedupEngine.h` 挪出来

去重页把 `SourceFile` / `FileResult` / `Estimate` / `WriteTarget` 定义在 `DedupEngine.h` 里，
新引擎直接 include 会形成「过滤依赖去重」的假耦合。**只做搬家，不改字段、不改语义**：

```cpp
// src/dict/DictTypes.h
namespace wifitools {

enum class WriteTarget { OutputDir = 0, InPlace = 1 };

struct SourceFile { std::filesystem::path src, rel; std::uint64_t size = 0; };
struct FileResult { QString sourcePath, outputPath, status;
                    std::uint64_t total=0, kept=0, removed=0, inBytes=0, outBytes=0; };
struct Estimate  { /* 同去重页原样 */ };

}
```

`DedupEngine.h` 改为 `#include "DictTypes.h"`，其余一行不动。
**兼容性**：两者同在 `namespace wifitools`，现有测试 `#include "DedupEngine.h"` 后
`wifitools::SourceFile` 照常可用，**现有测试零修改**。

### 3.2 `DictIo.h/.cpp`（新）— 从 `DedupEngine.cpp` 匿名命名空间提取的共享 IO

把下列函数从 `DedupEngine.cpp` 的 `namespace {}` 原样搬出（**行为不变**，`DedupEngine` 改为调用）：

```cpp
namespace wifitools::dictio {

bool hasTextExtension(const std::filesystem::path& p);

std::vector<SourceFile> expand(const std::vector<std::string>& inputs,
                                bool recursive, bool extensionFilter,
                                std::vector<QString>* warnings);

/// inPlace ? sf.src : outputDir / sf.rel
std::filesystem::path outputPathFor(const SourceFile& sf,
                                    const std::filesystem::path& outputDir, bool inPlace);

/// 按 order（处理顺序）分配输出路径；同名冲突加 " (2)" 并记警告。
/// DedupEngine 现有内联逻辑整体搬进来，三个引擎共用同一份命名规则。
std::vector<std::filesystem::path> allocateOutputPaths(
        const std::vector<SourceFile>& files, const std::vector<std::size_t>& order,
        const std::filesystem::path& outputDir, bool inPlace, std::vector<QString>* warnings);

/// 写 <target>.part → rename（Windows 目标存在时先删后搬）。
bool writeAtomically(const std::filesystem::path& finalPath,
                     const std::function<bool(std::ofstream&)>& produce, std::string* errMsg);
void removePart(const std::filesystem::path& finalPath);
}
```

> ⚠️ **不要新写 `countLines()`**：拆分的数行遍直接用现有的 `DictLineReader::lineCount()`
> （`DictLineReader.h:36`，`next()` 每次自动累加 `m_lineCount`）。理由不是省代码，而是
> **行数口径必须与写出遍逐字节一致**——自写一个「数换行」的函数，一旦对「末行无换行」
> 或「文件以换行结尾」的处理与 reader 有出入，第一遍算出的 `perPart` 就会错，
> 最后一片可能为空或溢出，而且这种 bug 只在大文件上偶发、极难查。

- `DedupEngine::expand` / `DedupEngine::outputPathFor` 两个 **public static 签名保持不变**，
  内部改为转发给 `dictio::`（`outputPathFor` 需在 `DedupEngine` 内取 `opts.writeTarget`/`opts.outputDir`
  再转发）。现有调用点（含 `DictToolRunner::requestEstimate`）零修改。
- ⚠️ `writeAtomically` 的签名**照抄现状**：`bool(fs::path, const std::function<bool(std::ofstream&)>&, std::string*)`
  （`DedupEngine.cpp:72` 就是这个形式，第三个参数 `errMsg` 别漏）。
- ⚠️ `writeAtomically` 的一个既有约定必须保留：`InPlace` 时 `produce` 回调尾部要
  `reader.close()` 再返回 true，否则 Windows 上 rename 因源文件被占用而失败
  （现有 `DedupEngine.cpp:661/1063` 注释就是这条）。新引擎照抄该写法。
- ⚠️ `produce` 回调里**只能 `return false`**（触发 `writeAtomically` 自己做回滚）；
  想中途放弃必须返回 false，不能在 `produce` 内删 `.part`（`DedupEngine.cpp:637` 注释）。

### 3.3 `DictText.h`（新，header-only）— 行内容检查：UTF-8 字符数 + 汉字

```cpp
namespace wifitools::dicttext {

struct LineInfo { std::uint64_t chars = 0; bool hasCjk = false; bool hasInvalid = false; };

/// 单遍解码：chars = UTF-8 字符数；hasCjk = 含 CJK 表意文字。
/// 非法序列（0x80–0xBF 领头、0xC0/0xC1、F5+、过长编码、超 0x10FFFF）：
///   消费 1 字节、计 1 字符、hasInvalid=true（**不抛错、不丢行**）。
/// 快速路径：先 memchr 扫 ≥0x80 的字节，全 ASCII 直接 chars=size、hasCjk=false。
inline LineInfo inspectLine(std::string_view line);

inline bool isCjkCodePoint(std::uint32_t cp);
}
```

判定区间（§二决策）：`0x3400–0x4DBF`、`0x4E00–0x9FFF`、`0xF900–0xFAFF`、`0x20000–0x2A6DF`。
**不含** `0x3000–0x303F`（中文标点）、`0xFF00–0xFFEF`（全角）、`0x3007`（〇，另议：按不在区间处理）。

### 3.4 `DictFilter.h/.cpp`（新）

```cpp
enum class CjkPolicy : int { Any = 0, OnlyCjk = 1, NoCjk = 2 };

struct FilterOptions {
    bool  lengthFilter = false;
    int   minLength = 0;          // UTF-8 字符数，含端点
    int   maxLength = 20;
    CjkPolicy cjkPolicy = CjkPolicy::Any;
    QString containsText;        // 空 = 不过滤（按 UTF-8 子串匹配）
    QString excludesText;        // 空 = 不过滤
    bool  recursive = true, extensionFilter = true;
    WriteTarget writeTarget = WriteTarget::OutputDir;
    std::filesystem::path outputDir;
};

struct FilterEstimate { std::uint64_t estimatedLines=0, estimatedKept=0, sampledBytes=0; double passRate=1.0; };
struct FilterReport  { bool ok=false; QString error; std::uint64_t totalLines=0, keptLines=0, removedLines=0;
                       std::vector<FileResult> results; std::vector<QString> warnings; bool cancelled=false; };

class DictFilterEngine {
public:
    /// 判定顺序：长度 → 汉字 → 排除文本 → 包含文本（先便宜的整数比较，最后才做子串查找）。
    static bool pass(std::string_view line, const FilterOptions& opts);

    static FilterEstimate estimate(const std::vector<SourceFile>&, const FilterOptions&,
                                   std::size_t sampleBytesPerFile = 1u << 20,
                                   std::size_t maxSampledFiles = 20);

    static FilterReport run(const std::vector<SourceFile>& files, const FilterOptions& opts,
                            const std::function<void(int, std::uint64_t, std::uint64_t)>& progress,
                            const std::function<bool()>& isCancelled);
};
```

- **单遍流式**：逐文件 `DictLineReader` 读 → `pass()` → 保留则写入（`dictio::writeAtomically`）。
  `total` 记全部行，`kept + removed == total`（`removed` 口径 = 被过滤掉的行，与去重页一致）。
- **子串匹配按 UTF-8 字节序列做**（`std::string_view::find`）：用户输入的中文在 UTF-8 源里也是
  同样字节序列，语义正确且零解码成本。
- 「包含文本」与「排除文本」同时命中时**以排除为准**（先判排除再判包含），行为写进 Tooltip。
- 空文件 / 空目录：照常生成 0 字节结果（与去重页一致）；空目录展开 0 个文件记一条警告。

**空行语义（⚠️ 必须照此实现，勿自创 `skipEmptyLines`）**

过滤页**不提供**「跳过空行」选项——空行由长度条件自然决定，避免多一个口径：

| 场景 | 空行结果 |
|---|---|
| 长度过滤**关闭**（默认） | **保留**（空行长度 0，不被任何条件命中；汉字/文本条件对空行也不命中） |
| 长度过滤开启且 `minLength == 0` | **保留** |
| 长度过滤开启且 `minLength >= 1` | 剔除（0 < minLength） |
| 汉字策略 ≠ 不限 | 空行**不含汉字**：OnlyCjk → 剔除；NoCjk → **保留** |
| 「包含文本」非空 | 空行不含任何文本 → **剔除**（符合直觉） |

> 注：空行参与 `total`/`removed` 统计（与去重页 `skipEmptyLines=false` 时一致），
> 空行被剔除时计进 `removed`，不是静默丢弃。

**输出目录为空**：仅 `writeTarget == OutputDir` 时要求非空，为空则入口 `error = "输出目录不能为空"`；
`InPlace` 模式不要求（与去重页规则一致）。

### 3.5 `DictMerge.h/.cpp`（新）

```cpp
struct MergeOptions {
    bool recursive = true, extensionFilter = true;
    std::filesystem::path outputDir;
    std::filesystem::path mergedFileName = u8"合并字典.txt";
};
struct MergeItem   { QString sourcePath; std::uint64_t lines=0, bytes=0; QString status; };
struct MergeReport { bool ok=false; QString error; std::uint64_t totalLines=0, totalBytes=0;
                     std::vector<MergeItem> items; std::filesystem::path output; bool cancelled=false; };
class DictMergeEngine {
public:
    static MergeReport run(const std::vector<SourceFile>& files, const MergeOptions& opts,
                           const std::function<void(int, std::uint64_t, std::uint64_t)>& progress,
                           const std::function<bool()>& isCancelled);
};
```

- **无任何索引/哈希/排序**：一个输出 `ofstream` + 逐文件 `DictLineReader` 顺序追加。
  内存 O(1)，20 GB 合并的耗时 ≈ 纯 IO 时间。
- **顺序 = `expand()` 返回顺序**（输入勾选顺序；目录内按相对路径字典序），不去重、不重排、
  不跳过空行。
- 输出路径 = `outputDir / mergedFileName`，走 `dictio::writeAtomically`（`.part` + rename）。
  文件名安全校验复用 `PathUtils::isSafeFileName`（与去重页合并文件名同一套规则）。
- 只有一个源文件时也照常工作（等价于规范化换行后的单文件拷贝）。
- 取消：`.part` 删除，无残留；已完成的部分内容随 `.part` 一起丢弃（合并是单文件产物，
  半截文件没有意义）。

### 3.6 `DictSplit.h/.cpp`（新）

```cpp
enum class SplitMode : int { ByCount = 0, BySize = 1 };

struct SplitOptions {
    SplitMode mode = SplitMode::ByCount;
    int   partCount = 4;                              // ByCount，1..10000
    std::uint64_t partSizeBytes = 200ull << 20;       // BySize
    bool  recursive = true, extensionFilter = true;
    std::filesystem::path outputDir;
};
struct SplitPart { std::filesystem::path path; std::uint64_t lines=0, bytes=0; };
struct SplitFileResult { QString sourcePath; std::vector<SplitPart> parts;
                         std::uint64_t totalLines=0, totalBytes=0; QString status; };
struct SplitEstimate { std::uint64_t estimatedParts=0, totalBytes=0, totalLines=0; bool needsTwoPass=false; };
struct SplitReport  { bool ok=false; QString error; std::vector<SplitFileResult> results;
                      std::vector<QString> warnings; bool cancelled=false; };

class DictSplitEngine {
public:
    /// a.txt → a_part001.txt；片数 ≥1000 时位数自动加宽（%0Nd，N=max(3, 位数)）
    static std::vector<std::filesystem::path> partNames(const SourceFile&, const SplitOptions&, int n);

    static SplitEstimate estimate(const std::vector<SourceFile>&, const SplitOptions&);
    static SplitReport run(const std::vector<SourceFile>&, const SplitOptions&,
                           progress, isCancelled);
};
```

**算法 A（ByCount，两遍）**

1. **数行遍**：`DictLineReader` 读一遍并丢弃 `next()` 的结果，读完取 `lineCount()`
   → `totalLines`（进度 0–50%，状态文案「统计行数中」）。每 4096 行查一次取消。
   读完必须 `close()`，再进第二遍（Windows 上同进程重开同一文件没问题，但保持一致更安全）。
   *代价*：reader 会把每行拷进内部 `std::string`，比「纯扫换行」慢一些；
   换来的是行数口径与写出遍**逐字节一致**（见 §3.2 的警告），这笔交易值得。
2. `perPart = ceil(totalLines / partCount)`；逐行写出，写满 `perPart` 行就换下一片
   （`<名>_part001` 起，片数 = `ceil(total / perPart)`）。
3. 结果**行序 = 源行序**（只切段，不重排）。空文件也生成 **1 个 0 字节分片**（与去重页 0 字节口径一致）。
4. `totalLines == 0` 时 `perPart` 取 1，避免除零。

> ⚠️ **实际片数可能少于用户填的份数（必须写进 UI Tooltip，别当 bug 修）**：
> 先算每片行数 `perPart = ceil(total/partCount)`，再由它反推片数 `ceil(total/perPart)`，
> 于是片数 ≤ 填写的份数。
> 例：9 行填 4 份 → `perPart = ceil(9/4) = 3` → `ceil(9/3) = 3` 片（3/3/3），
> 而不是硬凑成 4 片（2/2/2/3，各片不等长）。10 行填 4 份 → `perPart = 3` → 4 片（3/3/3/1）。
> 设计取舍：**保证每片行数相等**，代价是片数可能少 1 片。
> 估算行与结果表都要显示**实际片数**，不显示填写值。

**算法 B（BySize，单遍）**

- 逐行读；当前片**已有 ≥1 行**且 `当前片字节 + 本行字节 + 1 > partSizeBytes` → 关当前片、开新片。
- 因此除最后一片外，每片 ≥ `partSizeBytes - 最长行`；单行本身 > `partSizeBytes` 时独占一片 +
  记一条警告（「有 N 行超过每份大小，已各自独占一片」）。
- 末行无换行的源同样按「行 + 1 字节换行」计入，与输出统一补 `\n` 的行为对齐。

**两个模式共同**

- 分片写出全部走 `dictio::writeAtomically`（每片一个 `.part`），**同名已存在直接覆盖**（去重页同规则）。
- 取消：已**改名落盘**的分片保留（状态「已取消」），正在写的 `.part` 删除，无残留。
- 分片数护栏在 `estimate` 里算好后于 `run` 入口再查一次：>50000 → `error = "每份大小过小，预计产生 N 个文件，请调大每份大小"`；
  >10000 → `warnings` 记一条但不阻断。
- 允许一次选多个文件批量拆分（每个文件独立套同一套规则）；单文件时即「拆一个大文件」。

### 3.7 `DictToolRunner` 扩展（改现有文件）

```cpp
struct FilterRequest { QStringList targetPaths; QString outputDir;
                       int writeTarget=0; bool lengthFilter=false;
                       int minLength=0, maxLength=20; int cjkPolicy=0;
                       QString containsText, excludesText;
                       bool recursive=true, extensionFilter=true;
                       static FilterRequest fromVariantMap(const QVariantMap&);
                       FilterOptions toOptions() const; };
struct MergeRequest  { QStringList sourcePaths; QString outputDir;
                       QString mergedFileName = QStringLiteral("合并字典.txt");
                       bool recursive=true, extensionFilter=true; ... };
struct SplitRequest  { QStringList sourcePaths; QString outputDir; int mode=0;
                       int partCount=4; qint64 partSizeMiB=200;
                       bool recursive=true, extensionFilter=true; ... };

// QML 入口（三个，显式而非重载）
Q_INVOKABLE QString startFilterFromMap(const QVariantMap&);
Q_INVOKABLE QString startMergeFromMap(const QVariantMap&);
Q_INVOKABLE QString startSplitFromMap(const QVariantMap&);

// C++ 测试入口
QString startFilter(const FilterRequest&);   // 同 startDedup：返回空串=已启动
QString startMerge (const MergeRequest&);
QString startSplit (const SplitRequest&);
```

- **信号一律复用现有五个**：`finished / resultsReady / logLine / progressChanged / estimateReady`，
  **不新增信号**——QML 测试注入的 fake runner 只需认识现有信号，子集即可。
- `requestEstimate(map)` 增加一个 `tool` 键（`"dedup"`（缺省）/`"filter"`/`"merge"`/`"split"`）
  分派到对应引擎的 estimate；四个面板都用这一个入口，fake runner 表面不变。
- 线程/取消：三个入口复用现有 `m_worker` + `m_cancel` + `m_running` 逻辑
  （`startXxx` 前 `m_running` 为真直接拒绝「任务正在运行中」）。
- `resultsReady` 行结构：过滤/合并 = 现有 `{sourcePath, outputPath, status, total, kept, removed}`；
  拆分 = 每分片一行 `{sourcePath, outputPath, status:"完成", total:该片行数, kept:该片行数, removed:0}`。
  三个面板的结果表各自取所需列。

**⚠️ 两条「谁来写」的责任划分（去重页的既有实现决定的，别搞反）**

1. **日志文案写在 runner，不在引擎。** 引擎只返回 `report.warnings` 字符串数组，
   **不发任何信号、不打日志**。现有 `runInternal` 的模式（`DictToolRunner.cpp:247/317/326`）是：
   `emitLog("开始去重：%1 个目标")` → 逐条 `emitLog(w)` 转发 `report.warnings` →
   `emitLog("完成：保留 %1 行，剔除 %2 行")`。三个新入口照抄这个模式，
   文案改成「开始过滤/开始合并/开始拆分」「已取消」「完成：保留 N 行，剔除 N 行」
   「合并完成：N 个文件 → <路径>」「拆分完成：N 个分片」等**用户可见中文**。
2. **全局百分比必须在引擎里算，runner 只转发。** 现有 progress 回调传的是
   **局部** pct（`DedupEngine.cpp:561` 是 `oi * 100 / n`，按文件序号），runner 仅 `emitProgress(pct, …)`。
   新三页要跨文件累加的**字节口径**，只有引擎知道 `files` 的 size 之和，所以：
   - `progress` 回调**签名不动**（`(int pct, uint64 a, uint64 b)`，a/b 的含义各功能自定）；
   - 新引擎内部维护 `doneBytes`，`pct = doneBytes * 100 / totalBytes`，`totalBytes` 为空时按 0 兜底；
   - 拆分-按份数：`pct = 50 * doneBytes / totalBytes`（数行遍）+ `50 + 50 * doneBytes / totalBytes`（写出遍）；
   - **不要**改回调签名去传「已处理/总量」——那会动到去重页的调用点，违反「去重零改动」。
- `running` / `percent` / `statusText` 三个属性**都带 NOTIFY**
  （`DictToolRunner.h:49-51`：`running`→`runningChanged`，另两个→`progressChanged`），
  QML 里**可以直接绑定**，不必走 `Connections` 缓存。`DedupPanel` 用
  `Connections { onRunningChanged: root.running = root.runner.running }` 缓存到本地属性
  （`DedupPanel.qml:65-66`）是既有写法——新面板**照抄它**保持四个面板写法一致，别两套并存。
- 三个新入口**不新增任何成员变量**（`m_running`/`m_cancel`/`m_percent`/`m_worker` 全部复用），
  因此不需要给 `DictToolRunner` 加锁或改线程模型。

### 3.8 复杂度与内存（一张表说清成本）

| 功能 | IO 遍数 | 内存 | 用到的底层 | **不用**的底层 |
|---|---|---|---|---|
| 过滤 | 1 | O(1)（1 MiB 行缓冲） | `DictLineReader` / `DictText` / `DictIo` | 哈希、排序 |
| 合并 | 1 | O(1) | 同上 | 哈希、排序 |
| 拆分-按份数 | 2（数行 + 写） | O(1) | 同上 + `DictLineReader::lineCount()` | 哈希、排序 |
| 拆分-按大小 | 1 | O(1) | 同上 | 哈希、排序 |
| （对比）去重 | 1–2 | 24 B/行 或 外排临时文件 | 全部 | — |

---

## 四、QML UI

### 4.1 `DictionaryToolPage.qml`（改）— 顶部加页签

```
Item  objectName: "dictToolPage"          ← 不变（tst_MainSmoke 依赖）
  TabBar  objectName: "dictToolTabBar"    ← 新增，胶囊样式照抄 DedupPanel 的 TabBtn 几何
     [字典去重] [字典过滤] [字典合并] [字典拆分]
  StackLayout objectName: "dictToolStack"
     DedupPanel  objectName: "dedupPanel"   ← 一行不改
     FilterPanel objectName: "filterPanel"
     MergePanel  objectName: "mergePanel"
     SplitPanel  objectName: "splitPanel"
```

- 页面壳新增 4 个模型：`filterModel` / `mergeModel` / `splitModel`（各一）
  + `toolLogModel`（过滤/合并/拆分**共用一个日志模型**；去重保留自己的 `dedupLogModel`，不动）。
- 四个列表全部**保留勾选框**（`DictFileList.showCheck` 默认 `true`）：勾选 = 参与本次处理，
  语义与去重页一致；合并页的**勾选顺序**即拼接顺序，所以 `DictFileList` 的行顺序不可重排。
- `DictToolRunner` 仍是**唯一一个**，四个面板共享注入。
- ⚠️ QML 测试注意：`StackLayout` 下未选中页 `visible=false`，`findByName` 找不到
  非当前页元素。测非去重面板前必须先 `dictToolTabBar.currentIndex = n`。

### 4.2 `DictResultPane.qml`（新）— 右列复用组件

去重页右列是「TabBar(选项/结果预览/日志) + StackLayout + Flickable 选项页」。抽成组件供三个新面板
共用（**不去重构 `DedupPanel.qml`**，避免动已通过测试的代码）：

```qml
ColumnLayout {          // 330 宽卡片内容（DedupPanel:487 的 preferredWidth）
    required property var themeManager
    required property Component optionPage   // 页 0 由各面板注入自己的选项页
    property var results: []                 // 页 1 结果表数据
    required property var logModel           // 页 2 日志
    property string emptyResultHint: qsTr("暂无结果")
    property var statusColorFn: function (st) { return themeManager.textSecondary }
    property string resultsHeaderNote: ""    // 结果表上方的固定说明行（合并页放输出路径）
    property Component resultColumns         // 可选：自定义表头/列；缺省用内置四列
}
```

**⚠️ 内联 component 的处理（写这里是为了别在实现时纠结）**

`SectionCard` / `SectionTitle` / `SectionSubTitle` / `OptGroup` / `TabBtn` 目前都定义在
`DedupPanel.qml` 的**内联 `component {}`** 里（分别在 271 / 277 / 282 / 290 / 516 行），
不是独立文件。新面板拿不到它们，两个选择：

| 方案 | 代价 | 结论 |
|---|---|---|
| 提成独立 `DictCard.qml` / `DictOptGroup.qml` / `DictTabBtn.qml`，四个面板共用 | 要改 `DedupPanel.qml` 的 5 处引用 → 动到已全绿的 31 项去重测试 | ❌ 不做 |
| 在 `DictResultPane.qml` 里**再内联一份**这 5 个 component，三个新面板都从 `DictResultPane` 取 | 多约 60 行重复代码，但 `DedupPanel.qml` **一行不改** | ✅ 采用 |

- `DictResultPane` 同时对外提供这 5 个 component（QML 里 `component {}` 对外可见）：
  新面板写 `DictResultPane { id: rp; ... }` 后，选项页里直接用 `rp.OptGroup { }` / `rp.TabBtn { }`，
  外框用 `rp.SectionCard { }`——**只有这一处重复**，面板本身不用再抄。
- 未来若去重页也想改用独立组件，那是另一次独立的小重构（连同把 `SectionCard` 外框也搬过去），
  **不在本次范围内**。
- 结果表列：缺省内置 `文件名 / 状态 / 总行 / 保留 / 剔除` 五列（`resultsTotal` 控制表尾合计行）；
  合并页通过 `resultsHeaderNote` 放「合并输出 → 路径」，拆分页通过 `resultColumns` 换成
  `分片 / 行数 / 大小`。
- 样式逐行照抄 `DedupPanel.qml:486-979`（TabBtn 胶囊、`OptGroup`、结果表表头固定在 ListView 上方、
  日志自动钉底 `followingTail`），保证三个新面板与去重页视觉一致。
- `objectName` 一律加前缀（`rp` / `flt` / `mrg` / `spl`），见 §4.6。

### 4.3 `FilterPanel.qml`（新）

```
┌ 字典过滤                                                    ┌ 选项 ┬ 结果预览 ┬ 日志 ┐
│ ┌ 字典列表 ─────────────────────┐  ┌ 长度过滤 ────────────┐ │ ☐ 启用长度过滤      │
│ │ [+文件][+目录][清空]           │  │ 最小[ 0 ] 最大[ 20 ] │ │  ┌ 汉字 ──────────┐  │
│ │ ☑ a.txt      12 MB            │  └──────────────────────┘ │  │ 内容 [不限 ▾]   │  │
│ │ ☐ b/  📁 文件夹                │  ┌ 汉字 ────────────────┐ │  └────────────────┘  │
│ └───────────────────────────────┘  │ 内容 [不限 ▾]         │ │  ┌ 文本 ─────────┐  │
│                                     └──────────────────────┘ │  │ 包含[    ]      │  │
│                                     ┌ 文本 ────────────────┐ │  │ 排除[    ]      │  │
│                                     │ 包含[      ] 排除[  ] │ │  └────────────────┘  │
│                                     └──────────────────────┘ │  ┌ 写入方式 ─────┐  │
│                                     ┌ 写入方式 ────────────┐ │  │ ●输出目录      │  │
│                                     │ ●输出目录 ○覆盖原文件 │ │  │ ○覆盖原文件    │  │
│                                     └──────────────────────┘ │  └────────────────┘  │
│                                     ┌ 处理选项 ────────────┐ │  ┌ 处理选项 ─────┐  │
│                                     │ ☑目录递归 ☑仅常见扩展名│ │  │ ☑递归 ☑扩展名 │  │
│                                     └──────────────────────┘ │  └────────────────┘  │
├────────────────────────────────────────────────────────────┴─────────────────────┤
│ 输出目录 [                 ][浏览][打开]  [开始过滤][停止]  ▓▓░ 65%                    │
│ 预计 1200 万行（共 3 个文件）· 抽样通过率 42% · 预计保留 504 万行                        │
└───────────────────────────────────────────────────────────────────────────────────────┘
```

**控件默认值表（QML 初始值必须与此一致，图与码不许各写一套）**

| 控件 | objectName | 默认 | 说明 |
|---|---|---|---|
| 启用长度过滤 | `filterLenCheck` | `false` | 关时两个 SpinBox **仍可见但置灰**（看得到当前值比隐藏更省心） |
| 最小 / 最大长度 | `filterMinSpin` / `filterMaxSpin` | `0` / `20` | `from: 0, to: 65536`；`editable: true`，用户可键入 |
| 汉字内容 | `filterCjkCombo` | `0`（不限） | 三项：`不限 / 只保留含汉字的行 / 排除含汉字的行` |
| 包含 / 排除文本 | `filterContainsField` / `filterExcludesField` | `""` | 空 = 不过滤 |
| 写入方式 | `filterWriteOutputRadio` / `filterWriteInPlaceRadio` | `0`（输出目录） | 同一 `ButtonGroup` 互斥 |
| 目录递归 / 仅常见扩展名 | `filterRecursiveCheck` / `filterExtFilterCheck` | `true` / `true` | 与去重页一致 |
| 输出目录 | `filterOutDirField` | `AppConfig.outputDir()` | 与去重页 `Component.onCompleted` 同款初始化 |

- 长度框用 `ModernSpinBox`（`from: 0, to: 65536`；⚠️ 该组件 `inputMethodHints: ImhDigitsOnly` 硬编码，
  只能填非负整数——长度/份数/大小都是非负，正好合适）。
- `minLength > maxLength` 时**不置灰**，点开始才报错（避免用户以为坏了）；错误文案
  「最小长度不能大于最大长度」。
- 汉字 `ModernCombo`：`["不限", "只保留含汉字的行", "排除含汉字的行"]`。
- 过滤**不提供**「合并输出为单个文件」（合并是独立面板，避免两种合并语义并存）。
- 空行行为见 §3.4 的「空行语义」表；**不提供**「跳过空行」选项。
- 本面板全部控件走 `OptionRow.qml` 且 `help` 必填（结构性保证，不是逐处自觉）。

### 4.4 `MergePanel.qml`（新）

```
┌ 字典合并                                ┌ 选项 ┬ 结果预览 ┬ 日志 ┐
│ ┌ 字典列表 ────────────┐  ┌ 输出 ──────┐ │ 文件名[合并字典.txt]    │
│ │ [+文件][+目录][清空]  │  └───────────┘ │  ┌ 处理选项 ──────────┐ │
│ │ ☑ 1 a.txt  12 MB     │  ┌ 处理选项 ──┐ │  │ ☑目录递归          │ │
│ │ ☑ 2 b/  📁 文件夹     │  │ ☑目录递归   │ │  │ ☑仅常见字典扩展名  │ │
│ │ ☑ 3 c.txt   8 MB     │  │ ☑仅常见扩展 │ │  └────────────────────┘ │
│ └──────────────────────┘  └───────────┘ │                          │
├─────────────────────────────────────────┴──────────────────────────┤
│ 输出目录 [              ][浏览][打开]  [开始合并][停止]  ▓▓░ 65%      │
│ 共 3 个文件 · 预计 3.2 GB / 8500 万行 · 输出 合并字典.txt              │
└─────────────────────────────────────────────────────────────────────┘
```

- 结果表**首行固定显示**「合并输出 → `<路径>`」（`resultsHeaderNote`），下表每源一行：
  序号 / 文件名 / 行数 / 字节 / 状态。
- 「开始合并」按钮文案与对象名独立（`mergeStartButton`），与去重的 `startButton` 不冲突
  （不同面板、不同 Tab，objectName 唯一即可）。

**控件默认值**

| 控件 | objectName | 默认 | 说明 |
|---|---|---|---|
| 输出文件名 | `mergeNameField` | `"合并字典.txt"` | 非法名（`/ \ :` 或 `..`）点开始才报错 |
| 目录递归 / 仅常见扩展名 | `mergeRecursiveCheck` / `mergeExtFilterCheck` | `true` / `true` | 与去重页一致 |
| 输出目录 | `mergeOutDirField` | `AppConfig.outputDir()` | **必填**，为空点开始报错 |
| 写入方式 | — | 无此选项 | 合并只写输出目录，没有覆盖概念 |

- 合并页**没有**「跳过空行」「去重」开关：语义就是原样拼接（含空行）。这一点写进页面的功能说明块，
  免得用户拿它当「顺手去个重」。

### 4.5 `SplitPanel.qml`（新）

```
┌ 字典拆分                                ┌ 选项 ┬ 结果预览 ┬ 日志 ┐
│ ┌ 字典列表 ────────────┐  ┌ 拆分方式 ─┐ │ ●按份数   ○按每份大小     │
│ │ [+文件][+目录][清空]  │  │ 份数[ 4 ]  │ │  ┌ 按份数 ───────────┐  │
│ │ ☑ big.txt   8.1 GB   │  │ 每份[200]MB│ │  │ 份数[ 4 ]           │  │
│ └──────────────────────┘  └───────────┘ │  └────────────────────┘  │
│                                          │  ┌ 处理选项 ──────────┐ │
│                                          │  │ ☑递归 ☑扩展名     │ │
│                                          │  └────────────────────┘ │
├──────────────────────────────────────────┴──────────────────────┤
│ 输出目录 [              ][浏览][打开]  [开始拆分][停止]  ▓▓░ 65%      │
│ 共 1 个文件 · 8.1 GB · 预计 40 份 · 按份数需先统计行数（约一遍读取）   │
└───────────────────────────────────────────────────────────────────┘
```

- 拆分方式的两个分支用 `visible: mode === 0/1` 切换（不是 `enabled`，省心且与去重页做法一致）。
- 结果表**逐分片一行**：源文件名 → 分片文件名 / 该片行数 / 该片大小 / 状态；
  万级行由 `ListView` 虚拟化，`DictionaryToolPage` 里不缓存全量（模型里已有）。

**控件默认值**

| 控件 | objectName | 默认 | 范围 / 换算 |
|---|---|---|---|
| 拆分方式 | `splitModeCountRadio` / `splitModeSizeRadio` | `0`（按份数） | 同一 `ButtonGroup` 互斥 |
| 份数 | `splitCountSpin` | `4` | `from: 1, to: 10000`；越界点开始报错 |
| 每份大小 | `splitSizeSpin` | `200`（MB） | `from: 1, to: 1048576`（MB）；C++ 侧 × 1 MiB = `partSizeBytes` |
| 目录递归 / 仅常见扩展名 | `splitRecursiveCheck` / `splitExtFilterCheck` | `true` / `true` | 与去重页一致 |
| 输出目录 | `splitOutDirField` | `AppConfig.outputDir()` | **必填**，为空点开始报错 |

**⚠️ 份数 Tooltip 必须写明实际片数可能更少**（否则用户以为是 bug）：
「每份行数相等，无法整除时片数可能少于填写的份数（9 行填 4 → 得 3 片）」。详见 §3.6 的说明。
估算行与结果表都显示**实际片数**，不显示填写值。

- 拆分页支持一次选多个文件批量拆分（需求原文是「拆一个大文件」，这里取超集：单选即拆一个大文件；
  多选时每个文件独立成一套分片）。这一点同样写进功能说明块。

### 4.6 新增/改动的 `objectName` 清单（测试定位依赖）

| 组件 | objectName |
|---|---|
| `DictionaryToolPage` | `dictToolTabBar`、`dictToolStack`（`dictToolPage` 不变） |
| `DictResultPane` | `<前缀>TabBar`、`<前缀>Stack`、`<前缀>ResultListView`、`<前缀>LogView`、`<前缀>LogTitle`、`<前缀>OptScroll`、`<前缀>OptColumn` |
| `FilterPanel` | `filterPanel`、`filterTitleLabel`、`filterLenCheck`、`filterMinSpin`、`filterMaxSpin`、`filterCjkCombo`、`filterContainsField`、`filterExcludesField`、`filterWriteOutputRadio`、`filterWriteInPlaceRadio`、`filterRecursiveCheck`、`filterExtFilterCheck`、`filterOutDirField`、`filterEstimateLabel`、`filterStartButton`、`filterStopButton`、`filterErrorDialog` / `filterErrorLabel` |
| `MergePanel` | `mergePanel`、`mergeNameField`、`mergeRecursiveCheck`、`mergeExtFilterCheck`、`mergeOutDirField`、`mergeEstimateLabel`、`mergeStartButton`、`mergeStopButton`、结果表 `mergeResultNoteLabel`、`mergeErrorDialog` / `mergeErrorLabel` |
| `SplitPanel` | `splitPanel`、`splitModeCountRadio`、`splitModeSizeRadio`、`splitCountSpin`、`splitSizeSpin`、`splitRecursiveCheck`、`splitExtFilterCheck`、`splitOutDirField`、`splitEstimateLabel`、`splitStartButton`、`splitStopButton`、`splitErrorDialog` / `splitErrorLabel` |

三个错误框的 `objectName` 与文案**逐字对齐**（`min>max` / 文件名非法 / 输出目录为空 / 参数越界），
便于 QML 用例只按 `objectName` 断言而不匹配文案。

### 4.7 面板骨架的复用与刻意的重复

三个新面板**各自独立文件**，但右列整块由 `DictResultPane` 提供、左侧列表由 `DictFileList` 提供、
每个选项行由 `OptionRow` 包一层。「底栏（输出目录 + 浏览/打开 + 开始/停止 + 进度 + 估算行）」
这 ~60 行在三个面板里**允许重复**（各面板按钮文案/校验不同，抽成组件反而要塞一堆回调）——
这是刻意的取舍，写明以免后续被当成待重构项。

---

## 五、边界与失败模式

1. **过滤四条件全关**：等价于「规范换行后的逐文件拷贝」，照常输出（不是「什么都不做」）。
2. **包含与排除同时命中**：以**排除**为准；Tooltip 里写明优先级。
3. **`minLength > maxLength`**：`run` 入口直接 `error = "最小长度不能大于最大长度"`，不产出任何文件。
4. **非法 UTF-8**：按 §3.3 兜底（1 字节 = 1 字符，`hasInvalid=true`），**不丢行、不报错**；
   过滤只在「汉字判定」上忽略非法序列。
5. **CRLF → LF**：输出统一 `\n`、末尾补换行；CRLF 源会被转换（去重页同此行为，写入功能说明文案）。
6. **含 `\0` / 超长行**：原样保留，不截断；超长行在拆分-按大小模式下独占一片。
7. **空文件 / 空目录**：过滤、合并照常产出（0 字节 / 只含一次空结果）；拆分生成 1 个 0 字节分片；
   空目录展开 0 个文件记一条警告。
8. **合并只有一个源文件**：照常工作（等价单文件拷贝）。
9. **合并输出目录为空**：`run` 与 runner 入口**双份校验**（对齐去重页 `S-1` 的双入口校验做法）。
10. **文件名非法**（含 `/ \ :` 或 `..`）：`PathUtils::isSafeFileName` 双入口校验并拒绝。
11. **拆分片数护栏**：>10000 片记警告继续；>50000 片拒绝执行（§二决策）。
12. **拆分 `partCount` 越界**：`<1` 或 `>10000` 拒绝（「份数需在 1–10000 之间」）。
13. **拆分-按大小 `partSizeBytes == 0`**：拒绝（「每份大小需大于 0」）。
14. **覆盖原文件（仅过滤页）**：`.part` 建在源同目录；`produce` 尾部先 `reader.close()` 再返回；
    取消/失败只删 `.part`，源文件永远是完整旧内容。
15. **结果文件已存在**：直接覆盖（去重页同规则）；覆盖模式下日志明示「已覆盖原文件」。
16. **同名相对路径冲突**：输出目录下加 ` (2)`（复用 `dictio::allocateOutputPaths`，与去重页同一份逻辑）。
17. **取消**：三个引擎都在写出循环里每 1024/4096 行查一次取消标志；
    过滤/合并删 `.part`；拆分保留已落盘分片（状态「已取消」）、删在写的 `.part`。
18. **临时文件**：三个引擎**都不产生临时文件**（无外排路径），`.dicttool_tmp/` 只属于去重页。
19. **确定性**：同样输入永远得到同样的输出（合并/过滤单遍无随机性；拆分片数由行数/大小唯一确定）。
20. **并发**：一个 `DictToolRunner` 一次只跑一个任务；`running` 为真时四个面板的开始按钮
    全部禁用、输入控件全部禁用（去重页既有行为照抄到新面板）。
21. **不做工具状态持久化**：输出目录每次由 `AppConfig.outputDir()` 派生，不改 `app_config.json` schema。
22. **输出目录为空**：合并、拆分必填，为空点开始报错「输出目录不能为空」；
    过滤页仅在「输出目录」模式下必填，「覆盖原文件」模式下不要求（与去重页规则一致）。
23. **按份数拆分：实际片数可能少于填写份数——这不是 bug**。9 行填 4 份得 3 片（保证每片行数相等），
    详见 §3.6。UI Tooltip、估算行、结果表都显示**实际片数**。
24. **⚠️ 已知限制（去重页已存在，本次不修，仅需在文档里写明）**：若把**输出目录设成源目录**，
    上一次产出的 `.txt` 会在下一次运行时被当作源文件一起收录（结果是结果被再处理一次，不会丢数据，
    但重复占时间）。合并的输出文件、拆分的分片都是 `.txt`，尤其容易被误收录。
    建议在三个新面板的输出目录字段旁提示「建议输出到源目录之外」。
25. **不使用 `std::expected`**：三个引擎的错误返回与去重页统一为 `ok` + `error` 字段，
    避免同一层出现两套错误约定（代价是「失败」与「取消」要靠 `cancelled` 区分）。

---

## 六、构建接线

`CMakeLists.txt`
- `WIFITOOLS_LIB_SOURCES` += `src/dict/DictIo.cpp`、`src/dict/DictFilter.cpp`、
  `src/dict/DictMerge.cpp`、`src/dict/DictSplit.cpp`
- `SOURCES` += `src/dict/{DictTypes,DictIo,DictText,DictFilter,DictMerge,DictSplit}.h`
- `qt_add_qml_module` `QML_FILES` += `ui/DictResultPane.qml`、`ui/FilterPanel.qml`、
  `ui/MergePanel.qml`、`ui/SplitPanel.qml`

`tests/CMakeLists.txt`
- `wifitools_add_test(test_dict_io      test_dict_io.cpp)`      ← 新增：给 dictio:: 补直接用例
- `wifitools_add_test(test_dict_text    test_dict_text.cpp)`    ← 新增：UTF-8 字符数与汉字判定
- `wifitools_add_test(test_dict_filter  test_dict_filter.cpp)`
- `wifitools_add_test(test_dict_merge   test_dict_merge.cpp)`
- `wifitools_add_test(test_dict_split   test_dict_split.cpp)`
- 现有 `test_dict_dedup` **不删不改**（`DictIo` 提取的重构回归就靠它兜底）
- 五个新测试目标一律用现成的 `wifitools_add_test()`（`TEMP/TMP` 已重定向到构建目录 tmp，
  别自己另写 `add_test`，否则会踩「X 盘进程写系统 Temp 被拒」的坑）

> CTest 数从当前 19 增至 **24**（新增 5 个测试目标；QML 仍算 1 个 `WifiToolsTest`）。

---

## 七、文件清单

**新增 C++**：`src/dict/DictTypes.h`、`src/dict/DictIo.h/.cpp`、`src/dict/DictText.h`、
`src/dict/DictFilter.h/.cpp`、`src/dict/DictMerge.h/.cpp`、`src/dict/DictSplit.h/.cpp`

**新增 QML**：`ui/DictResultPane.qml`、`ui/FilterPanel.qml`、`ui/MergePanel.qml`、`ui/SplitPanel.qml`

**新增测试**：`tests/test_dict_io.cpp`、`tests/test_dict_text.cpp`、`tests/test_dict_filter.cpp`、
`tests/test_dict_merge.cpp`、`tests/test_dict_split.cpp`（共 5 个新目标，见 §六）

**修改**：`src/dict/DedupEngine.h`（仅改成 include `DictTypes.h`）、`src/dict/DedupEngine.cpp`
（仅把 6 个匿名命名空间函数改为调用 `dictio::`）、`src/dict/DictToolRunner.h/.cpp`（+3 入口 +3 参数结构）、
`ui/DictionaryToolPage.qml`、`CMakeLists.txt`、`tests/CMakeLists.txt`、
`tests/test_dict_runner.cpp`（+3 组用例）、`tests/tst_QmlComponents.qml`（+3 组用例）

**文档**：`doc/DESIGN.md`、`doc/UI-DESIGN.md`、`doc/CHANGELOG.md`、`AGENTS.md`、
`doc/PLAN-DICT-DEDUP-2026-10-03.md`（§十一加一行指向本文档）

**无需改动**：`dev_tools/build-package.ps1`、`dev_tools/installer.nsi`、`CMakePresets.json`
（本次只加源文件与 QML 文件，不新增资源、不改工具链、不碰打包流程）。

---

## 八、测试（功能 → 用例覆盖矩阵）

### 8.1 C++ — `tests/test_dict_filter.cpp`

| # | 功能点 | 用例 |
|---|---|---|
| 1 | **行序不变** | 过滤后每行都是源的子序列（逐行断言） |
| 2 | **不去重** | 全通过的输入里重复行原样保留（输出重复数 == 输入重复数） |
| 3 | 长度区间 关 | 等价拷贝（仅换行规范化） |
| 4 | 长度区间 开·闭区间 | `len == min` 与 `len == max` 都保留；`min-1`/`max+1` 剔除 |
| 5 | 长度按字符数 | `密码abc` = 5 字符（非 7 字节）；全 ASCII 行 = 字节数 |
| 6 | 汉字 只保留含汉字 | `abc` 剔除、`你好` 保留、`abc你好` 保留 |
| 7 | 汉字 排除含汉字 | 与上一条相反；中文标点行（`，` `。`）按「不含汉字」处理 |
| 8 | 汉字 扩展区 | U+3400（扩展 A）、U+20000（扩展 B）判为汉字；`〇`(U+3007) **不**判为汉字 |
| 9 | 非法 UTF-8 | 孤立续字节、`0xC0`、`0xF5` 不丢行、不抛异常，字符数按兜底规则 |
| 10 | 包含文本 开/关 | 中文子串、英文子串均命中；空文本 = 不过滤 |
| 11 | 排除文本 开/关 | 命中即剔除；与包含同时命中时**排除优先** |
| 12 | 四条件全关 | 等价拷贝 |
| 13 | `min > max` | 入口报错，不产出任何文件 |
| 14 | 写入=输出目录 | 源字节级不变；结果落 `outputDir/rel`，结构与名字一致 |
| 15 | 写入=覆盖原文件 | 源被替换、`.part` 已删、输出目录被忽略 |
| 16 | 覆盖中途取消 | 源仍是完整旧内容、无 `.part` |
| 17 | 空文件 / 空目录 | 0 字节结果；空目录记警告 |
| 18 | 计数口径 | `kept + removed == total` |
| 19 | **空行语义** | 四条件全关时保留空行；`minLength>=1` 时空行剔除且**计入 `removed`**；`OnlyCjk` 剔除空行、`NoCjk` 保留空行；含「包含文本」时空行剔除 |
| 20 | 取消 | 正常返回、无 `.part` 残留、源文件不变（`InPlace` 下尤其要断言源完好）、不抛异常 |
| 21 | `estimate()` | 抽样通过率与真实通过率误差 < 10 个百分点（固定样本） |

### 8.2 C++ — `tests/test_dict_merge.cpp`

| # | 功能点 | 用例 |
|---|---|---|
| 1 | **原样拼接** | 输出 == 各源按顺序逐行拼接（逐字节断言） |
| 2 | **不去重 / 不重排** | 跨文件重复行全部保留；文件内顺序不变 |
| 3 | **保留空行** | 源里的空行出现在输出中（与去重页「跳过空行」行为不同，此处固定为保留） |
| 4 | 顺序 = 勾选顺序 | 反向勾选 → 输出顺序随之反转 |
| 5 | 目录展开顺序 | 目录内多文件按相对路径字典序；递归含子目录 |
| 6 | 单文件输入 | 等价单文件拷贝 |
| 7 | 文件名可改 / 默认名 | 默认 `合并字典.txt`；改名生效 |
| 8 | 文件名非法 | `a/b.txt`、`..`、`C:x` 被拒（双入口） |
| 9 | 输出目录为空 | 拒绝执行 |
| 10 | 源文件不变 | 全部源字节级不变 |
| 11 | 结果已存在 | 直接覆盖（字节级等于新内容） |
| 12 | 取消 | `.part` 删除、无残留、不抛异常 |
| 13 | 换行规范化 | CRLF 源 → 输出 LF，末尾恰好一个 `\n` |
| 14 | 含 `\0` / 超长行 | 原样保留 |
| 15 | 空文件 | 输出仍生成（0 字节） |

### 8.3 C++ — `tests/test_dict_split.cpp`

| # | 功能点 | 用例 |
|---|---|---|
| 1 | **按份数·整除** | 8 行拆 4 份 = 每份 2 行；片名 `a_part001.txt`…`a_part004.txt` |
| 2 | **按份数·不整除** | 10 行拆 4 份 → `ceil(10/ceil(10/4)=3)` = 4 片（3/3/3/1），总和 == 10 |
| 2b | **按份数·片数少于填写值** | 9 行拆 4 份 → `ceil(9/3)=3` 片（3/3/3），**不是 4 片**（保每片等长，钉死这个语义） |
| 3 | **按份数·顺序不变** | 各片内容 = 源对应连续段的原样切片（逐字节） |
| 4 | **按份数·空文件** | 生成 1 个 0 字节分片 |
| 5 | `partCount` 越界 | 0 / -1 / 10001 拒绝；1 → 单片（等于拷贝） |
| 6 | **按大小·边界** | 每份 100 B：每片都在行边界断开；除末片外均 ≥ 100 B − 最长行 |
| 7 | **按大小·超长行** | 单行 > 目标大小 → 独占一片 + 警告 |
| 8 | `partSizeBytes == 0` | 拒绝执行 |
| 9 | **行序不变** | 所有片拼回 == 源（仅换行规范化差异） |
| 10 | 片名位数加宽 | 片数 ≥1000 时 `_part1000`（4 位），前面补齐 `_part0001` |
| 11 | 相对目录层级 | 多目录输入时片落在 `outputDir/<rel 父目录>/` 下 |
| 12 | 多文件批量 | 每个文件独立成一套分片，互不干扰 |
| 13 | 片已存在 | 直接覆盖 |
| 14 | 护栏 | 预计 10001 片 → 警告仍执行；>50000 片 → 拒绝 |
| 15 | 取消 | 已落盘片保留、在写 `.part` 删除、源文件不变 |
| 16 | 含 `\0` / CRLF | 切片内容按 LF 规范化后逐字节相等 |

### 8.4 C++ — `tests/test_dict_runner.cpp`（新增 3 组，其余不动）

| # | 功能点 |
|---|---|
| 1 | `startFilterFromMap` 键解析（含 `writeTarget`、`cjkPolicy`、长度边界） |
| 2 | `startFilterFromMap` → `finished(true)` + `resultsReady` 的 `total/kept/removed` 正确 |
| 3 | 非法参数（无输入 / 输出目录空 / `min>max`）→ 返回拒绝串且不发 `finished(true)` |
| 4 | `startMergeFromMap` 键解析 + 成功路径 + `resultsReady` 行数 == 源数 |
| 5 | `startMergeFromMap` 文件名非法 → 拒绝串 |
| 6 | `startSplitFromMap` 键解析（`mode` / `partCount` / `partSizeMiB→字节`） |
| 7 | `startSplitFromMap` → `resultsReady` 行数 == 实际片数 |
| 8 | 三个入口互斥：任务运行中再调任一入口 → 「任务正在运行中」 |
| 9 | `requestEstimate` 带 `tool` 键分派正确（filter/merge/split 三条文案各自非空且语义对） |

### 8.5 QML — `tests/tst_QmlComponents.qml` 新增 `DictToolTabsTests`

| # | 用例 |
|---|---|
| 1 | `DictionaryToolPage` 顶部 `TabBar` 有 4 个页签，默认索引 0 |
| 2 | 切页签：`filterPanel` / `mergePanel` / `splitPanel` 依次 `visible==true`，其余 false |
| 3 | `dictToolPage` 与 `dedupPanel` 的 `objectName` 未变（回归） |
| 4 | 四个面板 + `DictResultPane` 均可实例化 |
| 5 | **每个新选项都有悬停说明**：遍历三个新面板的全部 `OptionRow`，`help` 非空 |
| 6 | 过滤：长度开关关 → 两个 SpinBox 可见性按约定；`min>max` 点开始 → 错误框且不调 runner |
| 7 | 过滤：覆盖原文件 → 输出目录输入框 `enabled==false` |
| 8 | 过滤：汉字 `ModernCombo` 三项、`cjkPolicy` 回写属性正确 |
| 9 | 合并：改文件名 → `collectParams()` 带出新名；文件名非法 → 错误框 |
| 10 | 拆分：按份数/按每份大小切换 → 对应 SpinBox 可见性互换；单位换算（200 MB → 209715200 字节） |
| 11 | `running=true` 时三个新面板的开始按钮禁用、停止可用、输入控件禁用 |
| 12 | 注入 `resultsReady` → 过滤结果表行数/内容正确；拆分结果表按分片逐行 |
| 13 | 注入 `estimateReady` → 各面板估算行文本更新 |
| 14 | 四个面板左栏列表标题下方均有「功能说明」块，且 `wrapMode == Text.WordWrap`、文本非空 |
| 15 | 拆分 Tooltip 文案含「片数可能少于填写的份数」；份数 SpinBox `from==1 && to==10000` |

**⚠️ 写这组用例前必读的三个坑（`AGENTS.md` 已记，别重新踩）**

1. **`findByName` 不能穿透 ListView 虚代理**。用例 12 校验结果表行内容时，
   必须 `list.itemAtIndex(i)` 先取到 delegate 再在 delegate 内查子项；
   且查找要写在 `waitUntil` **轮询函数内部**（每次重新求值），不能先算好再轮询。
2. **`Dialog.contentItem` 是懒创建的**：未 `open()` 前根本不存在正文。用例 6 / 9 / 10 查错误框
   文案时，必须先 `dialog.open()`（或点开始按钮）再 `findByName`。
3. **fake runner 沿用 `DedupPanelTests` 现有写法**（`Connections{ ignoreUnknownSignals: true }`
   + 手动 `emit`），**不要**新建一套；三个新面板与去重页共用同一个 `DictToolRunner` 实例，
   fake 只需覆盖 `running/percent/statusText` 三个属性与 `finished`/`resultsReady`/`logLine`/
   `progressChanged`/`estimateReady` 五个信号即可（与 §3.7「不新增信号」配套）。

### 8.6 回归

- `test_dict_dedup`（现有 31 项）、`test_dict_runner`（现有 13 项）、`tst_MainSmoke.qml`、
  `DedupPanelTests`：**一行不改必须全绿** —— 这是 `DictIo` 提取重构 + `DictTypes.h` 搬家的安全网。
- `test_resources` 必须全绿（本次不碰 `qt_add_resources`）。
- 手工验收：造一个含中文/CRLF/空行/超长行的样本文件，跑完三个功能，逐字节比对输出；
  再造 8 GB 样本确认内存占用不涨、进度条平滑。

---

## 九、文档更新

- `doc/DESIGN.md`：「字典工具层（src/dict）」章节补 `DictTypes` / `DictIo` / `DictText` /
  `DictFilter` / `DictMerge` / `DictSplit` 的职责与接口；把「行顺序绝不修改」那条约定从
  「去重」扩到「去重 / 过滤 / 合并 / 拆分」四个功能，并写明输出统一 LF 的规范化行为。
- `doc/UI-DESIGN.md`：新增「工具版块 → 字典工具」顶栏页签与三个新面板布局（右列复用组件说明）。
- `doc/CHANGELOG.md`：**把现有「未发布：字典去重工具（2026-10-03 起）」的区块标题改成
  「字典工具（去重 / 过滤 / 合并 / 拆分）」**，再追加三条用户可见功能。
  **不写**内部实现名（不出现 `DictIo` / `DictFilter` / `LineHasher` / `ExternalSorter` / UTF-8 判定）。
  ⚠️ 这份文档是**打进安装包**的 `:/CHANGELOG.md`（`test_resources.cpp` 会校验），改完必须跑该测试。
- `AGENTS.md`：模块一览补 6 行（`DictTypes`/`DictIo`/`DictText`/`DictFilter`/`DictMerge`/`DictSplit`，
  与 `DictLineReader`/`DedupEngine`/`DictToolRunner` 并列）；把「字典去重行顺序绝不修改」扩成
  「字典工具的四个功能都不修改行顺序，输出统一 LF、末尾补换行」；测试文件计数由「18 个测试文件」
  改为 23 个（+5）；构建踩坑段落无需改（本次不涉及工具链）。
- `doc/PLAN-DICT-DEDUP-2026-10-03.md`：文首加指向行 + §十一 三条各加一句「→ 已由
  `PLAN-DICT-TOOLS-PHASE2-2026-10-05.md` 接手」。
- **不需要做的事**：仓库里没有 `.ts` 翻译文件（`glob **/*.ts` 无结果），项目不跑 `lupdate`/`lrelease`
  流程，UI 文案**直接写中文**即可，不用管翻译更新。

---

## 十、实施顺序

1. **`DictTypes.h` + `DictIo`**：`DedupEngine.h` 改 include、`DedupEngine.cpp` 改为调用 `dictio::`
   （**纯搬运，零行为变更**）→ `ninja` + `ctest` 必须全绿（此时 `test_dict_dedup` 就是回归网）。
2. `tests/test_dict_io.cpp`：给 `dictio::` 补直接用例（`expand` / `allocateOutputPaths` /
   `writeAtomically`），把新文件清单外的东西先钉住。
3. `DictText.h` + `tests/test_dict_text.cpp`：UTF-8 字符数与汉字判定（**最容易出错、最该先单测的纯函数**）。
4. `DictFilter` + `tests/test_dict_filter.cpp`（§8.1 二十一项）。
5. `DictMerge` + `tests/test_dict_merge.cpp`（§8.2 十五项）。
6. `DictSplit` + `tests/test_dict_split.cpp`（§8.3 十七项）。
7. `DictToolRunner` 三个入口 + `requestEstimate` 的 `tool` 分派 + `tests/test_dict_runner.cpp` 新增 3 组。
8. CMake 接线 → 编译 → `ctest` 全绿（此时**还没有任何 UI 改动**，功能已完整可用）。
9. QML：`DictResultPane.qml` → `FilterPanel.qml` → `MergePanel.qml` → `SplitPanel.qml`
   → `DictionaryToolPage.qml` 加页签接线。
10. `tests/tst_QmlComponents.qml` 新增 `DictToolTabsTests`（§8.5 十五项）→ QML 测试全绿。
11. 文档六份更新（含旧计划 §十一 的交叉引用）。
12. 手工验收：样本文件三功能逐字节比对 + 8 GB 大文件内存/进度观察。

**每一步都要 `ctest` 全绿再进下一步**；第 1 步之后与第 8 步之后是两个硬门槛（前者保证重构零回归，
后者保证 C++ 层完整可用）。

**构建与测试的节奏（`AGENTS.md` 已记，这里再钉一次）**

- 本仓库构建链**只在 `danger-full-access` 下可用**；`workspace-write` 会因禁止间接子进程创建而
  ninja/cmake 静默卡死（CPU=0、零输出），此时**不要重试**，改权限或走 VSCode 的
  `build-clang-release` 任务。
- 步骤 1–8 每步都要 `ninja -j4` 后跑 `ctest --test-dir build/clang-release`。
- **新增 QML 文件必须重编**（走 qmlcachegen，改 `.qml` 本身也要重编才进二进制）；
  但**改 `tests/tst_QmlComponents.qml` 不用重编**（QML 测试从源码目录加载），重跑
  `WifiToolsTest.exe` 即可。
- 手跑 QML 测试必须按 `AGENTS.md` 配方：`-o report.txt,txt` + stdout 丢 `$null`
  （任何形式的 stdout 重定向都会静默崩溃）；`PATH` 里编译器 bin 在 Qt bin 之前。
- 排查 QML 静态错误用 `qmllint --bare -I <Qt qml 目录> <file>`；
  **`SpinBox` 不能赋 `color`/`indicator` 等属性**（硬编译错误，表现为该文件整体加载失败、
  一挂就是几十个测试全红，别误判成大面积回归）。

---

## 十一、明确不做（后续再说）

- 三个新功能的工具状态跨会话持久化（输出目录、过滤条件等）——沿用去重页决定：一律不做。
- 过滤的字符集白/黑名单（只保留小写+数字之类）——已用「包含/排除文本」覆盖八成诉求。
- 拆分结果打包成 zip；拆分的「最大片数」自动二分（把 20 GB 自动切成固定片数）——现有两种方式够用。
- 合并结果的哈希校验/行数校验后处理。
- 结果文件的 `.gz` 压缩输出、过滤结果的字典索引预生成。