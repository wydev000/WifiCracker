# WifiTools — C++23 模块设计文档

> 基于 `hashcat-7.1.2` 目录下的 PowerShell 脚本链，移植到 Qt Quick + C++23 架构。

---

## 1. 整体架构

```
┌─────────────────────────────────────────────────────────────┐
│                        QML / UI Layer                        │
│  (Main.qml — 设置面板 / 日志面板 / 握手包面板 / 进度区)     │
└──────────────────────────┬──────────────────────────────────┘
                           │ signals / slots (跨线程队列连接)
┌──────────────────────────▼──────────────────────────────────┐
│                    UI 数据模型层 (src/ui/)                    │
│  HandshakeListModel / WifiListModel / DictionaryListModel   │
│  LogListModel / HashcatConfigModel                          │
└──────────────────────────┬──────────────────────────────────┘
                           │ 调用（主线程）
┌──────────────────────────▼──────────────────────────────────┐
│                    Pipeline Orchestrator                     │
│  (PipelineRunner — 后台线程执行，串联以下所有模块)            │
└──┬──────┬──────┬──────┬──────┬──────┬──────┬───────┬────────┘
   │      │      │      │      │      │      │       │
   ▼      ▼      ▼      ▼      ▼      ▼      ▼       ▼
┌─────┐┌─────┐┌─────┐┌─────┐┌─────┐┌─────┐┌──────┐┌──────┐
│Con- ││Pcap ││Dict-││Hc220││Qua- ││Merge││RanAP ││Potfile│
│Vert ││Colle││ion- ││000- ││lity ││r    ││Exclu ││Export │
│er   ││ctor ││Load ││Parse││Scor ││     ││der   ││er    │
└─────┘└─────┘└─────┘└─────┘└─────┘└─────┘└──────┘└──────┘
   │                                  │
   ▼                                  ▼
┌──────────┐                   ┌──────────┐
│ Crypto   │                   │ Hc22000  │
│ Utils    │                   │ Record   │
└──────────┘                   └──────────┘

┌──────────┐
│ AppConfig│  ← 所有模块读取工作目录/工具路径（独立于业务层）
└──────────┘
```

---

## 2. 目录结构

```
WifiTools/
├── CMakeLists.txt
├── main.cpp
├── Main.qml
├── src/
│   ├── crypto/                    # 密码学原语
│   │   ├── CryptoUtils.h          # HMAC-SHA1, PRF-512
│   │   └── CryptoUtils.cpp
│   ├── model/                     # 数据模型
│   │   ├── Hc22000Record.h        # 单条 hc22000 记录
│   │   └── Hc22000Record.cpp
│   ├── parser/                    # 文件解析
│   │   ├── Hc22000Parser.h        # 读取 hc22000 → vector<Hc22000Record>
│   │   ├── Hc22000Parser.cpp
│   │   ├── PotfileParser.h        # 读取 potfile → map<essid, vector<pmk>>
│   │   └── PotfileParser.cpp
│   ├── decoder/                   # 解码
│   │   └── EssidDecoder.h         # hex ESSID → UTF-8 string (header-only)
│   ├── quality/                   # 握手质量评分
│   │   └── HandshakeQuality.h     # 评分算法 (header-only)
│   ├── merger/                    # 合并去重
│   │   └── HashMerger.h           # 按 AP MAC 去重，保留最优握手 (header-only)
│   ├── filter/                    # 过滤排除
│   │   ├── RanApExcluder.h        # 排除已跑 AP
│   │   └── RanApExcluder.cpp
│   ├── export/                    # 导出
│   │   ├── PotfileExporter.h      # PMK → hc22000 匹配导出
│   │   └── PotfileExporter.cpp
│   ├── loader/                    # 配置加载
│   │   └── DictionaryLoader.h     # 字典列表加载/保存 (header-only)
│   ├── config/                    # 应用配置
│   │   ├── AppConfig.h            # 读写 config/app_config.json
│   │   └── AppConfig.cpp
│   ├── tools/                     # 外部工具封装
│   │   ├── PcapConverter.h        # hcxpcapngtool 调用封装
│   │   ├── PcapConverter.cpp
│   │   ├── HashcatRunner.h        # hashcat 调用封装
│   │   └── HashcatRunner.cpp
│   ├── pipeline/                  # 流程编排
│   │   ├── PipelineRunner.h       # 串联所有模块（后台线程执行）
│   │   └── PipelineRunner.cpp
│   └── ui/                        # QML 数据模型（QAbstractListModel）
│       ├── HandshakeListModel.h   # 抓包文件列表
│       ├── HandshakeListModel.cpp
│       ├── WifiListModel.h        # WIFI 列表 + 破解状态 (绿色=已破解)
│       ├── WifiListModel.cpp
│       ├── DictionaryListModel.h  # 字典列表
│       ├── DictionaryListModel.cpp
│       ├── LogListModel.h         # 日志列表
│       ├── LogListModel.cpp
│       ├── HashcatConfigModel.h   # 参数面板绑定 (QObject)
│       └── HashcatConfigModel.cpp
└── tests/                       # 所有测试用例（统一放在此文件夹）
    ├── CMakeLists.txt
    ├── test_crypto.cpp
    ├── test_hc22000_parser.cpp
    ├── test_essid_decoder.cpp
    ├── test_quality.cpp
    ├── test_merger.cpp
    ├── test_potfile_parser.cpp
    ├── test_potfile_exporter.cpp
    ├── test_ranap_excluder.cpp
    ├── test_dictionary_loader.cpp
    └── test_app_config.cpp
```

---

## 3. 模块详细设计

### 3.1 `CryptoUtils` — 密码学原语

> **职责**：封装所有 WPA/WPA2 相关的密码学计算，零业务逻辑，纯函数式接口。
> **对应脚本**：`Export-CrackedToRanAP.ps1` 中的 `Get-HmacSha1`, `Get-PRF512`, `Get-PMKID`, `Test-EapolMic` 函数。

```cpp
// src/crypto/CryptoUtils.h
#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace wifitools {

class CryptoUtils {
public:
    using ByteVec = std::vector<uint8_t>;
    using Byte16  = std::array<uint8_t, 16>;
    using Byte20  = std::array<uint8_t, 20>;
    using Byte64  = std::array<uint8_t, 64>;

    /// HMAC-SHA1(key, data) → 20 字节
    static Byte20 hmacSha1(std::span<const uint8_t> key,
                           std::span<const uint8_t> data);

    /// PRF-512: 4 轮 HMAC-SHA1 拼接取前 64 字节
    /// PRF-512(PMK, label, data) = HMAC-SHA1(PMK, label||0||data||i) [i=0..3]
    static Byte64 prf512(std::span<const uint8_t> key,
                         std::span<const uint8_t> label,
                         std::span<const uint8_t> data);

    /// PMKID = HMAC-SHA1(PMK, "PMK Name" || MAC_AP || MAC_STA)[0:16]
    static Byte16 calcPmkid(std::span<const uint8_t> pmk,
                            std::span<const uint8_t> macAp,
                            std::span<const uint8_t> macSta);

    /// 用 PMK 计算 PTK（WPA2/AES），返回前 16 字节（用于 MIC 验证）
    /// PTK = PRF-512(PMK, "Pairwise key expansion", MinMax(MAC) + MinMax(Nonce))
    static Byte64 calcPtk(std::span<const uint8_t> pmk,
                          std::span<const uint8_t> macAp,
                          std::span<const uint8_t> macSta,
                          std::span<const uint8_t> nonceAp,
                          std::span<const uint8_t> nonceSta);

    /// 验证 EAPOL MIC：MIC = HMAC-SHA1(PTK[0:16], EAPOL_zeroed_mic)[0:16]
    /// 内部逻辑（与脚本 Test-EapolMic 一致）：
    ///   1. 检查 EAPOL 长度 >= 97 字节
    ///   2. 检查 keyver (EAPOL[5:6] 大端 & 0x3) == 2 (WPA2/AES)
    ///   3. 从 EAPOL[17:48] 提取 NONCE_STA
    ///   4. 计算 PTK = PRF-512(PMK, "Pairwise key expansion", MinMax(MAC)+MinMax(Nonce))
    ///   5. 清零 EAPOL[81:96] (MIC 字段)
    ///   6. 计算 MIC = HMAC-SHA1(PTK[0:16], EAPOL_zeroed)[0:16]，与 mic 比较
    static bool verifyEapolMic(std::span<const uint8_t> pmk,
                               std::span<const uint8_t> mic,
                               std::span<const uint8_t> macAp,
                               std::span<const uint8_t> macSta,
                               std::span<const uint8_t> nonceAp,
                               std::span<const uint8_t> eapol);
};

} // namespace wifitools
```

---

### 3.2 `Hc22000Record` — 数据模型

> **职责**：表示一条 hc22000 记录的所有字段，提供序列化/反序列化。
> **对应脚本**：`Convert-And-Merge.ps1` 中的 `$line -split '\*'` 和 `$fields[3]` 等字段提取。

```cpp
// src/model/Hc22000Record.h
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace wifitools {

/// hc22000 单条记录
/// 格式: WPA*<type>*<field2>*<macAp>*<macClient>*<essidHex>*<nonce>*<eapol>*<messagePair>
struct Hc22000Record {
    std::string rawLine;            // 原始行文本（保留原样，供 PotfileExporter 输出）
    uint8_t  type        = 0;       // 01=PMKID, 02=EAPOL
    std::string pmkid;              // type 01: PMKID hex
    std::string mic;                // type 02: MIC hex
    std::string macAp;              // AP MAC (hex, 无冒号)
    std::string macClient;          // Client MAC (hex, 无冒号)
    std::string essidHex;           // ESSID 的 hex 编码
    std::string nonce;              // type 02: AP Nonce hex
    std::string eapol;              // type 02: EAPOL hex
    uint32_t    messagePair = 0;    // MESSAGEPAIR 字段（按十六进制解析后存储）

    /// 从一行文本解析，失败返回 std::nullopt
    /// 注意：MESSAGEPAIR 字段按十六进制解析（与脚本一致）
    static std::optional<Hc22000Record> parse(std::string_view line);

    /// 序列化为 hc22000 行文本（优先返回 rawLine，否则按字段重建）
    std::string serialize() const;

    /// 获取纯 ESSID 文本 (hex → UTF-8)
    std::string essidText() const;
};

} // namespace wifitools
```

---

### 3.3 `Hc22000Parser` — hc22000 文件解析器

> **职责**：读取 hc22000 文件，返回结构化的记录列表。
> **对应脚本**：`Extract-CrackedToRanAP.ps1` 和 `Exclude-RanAP.ps1` 中的逐行读取 + split。

```cpp
// src/parser/Hc22000Parser.h
#pragma once
#include "src/model/Hc22000Record.h"
#include <filesystem>
#include <vector>

namespace wifitools {

class Hc22000Parser {
public:
    /// 解析单个 hc22000 文件，返回有效记录
    static std::vector<Hc22000Record> parseFile(const std::filesystem::path& file);

    /// 解析目录下所有 *.hc22000 文件（非递归，与脚本一致）
    static std::vector<Hc22000Record> parseDirectory(const std::filesystem::path& dir);

    /// 解析单行文本
    static std::optional<Hc22000Record> parseLine(std::string_view line);
};

} // namespace wifitools
```

---

### 3.4 `PotfileParser` — potfile 解析器

> **职责**：解析 hashcat potfile，提取已破解的 PMK 列表。
> **对应脚本**：`Export-CrackedToRanAP.ps1` 中读取 potfile 并按 ESSID 分组的部分。

```cpp
// src/parser/PotfileParser.h
#pragma once
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace wifitools {

/// potfile 中的一条记录: PMK + ESSID hex + 密码
/// 格式: <PMK>*<ESSID_hex>:<密码>
struct PotfileEntry {
    std::string pmk;        // 64 位 hex (256 bit)
    std::string essidHex;   // ESSID 的 hex 编码（冒号前部分）
    std::string password;   // 破解出的密码（冒号后部分）
};

class PotfileParser {
public:
    /// 解析 potfile，返回按 ESSID hex 分组的 PMK 列表
    static std::map<std::string, std::vector<std::string>>
    parseByEssid(const std::filesystem::path& potfilePath);

    /// 解析 potfile，返回所有条目
    static std::vector<PotfileEntry> parse(const std::filesystem::path& potfilePath);
};

} // namespace wifitools
```

---

### 3.5 `EssidDecoder` — ESSID 解码

> **职责**：将 hex 编码的 ESSID 解码为可读 UTF-8 字符串。
> **对应脚本**：`extract_essid.ps1` 中的 hex → bytes → UTF-8/ASCII 解码。

```cpp
// src/decoder/EssidDecoder.h
#pragma once
#include <string>

namespace wifitools {

class EssidDecoder {
public:
    /// hex 字符串 → UTF-8 ESSID（UTF-8 失败回退 ASCII）
    /// 非法输入（长度非偶数、含非 hex 字符）返回空字符串
    static std::string decode(std::string_view hexEssid);

    /// ESSID → hex 字符串（编码方向）
    static std::string encode(std::string_view essid);
};

} // namespace wifitools
```

---

### 3.6 `HandshakeQuality` — 握手质量评分

> **职责**：根据 MESSAGEPAIR 字段对握手质量评分，用于去重时选择最优握手。
> **对应脚本**：`Convert-And-Merge.ps1` 中的 `Get-HashScore` 函数。

```cpp
// src/quality/HandshakeQuality.h
#pragma once
#include "src/model/Hc22000Record.h"
#include <cstdint>

namespace wifitools {

/// 握手质量评分
struct QualityScore {
    int32_t  score   = -1;      // -1 表示无效
    bool     valid   = false;   // 是否为有效握手
    bool     isPmkid = false;   // 是否为 PMKID 类型
    uint8_t  msgPairBits = 0;   // MESSAGEPAIR 低 3 位 (消息组合)
    bool     hasLeRouter   = false;  // bit5: LE router
    bool     hasBeRouter   = false;  // bit6: BE router
    bool     hasReplayIssue = false; // bit7: replaycount 未检查
};

class HandshakeQuality {
public:
    /// 评分规则:
    ///   PMKID (type 01) → 50 分
    ///   EAPOL (type 02) 按 MESSAGEPAIR 低 3 位:
    ///     1/2/5 (authorized) → 30 分
    ///     0 (challenge)      → 0 分
    ///     3/4/6/7 (无效组合) → -1 (跳过)
    ///   bit5/6/7 各扣 10 分
    static QualityScore score(const Hc22000Record& record);

    /// 简化版：只返回分数（-1 表示无效）
    static int32_t scoreOnly(const Hc22000Record& record);
};

} // namespace wifitools
```

---

### 3.7 `HashMerger` — 合并去重

> **职责**：合并多个 hc22000 记录，按 AP MAC 去重，每个 AP 保留质量最好的握手。
> **对应脚本**：`Convert-And-Merge.ps1` 中的 `$bestByAP` 合并逻辑。

```cpp
// src/merger/HashMerger.h
#pragma once
#include "src/model/Hc22000Record.h"
#include <vector>
#include <filesystem>

namespace wifitools {

/// 合并结果统计
struct MergeResult {
    std::vector<Hc22000Record> records;    // 去重后的记录
    size_t totalInput   = 0;               // 输入总行数
    size_t invalidCount = 0;               // 无效记录数
    size_t duplicateCount = 0;             // 被去重的记录数
};

class HashMerger {
public:
    /// 合并多条记录，按 AP MAC 去重，每个 AP 保留质量最好的握手
    static MergeResult merge(std::span<const Hc22000Record> records);

    /// 合并多个文件的记录
    static MergeResult mergeFiles(std::span<const std::filesystem::path> files);

    /// 将记录写入 hc22000 文件
    static void writeHc22000(const std::filesystem::path& out,
                             std::span<const Hc22000Record> records);
};

} // namespace wifitools
```

---

### 3.8 `RanApExcluder` — 排除已跑 AP

> **职责**：读取历史 hc22000 文件中的 AP MAC，从当前列表中排除。
> **对应脚本**：`Exclude-RanAP.ps1`（整个文件）。

```cpp
// src/filter/RanApExcluder.h
#pragma once
#include "src/model/Hc22000Record.h"
#include <filesystem>
#include <vector>
#include <unordered_set>

namespace wifitools {

/// 排除结果统计
struct ExcludeResult {
    std::vector<Hc22000Record> remaining;  // 排除后的记录
    size_t excludedCount = 0;              // 被排除的记录数
};

class RanApExcluder {
public:
    /// 复合键分隔符：normalizeMac(macAp) + kApKeySep + ESSID 文本
    /// 同一 MAC 不同名字视为不同 WiFi，需分别标记
    static constexpr char kApKeySep = '\x1F';

    /// 构造复合键
    static std::string apKey(std::string_view normalizedMac, std::string_view essid);

    /// 从历史目录/文件收集所有已跑 AP 复合键（读取 *.hc22000）
    static std::unordered_set<std::string>
    collectHistoricApKeys(const std::filesystem::path& historyDir);

    /// 从记录列表中排除匹配的 AP 复合键
    static ExcludeResult exclude(std::span<const Hc22000Record> records,
                                 const std::unordered_set<std::string>& excludeKeys);

    /// 便捷方法：自动从 historyDir 收集复合键并排除
    static ExcludeResult excludeByHistory(std::span<const Hc22000Record> records,
                                          const std::filesystem::path& historyDir);
};

} // namespace wifitools
```

---

### 3.9 `PotfileExporter` — 已破解握手匹配/导出

> **职责**：根据 potfile 中的 PMK，通过密码学计算匹配 hc22000 行；按“已破解清单”5 字段格式写入 `跑过/cracked.txt`。
> **对应脚本**：`Export-CrackedToRanAP.ps1`（整个文件）。

```cpp
// src/export/PotfileExporter.h
#pragma once
#include "src/model/Hc22000Record.h"
#include <filesystem>
#include <vector>

namespace wifitools {

/// 导出结果统计
struct ExportResult {
    size_t checkedCount  = 0;   // 检查的 hc22000 行数
    size_t matchedCount  = 0;   // 匹配的行数
    size_t uniqueCount   = 0;   // 去重后的唯一行数
    std::vector<std::string> matchedLines;  // 匹配的原始行
};

class PotfileExporter {
public:
    /// 从 potfile 提取 PMK，匹配 hc22000 记录（加密学匹配，保留原实现）
    static ExportResult match(const std::filesystem::path& potfilePath,
                              std::span<const Hc22000Record> hcRecords);

    /// 匹配并附加到已破解清单（5 字段格式，按 key 去重，见 §3.17）
    static size_t appendCrackedList(const std::filesystem::path& potfilePath,
                                    std::span<const Hc22000Record> hcRecords,
                                    const std::filesystem::path& crackedTxtFile);
};

} // namespace wifitools
```

> **自动调用**：跑包收尾/cancel 时由 `PipelineRunner` 调用 `appendCrackedList`
> 把本次已破解记录合并到 `跑过/cracked.txt`（不再写 hc22000）。
> 无 UI 按钮（用户已移除「导出已破解」按钮），完全自动执行。

---

### 3.10 `DictionaryLoader` — 字典列表加载

> **职责**：从 `字典列表.txt` 读取字典路径列表，处理相对路径和注释。
> **对应脚本**：`00-hashcat_run_7.1.2.ps1` 中读取字典列表的部分。

```cpp
// src/loader/DictionaryLoader.h
#pragma once
#include <filesystem>
#include <vector>
#include <string>

namespace wifitools {

struct DictEntry {
    std::string rawLine;           // 原始行
    std::filesystem::path path;    // 解析后的绝对路径
    bool exists = false;           // 文件是否存在
};

class DictionaryLoader {
public:
    /// 从字典列表文件加载
    /// @param listFile     字典列表文件路径
    /// @param basePath     相对路径的基准目录
    /// @param盘符补全      以 \ 开头的路径自动补上 basePath 的盘符
    static std::vector<DictEntry> load(const std::filesystem::path& listFile,
                                       const std::filesystem::path& basePath);

    /// 从字符串数组直接加载（对应 -DictPaths 参数）
    /// 同样处理相对路径（以 basePath 为基准）和盘符补全（以 \ 开头）
    static std::vector<DictEntry> loadFromPaths(std::span<const std::string> paths,
                                                const std::filesystem::path& basePath);

    /// 保存字典列表到文件（UTF-8，无 BOM）
    /// @param entries  按当前顺序写入（含勾选状态，格式见下）
    /// @param listFile 目标文件路径
    /// @return 是否成功
    ///
    /// 保存格式（与源脚本兼容）：
    ///   - 普通路径：直接写路径
    ///   - 相对路径：写相对 basePath 的路径
    ///   - 未勾选的字典：行首加 `#` 注释（加载时跳过）
    static bool save(std::span<const DictEntry> entries,
                     const std::filesystem::path& listFile,
                     const std::filesystem::path& basePath);
};

} // namespace wifitools
```

---

### 3.11 `AppConfig` — 应用配置

> **职责**：读写 `config/app_config.json`，持久化工作目录、工具路径、握手包列表等 UI 状态。
> **对应脚本**：无（新增，替代脚本中的硬编码路径）。

```cpp
// src/config/AppConfig.h
#pragma once
#include <filesystem>
#include <string>
#include <vector>

namespace wifitools {

/// 应用配置（对应 config/app_config.json）
struct AppConfig {
    std::filesystem::path workDir;          // 工作目录（默认 握手包/）
    std::filesystem::path convertOutput;    // 转换合并输出（默认 握手包/HB.hc22000）
    std::filesystem::path hashcatTool;      // hashcat.exe 路径
    std::filesystem::path hcxTool;          // hcxpcapngtool.exe 路径
    std::filesystem::path dictListFile;     // 字典列表文件（默认 工作目录/字典列表.txt）
    std::filesystem::path potfilePath;      // hashcat.potfile 路径
    std::filesystem::path historyDir;       // 跑过的/ 目录
    std::filesystem::path outFile;          // 破解结果输出（默认 工作目录/password.txt）

    bool filterSkipped = false;              // WIFI 列表「过滤跑过的」开关（持久化）
    bool autoAppendRan = false;               // 跑包结束自动追加已破解 AP 到 跑过文件
    bool autoExportCracked = true;           // 跑包结束自动导出已破解 AP 到 已破解文件
    QVariantMap hashcatParams;               // 参数面板 hashcat 参数快照（持久化 + 运行注入）

    /// 从 JSON 文件加载；文件不存在时返回默认值
    static AppConfig load(const std::filesystem::path& jsonFile);

    /// 保存到 JSON 文件（UTF-8，无 BOM）
    bool save(const std::filesystem::path& jsonFile) const;

    /// 用默认值填充（工作目录 = 程序所在目录/握手包）
    static AppConfig defaults();
};

} // namespace wifitools
```

---

### 3.12 `PcapConverter` — pcap 转换封装

> **职责**：封装 hcxpcapngtool 调用，将 pcap/pcapng/cap 转为 hc22000。
> **对应脚本**：`Convert-And-Merge.ps1` 中调用 hcxpcapngtool 的部分。

```cpp
// src/tools/PcapConverter.h
#pragma once
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace wifitools {

/// 单个文件的转换结果
struct ConvertResult {
    std::filesystem::path inputFile;
    bool success = false;
    int exitCode = -1;                    // 工具进程退出码（-1 表示未启动/超时，0 且 records 为空表示无握手包）
    std::string message;                  // 成功/失败信息
    size_t pairsWritten = 0;              // EAPOL pairs 数量
    std::vector<Hc22000Record> records;   // 解析出的握手记录（直接进 WIFI 列表模型）
};

/// 转换进度回调
using ConvertProgressCallback = std::function<void(const ConvertResult&)>;

class PcapConverter {
public:
    /// 设置 hcxpcapngtool 可执行文件路径
    static void setToolPath(const std::filesystem::path& toolPath);
    static std::filesystem::path toolPath();

    /// 转换单个 pcap/pcapng/cap 文件为 hc22000 记录
    /// 内部先删除旧输出文件再转换（避免 hcxpcapngtool -o 追加导致重复）
    /// @param output 中间 .hc22000 文件（工作目录/.converted/ 下，合并后清理）
    /// @return 转换结果（含解析出的握手记录）
    static ConvertResult convert(const std::filesystem::path& input,
                                 const std::filesystem::path& output);

    /// 批量转换多个抓包文件
    /// @param inputs    抓包文件列表（来自 HandshakeListModel）
    /// @param outputDir 中间 .hc22000 输出目录（默认 工作目录/.converted/，
    ///                  由 PipelineRunner 创建，合并完成后清理）
    /// @param progress  每完成一个文件回调一次
    static std::vector<ConvertResult>
    convertFiles(const std::vector<std::filesystem::path>& inputs,
                 const std::filesystem::path& outputDir,
                 ConvertProgressCallback progress = nullptr);

    /// 收集目录下的 pcap/pcapng/cap 文件
    static std::vector<std::filesystem::path>
    scanPcapFiles(const std::filesystem::path& dir);
};

} // namespace wifitools
```

> **中间文件约定**：`convertFiles` 输出的中间 `.hc22000` 文件放在
> `工作目录/.converted/` 子目录（每个输入包一个同名 `.hc22000`），
> 合并完成后由 `PipelineRunner` 清理该目录。
> **转换结果直接进模型**：`ConvertResult::records` 解析出的握手记录
> 直接添加到 `WifiListModel` 显示，不写中间文件（对应 UI 设计 §3.1）。

---

### 3.13 `HashcatRunner` — hashcat 执行封装

> **职责**：封装 hashcat 调用，支持跑包、--show、--left 等命令。
> **对应脚本**：`00-hashcat_run_7.1.2.ps1` 中调用 hashcat 的部分。

```cpp
// src/tools/HashcatRunner.h
#pragma once
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace wifitools {

/// hashcat 运行参数（对应 UI 参数面板，全部字段）
struct HashcatConfig {
    int     mode        = 0;          // -m 0 = 自动识别（见 detectMode）
    int     attackMode  = 0;          // -a 0=字典 / 3=掩码 / 6=混合字典+掩码 / 7=混合掩码+字典
    int     workload    = 4;          // -w 4
    std::string devices = "1,2,3";    // -D 1,2,3 (设备类型)
    std::string deviceIds = "";       // -d 具体设备编号（空=不传）
    int     blockSize   = 1024;       // -c 1024
    bool    force       = true;       // --force
    bool    status      = true;       // --status
    int     statusTimer = 10;         // --status-timer 10（秒）
    std::vector<std::string> rules;   // -r 规则文件（可多个）
    std::string mask;                 // -a 3 时的掩码，如 ?d?d?d?d?d?d?d?d
    std::string session;              // --session 会话名（空=不传）
    bool    restore     = false;      // --restore 恢复会话
    std::string extraArgs;            // 额外参数（原样追加到命令行）
};

/// hashcat 输出回调（实时日志）
using HashcatLogCallback = std::function<void(const std::string& line)>;

class HashcatRunner {
public:
    /// 设置 hashcat 可执行文件路径
    static void setToolPath(const std::filesystem::path& toolPath);
    static std::filesystem::path toolPath();

    /// 根据文件扩展名自动识别哈希文件类型，返回对应的 hashcat mode：
    ///   .hc22000 → 22000 (WPA-PBKDF2-PMKID+EAPOL)
    ///   .hccapx  → 2500  (WPA-EAPOL-PBKDF2)
    ///   其他     → 0     (无法识别，需用户手动指定)
    static int detectMode(const std::filesystem::path& hashFile);

    /// 运行 hashcat 字典攻击
    /// @param config.mode 为 0 时自动调用 detectMode 识别
    /// @param cancelFlag  非空时，每行输出检查一次；置 true 则终止进程
    /// @return exit code
    static int runCrack(const HashcatConfig& config,
                        const std::filesystem::path& hashFile,
                        const std::filesystem::path& dictFile,
                        const std::filesystem::path& outFile,
                        HashcatLogCallback log = nullptr,
                        std::atomic<bool>* cancelFlag = nullptr);

    /// 获取已破解的条目 (hashcat --show)
    /// @param mode 0=自动识别
    static std::vector<std::string> showCracked(const std::filesystem::path& hashFile,
                                                int mode = 0);

    /// 获取未破解的握手 (hashcat --left)
    /// @param mode 0=自动识别
    static std::vector<std::string> showLeft(const std::filesystem::path& hashFile,
                                             int mode = 0);

    /// 检查 hashcat.exe 是否存在
    static bool isAvailable();
};

} // namespace wifitools
```

---

### 3.14 `PipelineRunner` — 流程编排器

> **职责**：串联所有模块，驱动完整的跑包工作流。是唯一的"胶水"层。
> **对应脚本**：`00-hashcat_run_7.1.2.ps1`（整个主流程）。
>
> **执行模型**：`PipelineRunner` 在**后台线程**（`QThread`）中执行，
> 通过 Qt 信号（队列连接）把进度/日志/结果发回主线程，UI 永不阻塞。
> 详见 §6.1 异步执行模型。

```cpp
// src/pipeline/PipelineRunner.h
#pragma once
#include <filesystem>
#include <functional>
#include <string>
#include <vector>
#include <atomic>

namespace wifitools {

/// 管线配置
struct PipelineConfig {
    std::filesystem::path workDir;           // 工作目录（默认 握手包/）
    std::filesystem::path mergedHashFile;    // 合并输出（默认 工作目录/HB.hc22000）
    std::vector<std::filesystem::path> inputFiles; // 抓包文件列表（来自 HandshakeListModel）
    std::vector<std::filesystem::path> dictPaths;  // 勾选的字典路径
    std::filesystem::path hashcatToolPath;   // hashcat.exe 路径
    std::filesystem::path hcxToolPath;       // hcxpcapngtool.exe 路径
    std::filesystem::path historyDir;        // 跑过的/ 目录
    std::filesystem::path potfilePath;       // hashcat.potfile 路径
    std::filesystem::path outFile;           // 破解结果输出文件（默认 工作目录/password.txt）
    QVariantMap hashcatParams;               // 参数面板 hashcat 参数（无则用默认）
};

/// 管线阶段枚举
enum class PipelineStage {
    Idle,
    ConvertingPcap,     // 阶段1: 转换 pcap → hc22000 记录
    MergingHashes,      // 阶段2: 合并去重 → HB.hc22000
    ExcludingRanAp,     // 阶段3: 排除已跑 AP
    LoadingDictionaries,// 阶段4: 加载字典
    Cracking,           // 阶段5: 跑包
    Done,
    Error
};

/// 单条破解结果（跑包过程中实时更新 WIFI 列表状态）
struct CrackResult {
    std::string macAp;      // AP MAC（hex，无冒号）
    std::string essid;      // ESSID 文本（UTF-8）
    std::string password;   // 破解密码
};

/// 管线进度回调
using PipelineProgressCallback = std::function<void(PipelineStage stage, const std::string& msg)>;

class PipelineRunner : public QObject {
    Q_OBJECT
public:
    /// 设置配置
    void setConfig(const PipelineConfig& config);

    /// 设置进度回调（内部转发到信号）
    void setProgressCallback(PipelineProgressCallback cb);

    /// 异步启动完整管线（后台线程执行，立即返回）
    /// 流程：转换 → 合并 → 排除 → 跑包 → 自动导出已破解到 跑过的/
    /// 完成/失败通过 finished(int exitCode) / errorOccurred(QString) 信号通知
    void start();

    /// 异步执行转换+合并+排除（不跑包）
    /// 拖拽/添加握手包后自动调用（UI 无独立按钮）：
    /// 转换结果直接进 WifiListModel，合并写入 HB.hc22000
    void startConvertMerge();

    /// 取消正在运行的管线（置 cancelFlag，各阶段检查后终止）
    void cancel();

    /// 获取当前阶段（线程安全）
    PipelineStage currentStage() const;

    /// 获取已破解结果（跑包过程中实时更新 WIFI 列表状态）
    const std::vector<CrackResult>& crackedResults() const;

signals:
    /// 阶段/进度变化（主线程接收）
    void progressChanged(PipelineStage stage, const QString& msg);
    /// 日志行（主线程接收）
    void logMessage(const QString& line);
    /// 管线完成（exitCode 0=成功）
    void finished(int exitCode);
    /// 管线出错
    void errorOccurred(const QString& message);

private:
    std::atomic<bool> m_cancel{false};
    std::atomic<PipelineStage> m_stage{PipelineStage::Idle};
    std::vector<CrackResult> m_cracked;
    QThread m_workerThread;   // 后台执行线程
};

} // namespace wifitools
```

> **取消机制**：
> - `cancel()` 置 `m_cancel = true`，各阶段在关键点检查：
>   - 转换阶段：`PcapConverter` 每完成一个文件检查，终止剩余转换
>   - 跑包阶段：`HashcatRunner::runCrack` 通过 `cancelFlag` 终止 hashcat 进程
>     （`QProcess::kill()`），已写入 `password.txt` 的破解结果保留
> - 取消后 `currentStage()` 回到 `Idle`，`finished(1)` 发出
> - UI 收到 `finished` 后恢复按钮可用状态

> **转换结果直接进模型**：转换阶段每完成一个文件，`ConvertResult::records`
> 通过信号发回主线程，`WifiListModel` 直接添加显示（不写中间文件）。
> 合并阶段把全部记录合并去重后写入 `HB.hc22000`（供 hashcat 使用）。

---

### 3.15 `CrackedListParser` — 已破解清单 5 字段格式（v0.2 新增）

> **背景（设计决策 2026-09-22）**：应用累计破解记录从 hc22000 9 字段改为
> hashcat `-o` password.txt 同款 **5 字段格式**，文件 `跑过的/cracked.txt`。
> 该文件是唯一持久真相源（自带 MAC + ESSID + 密码），供绿标过滤、已破解视图、
> 密码展示、下次排重共用。

**行格式（5 个冒号字段）：**
```
<field1>:<apmac12hex>:<stamac12hex>:<essid>:<password>
```
- `field1` = hc22000 记录的 PMKID/MIC（逐字符一致，可定位记录，非 hashcat 行 ID）。
- `essid` 可打印 ASCII **且不含 ':'** 写文本，否则 `$HEX[<小写hex>]`（与非 ASCII 原始字节一致；SSID 合法但含 0x3A 时强制 `$HEX`，保证第 4 字段不含 ':'）。
- 去重键 = `normalizeMac(apmac) + '\x1F' + essidText($HEX 已解码)`，与 `RanApExcluder::apKey` 相同。

**API：**
```cpp
// src/parser/CrackedListParser.h
namespace wifitools {
struct CrackedEntry {
    std::string hashField;   // field1 = mic/pmkid
    std::string macAp;       // 12 hex 小写
    std::string macClient;
    std::string essidRaw;    // 原样（可含 $HEX[...]）
    std::string password;
    std::string rawLine;     // 原始整行
};

class CrackedListParser {
public:
    static std::optional<CrackedEntry> parse(std::string_view line);
    static std::vector<CrackedEntry> parseFile(const std::filesystem::path& path);
    static std::string essidText(const CrackedEntry& e);  // 解码 $HEX
    static std::string apKey(const CrackedEntry& e);      // 去重/过滤键
    static std::string serialize(const CrackedEntry& e);  // 重新拼 5 字段行
    static CrackedEntry fromHcRecord(const Hc22000Record& r,
                                     const std::string& password); // 9 字段记录转 5 字段
    static std::optional<CrackedEntry> parseHcLine(std::string_view line); // WPA* 开头走 Hc22000Record
};
}
```

**读写方：**
- 写：`PipelineRunner` 收尾/cancel 时 `PotfileExporter::appendCrackedList`（经 match 定位）按 key 去重合并附加；实时路径轮询 outfile（password.txt 5 字段直解析按 key 去重）。
- 读：`RanApListModel`（已破解视图）、`RanApExcluder::collectHistoricApKeys`（过滤/绿标）、`WifiListModel`/`PipelineRunner::emitCrackedRecords`（绿标 + 密码回填）。
- 拖拽：已破解卡片接受 `password.txt`（直解析）与 potfile（对「已跑过」记录加密学匹配）；**拒绝 `.hc22000`**。

### 3.16 字典工具层（`src/dict/`，2026-10-03 新增）

> **与跑包完全解耦**：不碰 `PipelineRunner` / `HashcatRunner`，不复用跑包页的
> `DictionaryListModel` 实例、不共享任何配置项。仅复用通用底座（`PathUtils`、
> `DictionaryListModel` 这个类、`LogListModel`）。QML 门面 `DictToolRunner`
> 与 `PipelineRunner` 同构（后台线程 + 信号），但独立实现。

**模块职责：**

| 模块 | 文件 | 职责 |
|------|------|------|
| `DictLineReader` | `src/dict/DictLineReader.h/.cpp` | 流式二进制行读取器（后续过滤/合并/拆分复用）：`ifstream` 二进制 + 1 MiB 块缓冲，`\r\n`/`\r`/`\n` 统一识别为分隔符（行尾 `\r` 剥离）；空行产出空 view；行可含 `\0`；末行无换行照常产出；**BOM 不特殊处理**（文件首字节若为 UTF-8 BOM，其三字节会成为首行内容的一部分参与去重判定） |
| `LineHasher` | `src/dict/LineHasher.h` | 128 位行指纹 = 两个独立种子的 FNV1a64（种子分别为标准偏移基数与黄金比例常数）经最终混合后的拼接，无外部依赖；哈希键 = 规范化后的行字节（`DictLineReader` 已统一剥离行尾 `\r` → 可选去首尾 ASCII 空白 → 可选 ASCII 转小写）；`{0,0}` 保留为空槽，`hashLine` 保证永不产出它；**无明文二次校验**，128 位碰撞概率 ~1e-21（1e8 行规模），误判即误删，属已知设计取舍 |
| `FingerprintSet` | `src/dict/FingerprintSet.h` | 开放寻址指纹集合：槽位 16 B，`reserve` 按 `nextPowerOfTwo(max(16, count*2))`，负载上限 0.7；超 `hardCapBytes` 时 `insert` 返回失败 |
| `ExternalSorter` | `src/dict/ExternalSorter.h` | 模板定长记录「内存分块排序 + 溢写 + K 路归并」：每路 run 1 MiB 读缓冲，`priority_queue` K 路归并；run 数 > 32 时多趟归并（每趟 32→1），句柄数有界；零溢写快速路径（全装下则无临时文件）；`merge(sink)` 逐条回调（参数名避开 Qt `emit` 宏） |
| `DedupEngine` | `src/dict/DedupEngine.h/.cpp` | 去重核心业务（纯 C++，无事件循环依赖）：`expand` / `outputPathFor` / `estimate` / `resolveStrategy` / `defaultMemoryBudget` / `run`（底层展开与原子写已搬到 `dictio::`，本文件只剩去重语义） |
| `DictTypes` | `src/dict/DictTypes.h` | 四个引擎共用纯数据类型：`WriteTarget` / `SourceFile` / `FileResult` / `Estimate`（`Strategy` 随 `Estimate` 成员一并搬入，语义仍属去重）；`DedupEngine.h` 改为 include 本文件，现有调用零修改 |
| `DictIo` | `src/dict/DictIo.h/.cpp`（命名空间 `dictio`） | 四个引擎共用 IO 原语：`expand`（目录展开与去重、相对路径字典序）/ `outputPathFor` / `allocateOutputPaths`（同名加 ` (2)` 并记警告）/ `writeAtomically`（`.part` + 原子重命名，失败自删并回中文原因）/ `removePart`；`cancelledOf` / `reportProgress` 归一化可空回调 |
| `DictText` | `src/dict/DictText.h`（`dicttext`，header-only 纯函数） | 过滤行内容检查：`inspectLine` 单遍给出字符数 + 是否含汉字 + 是否遇非法序列；`isCjkCodePoint` 覆盖扩展 A / 常用区 / 兼容 / 扩展 B 片段，中文标点与全半角符号不算汉字；非法序列按 1 字节计 1 字符、不抛异常不丢行 |
| `DictFilter` | `src/dict/DictFilter.h/.cpp` | 过滤引擎（单遍流式，内存 O(1）：`pass` 按长度 → 汉字 → 排除文本 → 包含文本判定（含/排除同时命中以排除为准）；`estimate` 按每文件 1 MiB 抽样算通过率；`run` 按字节口径报进度；`validate` 拦输出目录空与 `min > max` |
| `DictMerge` | `src/dict/DictMerge.h/.cpp` | 合并引擎（单遍流式）：按处理顺序原样拼接成 1 个文件，不去重不重排、保留空行；只写输出目录；`validate` 拦输出目录空与非法合并文件名 |
| `DictSplit` | `src/dict/DictSplit.h/.cpp` | 拆分引擎（内存 O(1)，同时只开一个输出句柄）：`ByCount` 两遍（先统计行数，均分片长、片数可能少于填写份数）、`BySize` 单遍（按行边界切、超长行独占一片并记警告）；`partNames` 按 `<stem>_partNNN<ext>` 命名（≥1000 片自动加宽）；预计 >10000 片警告、>50000 片拒绝；只写输出目录 |
| `DictToolRunner` | `src/dict/DictToolRunner.h/.cpp` | QML 门面（`QML_ELEMENT`）：`DedupRequest` / `FilterRequest` / `MergeRequest` / `SplitRequest` 的 `fromVariantMap/toOptions` 参数翻译，`startDedupFromMap` / `startFilterFromMap` / `startMergeFromMap` / `startSplitFromMap` / `cancel`，`requestEstimate` 按 `tool` 键分派三条文案，`std::thread` 后台执行，信号 `finished/resultsReady/logLine/progressChanged/estimateReady` |

**两种模式算法（共用同一套记录布局与同一段归并/写出代码，只差 `role` 赋值与删除项判定）：**

- **多文件去重**：按 `KeepPolicy` 对文件 `stable_sort`（键=文件大小）→ **处理顺序**；内存路径用全局 `FingerprintSet seen` 按处理顺序流式掃，命中即丢；磁盘路径记录 `RecKey{fp(16B), role(4B: 目标=1), fileIdx(4B), seq(8B)}` 32 B 定长，比较器 `(hi, lo, role, fileIdx, seq)`，每组首元素 = `(最小 fileIdx, 最小 seq)` = **归属行**，组内其余产出 `RecDel{fileIdx, seq}` 再按 `(fileIdx, seq)` 全局有序输出。
- **参考去重**：参考文件记 `role=0`、目标记 1；归并时每指纹组首元素 role==0 ⇒ 组内**全部目标记录**都是删除项，否则整组保留。参考集自身不输出。

**去重 / 过滤 / 合并 / 拆分与保序语义（硬约定）：**

- **行顺序绝不修改**：任一结果文件的内容是其源文件的**子序列**（只做删除、不重排）；去重合并文件 = 各结果文件按「处理顺序」的顺序拼接；过滤与合并的输出行序同样是源行序的子序列或拼接；拆分各片拼回即源行序。外排路径与内存路径产出逐字节一致。
- 去重的重复判定是**字节级精确相等**；一个密码在任务集合里最多出现一次，**文件内部的重复行也会被剔除**（过滤与合并不去重，重复行原样保留）。
- 输入 `\r\n`/`\r`/`\n` 统一识别，**四个功能输出统一 `\n`**，末尾补换行；0 行结果照常生成 0 字节文件（拆分空文件生成 1 个 0 字节分片）。
- ⚠️ 已知行为：CRLF 源会被转成 LF（四个功能一致），属文档化行为、不当 bug。
- **原文件默认不动**：默认写到输出目录（未合并时保留与源相同的结构与名字；同名相对路径冲突时后者加 ` (2)` 前缀并记警告）；只有显式勾选「覆盖原文件」才原地替换，且走 `<目标>.part` + 原子重命名（`std::filesystem::rename`，目标已存在时先删后搬；Windows 下等效 `MoveFileExW(MOVEFILE_REPLACE_EXISTING)` 语义），取消/失败绝不留半截源文件、无 `.part` 残留；`InPlace` 时 `.part` 建在**源同目录**（保证同卷原子替换），且进入写出前先关闭全部读句柄（Windows 重命名要求）。
- **覆盖 × 合并互斥**：引擎收到该组合时合并字段强制 false（UI 侧同时置灰并自动取消）。
- **内存不足 ≠ 取消**：内存路径 `FingerprintSet` 触顶（`overflowed()`）时中止并报"内存不足，已达内存预算上限，请改用磁盘排序去重"（`ok=false` 且 `cancelled=false`），与用户取消（`cancelled=true`）严格区分；磁盘路径 `ExternalSorter::push/finish/merge` 的失败同样先查取消再报"磁盘排序失败[:原因]"（`ExternalSorter::error()` 透出"无法写入/读取排序临时文件"）。
- **合并文件名净化**：`PathUtils::isSafeFileName` 只允许纯文件名（禁 `/ \ :` 与 `..`），`DictToolRunner::startDedup` 与 `DedupEngine::run` 双入口校验，非法名分别以"合并文件名非法"拒绝（入口返回错误串 / `report.error`）。

**内存自适应选型：**

- `defaultMemoryBudget()` 按系统物理内存（`GlobalMemoryStatusEx`）钳制在 `[256MiB, 8GiB]`；`estimate()` 按每文件 1 MiB 采样（最多 20 个文件）估算行数与内存占用；`resolveStrategy(Auto, est)` 在预算内选内存路径，否则选磁盘路径；手动强制内存超限则中止并提示改用磁盘排序。

---

## 4. 模块依赖关系图

```
PipelineRunner
├── PcapConverter        (调用外部 hcxpcapngtool)
├── HashMerger           (合并去重)
│   └── HandshakeQuality (评分)
│       └── Hc22000Record (数据模型)
├── RanApExcluder        (排除已跑 AP)
│   └── Hc22000Parser    (读取历史文件)
├── DictionaryLoader     (加载字典)
├── HashcatRunner        (调用外部 hashcat)
└── PotfileExporter      (匹配已破解)
    ├── PotfileParser    (读取 potfile)
    ├── Hc22000Parser    (读取 hc22000)
    └── CryptoUtils      (密码学计算)

Hc22000Record
├── EssidDecoder         (ESSID hex 解码)
└── Hc22000Parser        (解析文件)

UI 模型层 (src/ui/)
├── HandshakeListModel   → PcapConverter (转换状态) + AppConfig (持久化)
├── WifiListModel        → Hc22000Parser + EssidDecoder (解析握手记录) + PipelineRunner (破解状态)
├── DictionaryListModel  → DictionaryLoader (加载/保存)
├── LogListModel         → PipelineRunner (日志信号)
└── HashcatConfigModel   → HashcatRunner (参数) + AppConfig (持久化)

AppConfig (src/config/)  ← 被 PipelineRunner / UI 模型层读取（无反向依赖）
```

### 依赖规则（高内聚低耦合）

| 规则 | 说明 |
|------|------|
| **底层无上层依赖** | `CryptoUtils`, `Hc22000Record`, `EssidDecoder`, `HandshakeQuality` 不依赖任何业务模块 |
| **单向依赖** | 上层模块只依赖下层，不允许循环依赖 |
| **接口隔离** | `PipelineRunner` 通过配置 struct 和回调与各模块交互，不直接持有状态 |
| **可独立测试** | 每个模块都有明确的输入/输出，可单独编写单元测试 |
| **外部工具隔离** | `PcapConverter` 和 `HashcatRunner` 是唯一与外部 exe 交互的模块 |
| **UI 模型薄封装** | `src/ui/` 只做 QML 适配（QAbstractListModel），业务逻辑全部在底层模块 |
| **配置单向依赖** | `AppConfig` 不依赖任何业务模块，业务模块可读取它 |

---

## 5. 数据流图

```
抓包文件列表 (HandshakeListModel，拖拽/添加)
        │
        ▼
  ┌─────────────┐
  │ PcapConverter│  hcxpcapngtool（先删旧文件再转换）
  └──────┬──────┘
         │ ConvertResult::records（解析出的握手记录）
         ├───────────────────────────────► WifiListModel（直接显示，不写中间文件）
         ▼
  ┌─────────────┐
  │ HashMerger   │  按 AP MAC 去重，每个 AP 保留最优握手
  └──────┬──────┘
         │ 写入 HB.hc22000（供 hashcat 使用）
         ▼
  ┌─────────────┐
  │RanApExcluder │  从 跑过的/ 目录排除历史 AP
  └──────┬──────┘
         │
         ▼
  ┌─────────────┐
  │DictionaryLoad│  加载字典路径列表
  └──────┬──────┘
         │
         ▼
  ┌─────────────┐
  │HashcatRunner │  自动识别 mode（detectMode），逐字典跑包
  └──────┬──────┘
         │ hashcat 输出（进度/速度/已破解）
         ├───────────────────────────────► WifiListModel（实时更新破解状态，绿色）
         │ hashcat.potfile 更新
         ▼
  ┌─────────────┐
  │PotfileExporter│  自动导出已破解握手到 跑过的/（供下次排除，无 UI 按钮）
  └──────┬──────┘
         │ 写入 跑过的/cracked.txt（5 字段合并附加）
         ▼
     完成（结果在 password.txt，可点按钮打开位置）
```

> **自动导出说明**：跑包完成后，`PipelineRunner` 自动调用 `PotfileExporter`
> 把本次已破解记录按 5 字段清单格式合并附加到 `跑过的/cracked.txt`
> （不再写 hc22000 格式），供下次 `RanApExcluder` 排除历史 AP 使用。
> 此步骤无 UI 按钮（用户已移除「导出已破解」按钮），完全自动执行。

---

## 6. QML 暴露接口

通过 `Q_OBJECT` 暴露给 QML 的类：

| C++ 类 | QML 名 | 职责 |
|--------|--------|------|
| `PipelineRunner` | `PipelineRunner` | 配置管线、异步执行、进度/日志/破解状态信号 |
| `HandshakeListModel` | `HandshakeListModel` | 抓包文件列表（添加/拖拽/勾选/状态） |
| `WifiListModel` | `WifiListModel` | WIFI 列表（ESSID + 破解状态，绿色=已破解） |
| `DictionaryListModel` | `DictionaryListModel` | 字典列表（添加/勾选/排序/持久化） |
| `LogListModel` | `LogListModel` | 日志列表（分级着色） |
| `HashcatConfigModel` | `HashcatConfig` | 参数面板绑定（mode/attack/workload/...） |
| `AppConfig` | `AppConfig` | 工作目录/工具路径配置（读写 JSON） |

```qml
// QML 中的使用方式
PipelineRunner {
    id: runner
    onProgressChanged: (stage, msg) => { /* 更新 UI */ }
    onFinished: (code) => { /* 恢复按钮 */ }
}

// 用户点击"开始跑包"（异步，不阻塞 UI）
runner.config = { inputFiles: [...], dictPaths: [...], ... }
runner.start()
```

---

### 6.1 异步执行模型（重要）

> UI 线程（主线程）绝不能阻塞。所有耗时操作在后台线程执行。

```
主线程 (QML)                    后台线程 (PipelineRunner)
─────────────                  ─────────────────────────
runner.start()  ──────────────▶ 执行转换 (PcapConverter)
                                    │ 每完成一个文件
   ◀── progressChanged(stage,msg) ──┘ (队列连接)
                                    │
                                    ▼
                              执行合并 (HashMerger)
   ◀── progressChanged ────────────┘
                                    │
                                    ▼
                              执行跑包 (HashcatRunner)
   ◀── logMessage(line) ────────────┘ (hashcat 实时输出)
   ◀── progressChanged ────────────┘
                                    │
                                    ▼
                              自动导出已破解 (PotfileExporter)
                                    │
                                    ▼
   ◀── finished(exitCode) ──────────┘
```

**实现要点：**
- `PipelineRunner` 内部持有 `QThread`，`start()` 用 `QtConcurrent::run` 或
  `QThreadPool` 启动后台任务
- 所有信号用**队列连接**（`Qt::QueuedConnection`）发回主线程，UI 更新安全
- `PcapConverter` / `HashcatRunner` 的进度回调在后台线程调用，
  由 `PipelineRunner` 转发为 Qt 信号
- 取消：`cancel()` 置 `std::atomic<bool>`，后台线程在关键点检查并终止
- 破解状态获取：`crackedResults()` 在 `finished` 信号后调用（内存已同步），
  由 `WifiListModel` 更新各 AP 的破解状态（绿色显示）
- 自动导出：跑包完成后、`finished` 信号发出前，自动调用 `PotfileExporter`
  导出已破解握手到 `跑过的/`（供下次排除，无 UI 按钮）

---

## 7. 复用的外部工具

| 工具 | 路径 | 调用方式 |
|------|------|---------|
| `hcxpcapngtool.exe` | `tools/MSYS2/hcxtools/` | QProcess: `hcxpcapngtool -o output.hc22000 input.pcapng` |
| `hashcat.exe` | `tools/hashcat/` | QProcess: `hashcat -m 22000 --status -a 0 -w 4 -D 1,2,3 -c 1024 -o out hashfile dict` |

---

## 7.1 编码约定（重要）

> 源脚本中通过 `SetConsoleOutputCP(936)` / `SetConsoleOutputCP(65001)` 切换控制台代码页，
> 是因为脚本在**终端**中运行。C++ 实现中不再依赖终端，**统一使用 UTF-8**。

| 场景 | 编码 | 说明 |
|------|------|------|
| **hc22000 文件读写** | UTF-8（无 BOM） | `Hc22000Parser` / `HashMerger::writeHc22000` 统一使用 UTF-8 |
| **potfile 读写** | UTF-8（无 BOM） | `PotfileParser` / `PotfileExporter` 统一使用 UTF-8 |
| **字典列表文件** | UTF-8（无 BOM） | `DictionaryLoader` 读取 `字典列表.txt` |
| **hashcat 子进程输出** | UTF-8 | `HashcatRunner` 通过 `QProcess` 读取输出，统一按 UTF-8 解码 |
| **ESSID hex 解码** | hex → UTF-8 | `EssidDecoder` 输出 UTF-8，非法输入返回空字符串 |
| **日志面板显示** | UTF-8 | QML 日志面板统一 UTF-8 |
| **UI 内部字符串** | UTF-8 | 所有 C++/QML 字符串统一 UTF-8 |
| **app_config.json** | UTF-8（无 BOM） | `AppConfig` 读写统一 UTF-8 |

**实现要点：**
- 所有文件读写使用 `QTextStream` 显式指定 UTF-8（`QTextStream::setEncoding(QStringConverter::Utf8)`），不依赖系统默认编码
- hashcat 子进程输出通过 `QProcess` 读取，统一按 UTF-8 解码（hashcat 7.x 输出本身是 UTF-8）
- **不提供 GBK 回退**：统一 UTF-8，避免编码混乱（hashcat 7.x 输出已是 UTF-8）

---

## 8. C++23 特性使用计划

| 特性 | 使用场景 |
|------|---------|
| `std::span` | 所有接收字节数组的函数参数 |
| `std::expected` / `std::optional` | 错误处理（解析失败、文件不存在等） |
| `std::format` | 日志和错误消息格式化 |
| `std::ranges` | 记录过滤、转换管道 |
| `std::filesystem` | 文件路径操作 |
| `std::string_view` | 零拷贝文本解析 |
| `consteval` / `constexpr` | 常量表达式（如 "PMK Name" 字符串字面量） |

---

## 9. 开发顺序建议

```
Phase 1 — 基础层（无依赖）
  ✅ CryptoUtils      — 密码学原语
  ✅ Hc22000Record     — 数据模型
  ✅ EssidDecoder      — ESSID 解码
  ✅ HandshakeQuality  — 质量评分

Phase 2 — 解析/合并层（依赖 Phase 1）
  ✅ Hc22000Parser     — 文件解析
  ✅ PotfileParser     — potfile 解析
  ✅ HashMerger        — 合并去重
  ✅ DictionaryLoader  — 字典加载/保存

Phase 3 — 过滤/导出层（依赖 Phase 2）
  ✅ RanApExcluder     — 排除已跑 AP
  ✅ PotfileExporter   — 已破解导出

Phase 4 — 外部工具层
  ✅ PcapConverter     — pcap 转换
  ✅ HashcatRunner     — hashcat 执行

Phase 5 — 配置 + 编排
  ✅ AppConfig         — 应用配置读写
  ✅ PipelineRunner    — 流程编排（后台线程 + 信号）

Phase 6 — UI 模型层 + QML 界面
  ✅ HandshakeListModel / WifiListModel / DictionaryListModel
  ✅ LogListModel / HashcatConfigModel
  ✅ QML 界面          — 前端
```

---

## 10. 源脚本 → C++ 模块映射表

| 源脚本 | 涉及函数/逻辑 | C++ 模块 |
|--------|---------------|----------|
| `Convert-And-Merge.ps1` | `Get-HashScore()` | `HandshakeQuality` |
| `Convert-And-Merge.ps1` | `$bestByAP` 合并逻辑 | `HashMerger` |
| `Convert-And-Merge.ps1` | hcxpcapngtool 调用 | `PcapConverter` |
| `Exclude-RanAP.ps1` | AP MAC 收集 + 过滤 | `RanApExcluder` |
| `Export-CrackedToRanAP.ps1` | `Get-HmacSha1()` | `CryptoUtils` |
| `Export-CrackedToRanAP.ps1` | `Get-PRF512()` | `CryptoUtils` |
| `Export-CrackedToRanAP.ps1` | `Get-PMKID()` | `CryptoUtils` |
| `Export-CrackedToRanAP.ps1` | `Test-EapolMic()` | `CryptoUtils` + `PotfileExporter` |
| `Export-CrackedToRanAP.ps1` | potfile 解析 | `PotfileParser` |
| `extract_essid.ps1` | hex → UTF-8 解码 | `EssidDecoder` |
| `00-hashcat_run_7.1.2.ps1` | 主流程编排 | `PipelineRunner` |
| `00-hashcat_run_7.1.2.ps1` | 字典列表读取 | `DictionaryLoader` |
| `00-hashcat_run_7.1.2.ps1` | hashcat 调用 | `HashcatRunner` |
| `00-hashcat_run_7.1.2.ps1` | mode 选择（22000/2500） | `HashcatRunner::detectMode`（按扩展名识别，替代脚本的 hccapx 回退） |
| `00-hashcat_run_7.1.2.ps1` | 控制台编码切换（936/65001） | 不再需要（UI 直接显示，统一 UTF-8，见 §7.1 编码约定） |
| `字典列表.txt` | 字典路径配置 | `DictionaryLoader` |
| 脚本硬编码路径（握手包/、tools/） | 工作目录/工具路径 | `AppConfig`（config/app_config.json） |
| `extract_essid.ps1` 输出 | WIFI 列表显示 | `WifiListModel`（内部用 `Hc22000Parser` + `EssidDecoder`） |
| UI 交互（拖拽/勾选/排序） | 列表模型 | `src/ui/` 各 `QAbstractListModel` |
| UI 交互（拖拽即自动转换合并） | 转换结果直接进模型 | `PcapConverter` + `HashMerger` + `WifiListModel`（自动，无独立按钮） |
| UI 交互（破解状态实时显示） | hashcat 输出 → WIFI 列表变绿 | `HashcatRunner` + `WifiListModel`（破解状态角色） |
| UI 交互（打开输出位置） | 打开 password.txt 所在目录 | QML `Qt.openUrlExternally` |

---

## 11. 在线猜密码模块（src/online/）

> 与跑包管线**完全解耦**：不碰 `PipelineRunner` / `HashcatRunner`，不复用跑包的数据文件。
> 本模块用 `netsh wlan` 把候选密码逐个写成临时 profile 尝试连接，速度约「数条 / 分钟」，
> 定位是离线跑不到时的兜底。

### 11.1 文件与职责

| 文件 | 职责 |
|------|------|
| `OnlineGuessRunner.h/.cpp` | 编排（后台 `std::thread` + Qt 队列信号）：候选并集、每目标游标、三态判定、结果落盘、暂停/取消/续跑 |
| `OnlineProfileXml.h` | 临时 WLAN profile XML 生成；`classify()` **安全类型白名单**（开放 / WPA(2/3)-Personal，含中文「个人/预共享」），其余判「不可猜」 |
| `OnlineProfileGuard.h` | 一次性 profile 唯一名 `WiFiTools-<20hex>`、`.owner.json` 归属标记、RAII 清理、崩溃残留清理（只清「能证明车主已死」的） |
| `OnlineProgressStore.h/.cpp` | 进度 v2：`{version:2, fingerprint, completed, targets:{identity:{ssid,bssid,cursor,tried,total,pending,status}}}` |
| `OnlineResultStore.h/.cpp` | `已猜中.txt`：Tab 5 字段 `ssid/bssid/encryption/password/crackedAt`，`\\ \t \r \n` 转义，去重键 `identity+密码` |
| `OnlineAtomicFile.h/.cpp` | tmp → flush/fsync → 原子替换；损坏文件隔离成 `<名>.broken-<时间戳>` |
| `NetshClient.h/.cpp` / `NetshOutput.h` | netsh 参数拼装 + 输出解析（含 `配置文件`/`Profile` 列、过渡态/断开态判定） |
| `OnlineScanner.h/.cpp` / `OnlineScanBridge.h/.cpp` | 网卡 / WiFi 扫描与合并；QML 门面（扫描 + 进度摘要 + 已猜中回灌 + 取消 in-flight netsh） |
| `OnlineWifiModel.h/.cpp` | 在线 WiFi 列表模型（身份键 BSSID；`status/tried/total` 角色；绿标按 BSSID） |

### 11.2 关键不变量（改代码前先读）

1. **身份键 = BSSID**（空才退回 SSID）。同名不同 AP 的密码、进度、绿标都不得互相串。
2. **profile 名永远不等于 SSID**。删配置只删 `WiFiTools-*` 且带归属标记的那份——历史上
   用 SSID 当 profile 名会把用户自己的无线配置删掉。
3. **判定三态**：`Hit` 必须同时满足「连上 + profile 名是我们导入的 + SSID 匹配」；
   `Rejected` = 全程读得到状态、没出现别家 SSID、超时后仍断开；其余（读不到状态 /
   被别家配置抢占 / 未收敛）一律 `Unresolved`，原地重试后进 `pending`，**绝不算密码错**。
4. **取消不吞候选**：`Cancelled` 不推进游标、不写「已试」；下次同样的候选还会再试。
5. **netssh 清理忽略取消**：cancel 后仍要删掉临时 profile，否则残留在系统里。
6. 不可猜类型（企业级/OWE/未知）**一次 netsh 都不调用**，并从进度总数里剔除。
7. 候选合法性：<8 位（非 64 hex）与 >63 位（非 64 hex）的候选直接跳过并汇总提示。
8. 字典可以给**文件夹**：展开成文件后再流式读取（读取器只吃文件）。

### 11.3 数据文件

| 文件 | 位置 | 说明 |
|------|------|------|
| 进度 | `工作目录/在线猜密码/进度.json` | v2 + 指纹；换字典/WiFi 指纹不匹配则从头计；损坏 → 隔离 + 新建 |
| 已猜中 | `工作目录/在线猜密码/已猜中.txt` | 人可读、可导出；损坏 → 隔离并**拒绝运行**（防覆盖唯一现场） |
| 临时 profile | `%TEMP%/WiFiTools/WiFiTools-<20hex>.xml` + `.owner.json` | 结束/启动时清理 |
| 旧数据 | `跑过的/online_passwords.json` → 迁移后 `.migrated`；`online_attempted.json` → `.retired` | 迁移失败一律保留旧文件 |

### 11.4 多网卡并行模型

- **并行单位 = 目标（WiFi）或「同一轮的 WiFi」**，绝不是候选：候选一旦分片，游标就得按分片
  存（进度格式升 v3）。所以两种循环方式各自有一套调度，且都保持「每目标游标只被一个线程
  推进」：
  - `wifiOuter`：目标用原子下标领取（`nextTarget.fetch_add`），一个目标同一时刻只归一个线程，
    线程内把一个 WiFi 的候选全跑完（含 pending 重试）再领下一个。
  - `passwordOuter`：外层按并集密码序号 `k` 递增（与串行一致），每轮把「第 k 个密码对应的
    WiFi」收集成任务表，N 个线程按原子下标抢任务，`join` 后进下一轮。屏障保证「第一轮覆盖
    全部 WiFi」的发现顺序；代价是慢卡（Unresolved 会原地重试）会拖住同轮其它卡。
  - `passwordOuter` 下轮与轮之间睡 `intervalMs`（每卡每轮各试一次，等价串行的全局节流）。
  - 两种模式下开放网络（不占并集序号）都在主循环后补一次，pending 候选就地补跑。
- 每线程各自持有本卡名（`tryCombo(..., ifaces)` 只传这一张），互不干扰；间隔（`intervalMs`）
  按线程各自计时，N 卡各发各的节奏。
- 共享量：`m_traversed / m_samples / m_triedTotal / m_crackedCount / m_setupFailures`、
  进度落盘、结果文件 → `m_stateMutex`（`std::recursive_mutex`，helpers 会互相调用）。
  目标自身状态只由拥有它的线程读写，无需额外锁。
- 「首个成功即停」用 `m_stopAll`（与 `m_cancel` 分开：前者不是用户取消，不写「已取消」）。
- 多卡时两种 `loopOrder` 都保留、都并行（分别走上面两套调度），日志会写明当前用的是哪套。
- 进度/结果文件全局一份：写入受 `m_stateMutex` 串行化。按线程拆文件会让续跑变成「合并多份
  游标 + 同一目标重复归属」的歧义问题，而尝试速率（十几秒一次）决定锁竞争根本不存在。
- ⚠️ 已知边界：**单目标 + 多卡仍是串行**（一个 WiFi 只能由一张卡持有）。要再快只能在
  单目标内按候选分片并行，代价是游标要按分片存（进度格式要升 v3），本期不做。

### 11.5 诊断文件

每次运行写 `工作目录/在线猜密码/最近一次运行.txt`（UTF-8 + BOM）：时间、网卡与并行度、
目标数 / 候选数 / 真实尝试数 / 已猜中数、结束原因、逐目标状态与已试数量。**不含密码**。
用户报「猜不动」时直接要这份文件即可判断是网卡、权限还是密码全错。

### 11.6 线程与信号

- 工作线程内同步调用 netsh（`NetshClient` 的 200ms 切片 cancel），跨线程只用 Qt 队列信号。
- 信号：`logMessage/progressChanged/guessStatusChanged/attemptFinished/networkCracked/targetStatusChanged/pausedChanged/finished`。
- 析构/关窗：置 cancel 并 join；扫描桥同样置 cancel，避免关窗干等 25s 超时。