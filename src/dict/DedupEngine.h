#pragma once

#include "DictTypes.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include <QString>

namespace wifitools {

// WriteTarget / SourceFile / FileResult / Estimate / Strategy 已移入 DictTypes.h，
// 由字典工具四个引擎共用；此处只留下重写余下的去重专有类型。

enum class DedupMode { MultiFile = 0, Reference = 1 };
enum class KeepPolicy { PreferLarger = 0, PreferSmaller = 1 };

enum class Normalize : unsigned {
    None = 0,
    // 注：行尾 \r 由 DictLineReader 统一剥离（\r\n/\r/\n 均为分隔符），
    // 故此处无 StripCR 标志；数值 1u<<0 保留空缺以防旧值误用。
    TrimBlank = 1u << 1,
    LowerCase = 1u << 2
};
inline Normalize operator|(Normalize a, Normalize b)
{
    return static_cast<Normalize>(static_cast<unsigned>(a) | static_cast<unsigned>(b));
}
inline Normalize operator&(Normalize a, Normalize b)
{
    return static_cast<Normalize>(static_cast<unsigned>(a) & static_cast<unsigned>(b));
}
inline bool anyFlag(Normalize a, Normalize b)
{
    return (static_cast<unsigned>(a) & static_cast<unsigned>(b)) != 0;
}

struct DedupOptions {
    DedupMode mode = DedupMode::MultiFile;
    KeepPolicy policy = KeepPolicy::PreferLarger;
    Strategy strategy = Strategy::Auto;
    WriteTarget writeTarget = WriteTarget::OutputDir;
    bool recursive = true;
    bool extensionFilter = true;
    bool skipEmptyLines = true;
    bool autoToUtf8 = true;
    Normalize normalize = Normalize::None;
    bool mergeToSingle = false;
    std::filesystem::path mergedFileName = std::filesystem::path(QStringLiteral("合并去重.txt").toStdWString());
    std::filesystem::path outputDir;
    std::size_t memoryBudgetBytes = 0; // 0 = 自动探测
};

struct DedupReport {
    bool ok = false;
    QString error;
    std::uint64_t totalLines = 0;
    std::uint64_t keptLines = 0;
    std::uint64_t removedLines = 0;
    std::vector<FileResult> results;
    std::vector<QString> warnings;
    std::filesystem::path mergedOutput;
    bool cancelled = false;
};

class DedupEngine {
public:
    static std::vector<SourceFile> expand(const std::vector<std::string>& inputs,
                                          bool recursive,
                                          bool extensionFilter,
                                          std::vector<QString>* warnings = nullptr);

    static std::filesystem::path outputPathFor(const SourceFile& sf,
                                               const DedupOptions& opts);

    static Estimate estimate(const std::vector<SourceFile>& files,
                             const DedupOptions& opts,
                             std::size_t budgetBytes,
                             std::size_t sampleBytesPerFile = 1u << 20,
                             std::size_t maxSampledFiles = 20);

    static Strategy resolveStrategy(Strategy requested, const Estimate& est);
    static std::size_t defaultMemoryBudget();

    static DedupReport run(const std::vector<SourceFile>& files,
                           const std::vector<SourceFile>& referenceFiles,
                           const DedupOptions& opts,
                           const std::function<void(int, std::uint64_t, std::uint64_t)>& progress = {},
                           const std::function<bool()>& isCancelled = {});
};

} // namespace wifitools