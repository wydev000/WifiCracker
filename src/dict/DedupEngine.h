#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include <QString>

namespace wifitools {

enum class DedupMode { MultiFile = 0, Reference = 1 };
enum class KeepPolicy { PreferLarger = 0, PreferSmaller = 1 };
enum class Strategy { Auto = 0, Memory = 1, External = 2 };
enum class WriteTarget { OutputDir = 0, InPlace = 1 };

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
    Normalize normalize = Normalize::None;
    bool mergeToSingle = false;
    std::filesystem::path mergedFileName = std::filesystem::path(QStringLiteral("合并去重.txt").toStdWString());
    std::filesystem::path outputDir;
    std::size_t memoryBudgetBytes = 0; // 0 = 自动探测
};

struct SourceFile {
    std::filesystem::path src;
    std::filesystem::path rel;
    std::uint64_t size = 0;
};

struct FileResult {
    QString sourcePath;
    QString outputPath;
    QString status;
    std::uint64_t total = 0;
    std::uint64_t kept = 0;
    std::uint64_t removed = 0;
    std::uint64_t inBytes = 0;
    std::uint64_t outBytes = 0;
};

struct Estimate {
    Strategy strategy = Strategy::Memory;
    std::uint64_t estimatedLines = 0;
    std::uint64_t memoryBytes = 0;
    std::uint64_t memoryPathBytes = 0;
    std::uint64_t budgetBytes = 0;
    double avgLineBytes = 10.0;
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
