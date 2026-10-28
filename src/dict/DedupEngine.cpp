// NOMINMAX 必须在所有 include 之前：Qt 头在 Windows 上会间接引入
// windows.h，若其 min/max 宏先展开会污染下文的 std::min/std::max。
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#endif

#include "DedupEngine.h"
#include "DictIo.h"
#include "DictLineReader.h"
#include "DictText.h"
#include "ExternalSorter.h"
#include "FingerprintSet.h"
#include "LineHasher.h"
#include "../utils/PathUtils.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdint>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <numeric>
#include <set>

// 展开 / 输出路径分配 / 原子写已搬到 src/dict/DictIo.h（字典过滤、合并、拆分共用）。
// 这几个名字被本文件的 run() 大量调用，用 using 引入以保持调用点逐字不变。
using wifitools::dictio::cancelledOf;
using wifitools::dictio::removePart;
using wifitools::dictio::reportProgress;
using wifitools::dictio::writeAtomically;

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace wifitools {
namespace {

namespace fs = std::filesystem;

// 下列函数已移出本文件（→ dictio::）：
//   hasTextExtension / expand / outputPathFor / allocateOutputPaths
//   writeAtomically / removePart
// 去重专有、仍留在本文件的：canonicalKey 之外的 normalizeForKey / RecKey / RecDel。

std::string normalizeForKey(std::string_view line, Normalize norm)
{
    const bool trim = anyFlag(norm, Normalize::TrimBlank);
    const bool lower = anyFlag(norm, Normalize::LowerCase);
    if (!trim && !lower)
        return std::string(line);
    return normalizeLine(line, trim, lower);
}

std::string prepareLine(std::string_view raw, bool autoToUtf8)
{
    if (!autoToUtf8)
        return std::string(raw);
    return dicttext::ensureUtf8(raw);
}

// 32 B 定长记录：(指纹hi, 指纹lo, 角色, 文件序号, 行序号)
struct RecKey {
    std::uint64_t hi = 0;
    std::uint64_t lo = 0;
    std::uint32_t role = 1; // 0=参考 1=目标
    std::uint32_t fileIdx = 0; // 处理顺序下标
    std::uint64_t seq = 0;
};
static_assert(sizeof(RecKey) == 32);

struct RecKeyLess {
    bool operator()(const RecKey& a, const RecKey& b) const
    {
        if (a.hi != b.hi)
            return a.hi < b.hi;
        if (a.lo != b.lo)
            return a.lo < b.lo;
        if (a.role != b.role)
            return a.role < b.role;
        if (a.fileIdx != b.fileIdx)
            return a.fileIdx < b.fileIdx;
        return a.seq < b.seq;
    }
};

struct RecDel {
    std::uint32_t fileIdx = 0;
    std::uint32_t pad = 0;
    std::uint64_t seq = 0;
};
static_assert(sizeof(RecDel) == 16);

struct RecDelLess {
    bool operator()(const RecDel& a, const RecDel& b) const
    {
        if (a.fileIdx != b.fileIdx)
            return a.fileIdx < b.fileIdx;
        return a.seq < b.seq;
    }
};

} // namespace

std::vector<SourceFile> DedupEngine::expand(const std::vector<std::string>& inputs,
                                            bool recursive,
                                            bool extensionFilter,
                                            std::vector<QString>* warnings)
{
    return dictio::expand(inputs, recursive, extensionFilter, warnings);
}

fs::path DedupEngine::outputPathFor(const SourceFile& sf, const DedupOptions& opts)
{
    return dictio::outputPathFor(sf, opts.outputDir,
                                 opts.writeTarget == WriteTarget::InPlace);
}

Estimate DedupEngine::estimate(const std::vector<SourceFile>& files,
                               const DedupOptions&,
                               std::size_t budgetBytes,
                               std::size_t sampleBytesPerFile,
                               std::size_t maxSampledFiles)
{
    Estimate est;
    est.budgetBytes = budgetBytes == 0 ? defaultMemoryBudget() : budgetBytes;
    std::uint64_t totalBytes = 0;
    for (const auto& f : files)
        totalBytes += f.size;

    std::uint64_t sampleBytes = 0;
    std::uint64_t sampleLines = 0;
    std::size_t sampled = 0;
    std::vector<char> buf;
    for (const auto& f : files) {
        if (sampled >= maxSampledFiles)
            break;
        ++sampled;
        if (f.size == 0)
            continue;
        const std::size_t want = static_cast<std::size_t>(
            std::min<std::uint64_t>(sampleBytesPerFile, f.size));
        buf.resize(want);
        std::ifstream in(f.src, std::ios::binary);
        if (!in)
            continue;
        in.read(buf.data(), static_cast<std::streamsize>(want));
        const std::size_t got = static_cast<std::size_t>(in.gcount());
        if (got == 0)
            continue;
        std::uint64_t nl = 0;
        for (std::size_t i = 0; i < got; ++i)
            if (buf[i] == '\n')
                ++nl;
        std::uint64_t lines = nl;
        if (got > 0 && buf[got - 1] != '\n')
            ++lines; // 末行无分隔符也算一行
        sampleBytes += got;
        sampleLines += lines;
    }

    double avg = 12.0;
    if (sampleLines > 0)
        avg = static_cast<double>(sampleBytes) / static_cast<double>(sampleLines);
    if (avg < 1.0)
        avg = 12.0;
    est.avgLineBytes = avg;
    if (totalBytes == 0 || sampleLines == 0) {
        est.estimatedLines = 0;
        // 空输入也给一个非零的内存估算，避免 UI 显示 0 B（选型不受影响）
        if (totalBytes == 0) {
            est.memoryBytes = 0;
            est.memoryPathBytes = 0;
        } else {
            est.estimatedLines = totalBytes / static_cast<std::uint64_t>(avg);
            est.memoryBytes = est.estimatedLines * 24ULL;
            est.memoryPathBytes = est.estimatedLines * 24ULL;
        }
    } else {
        est.estimatedLines = static_cast<std::uint64_t>(static_cast<double>(totalBytes) / avg);
        if (est.estimatedLines == 0)
            est.estimatedLines = 1;
        est.memoryBytes = est.estimatedLines * 24ULL;
        est.memoryPathBytes = est.estimatedLines * 24ULL;
    }
    est.strategy = resolveStrategy(Strategy::Auto, est);
    return est;
}

Strategy DedupEngine::resolveStrategy(Strategy requested, const Estimate& est)
{
    if (requested != Strategy::Auto)
        return requested;
    // 估算内存 × 1.5 ≤ 预算 → 内存，否则磁盘
    const unsigned __int128 need = static_cast<unsigned __int128>(est.memoryPathBytes) * 3;
    const unsigned __int128 budget = static_cast<unsigned __int128>(est.budgetBytes) * 2;
    return (need <= budget) ? Strategy::Memory : Strategy::External;
}

std::size_t DedupEngine::defaultMemoryBudget()
{
    constexpr std::size_t kMin = 256ULL << 20;
    constexpr std::size_t kMax = 8ULL << 30;
    std::uint64_t phys = 0;
#ifdef Q_OS_WIN
    MEMORYSTATUSEX st{};
    st.dwLength = sizeof(st);
    if (GlobalMemoryStatusEx(&st))
        phys = static_cast<std::uint64_t>(st.ullTotalPhys);
#endif
    std::size_t budget;
    if (phys == 0)
        budget = 1ULL << 30;
    else
        budget = static_cast<std::size_t>(phys / 4);
    if (budget < kMin)
        budget = kMin;
    if (budget > kMax)
        budget = kMax;
    return budget;
}

DedupReport DedupEngine::run(const std::vector<SourceFile>& files,
                             const std::vector<SourceFile>& referenceFiles,
                             const DedupOptions& opts,
                             const std::function<void(int, std::uint64_t, std::uint64_t)>& progress,
                             const std::function<bool()>& isCancelled)
{
    DedupReport report;
    report.ok = false;

    if (cancelledOf(isCancelled)) {
        report.cancelled = true;
        report.error = QStringLiteral("已取消");
        return report;
    }
    if (files.empty()) {
        report.error = QStringLiteral("没有可处理的文件");
        return report;
    }
    if (opts.mode == DedupMode::Reference && referenceFiles.empty()) {
        report.error = QStringLiteral("参考去重需要至少一个参考文件");
        return report;
    }
    const bool inPlace = (opts.writeTarget == WriteTarget::InPlace);
    bool merge = opts.mergeToSingle && !inPlace; // 覆盖模式下静默关掉合并
    if (!inPlace && opts.outputDir.empty()) {
        report.error = QStringLiteral("输出目录为空");
        return report;
    }
    // S-1 兜底：直接调引擎（绕过 DictToolRunner 入口校验）也拦住非法合并文件名
    if (merge && !PathUtils::isSafeFileName(PathUtils::toQString(opts.mergedFileName))) {
        report.error = QStringLiteral("合并文件名非法，不能包含 / \\ : 或 ..");
        return report;
    }

    // 处理顺序：按大小 stable_sort，平局保持选择顺序
    const std::size_t n = files.size();
    std::vector<std::size_t> order(n);
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        if (opts.policy == KeepPolicy::PreferLarger)
            return files[a].size > files[b].size;
        return files[a].size < files[b].size;
    });
    std::vector<std::size_t> rank(n, 0);
    for (std::size_t i = 0; i < n; ++i)
        rank[order[i]] = i;

    std::vector<FileResult> results(n);
    for (std::size_t i = 0; i < n; ++i) {
        results[i].sourcePath = PathUtils::toQString(files[i].src);
        results[i].status = QStringLiteral("等待");
        results[i].inBytes = files[i].size;
    }

    const std::size_t budget = opts.memoryBudgetBytes == 0 ? defaultMemoryBudget()
                                                           : opts.memoryBudgetBytes;
    Strategy strategy = opts.strategy;
    if (strategy == Strategy::Auto) {
        Estimate est = estimate(files, opts, budget);
        // 参考文件也计入内存估算
        if (opts.mode == DedupMode::Reference && !referenceFiles.empty()) {
            Estimate estRef = estimate(referenceFiles, opts, budget);
            est.memoryPathBytes += estRef.memoryPathBytes;
            est.budgetBytes = budget;
        }
        strategy = resolveStrategy(Strategy::Auto, est);
    }

    fs::path tempDir;
    if (strategy == Strategy::External) {
        const fs::path base = (!inPlace && !opts.outputDir.empty())
            ? opts.outputDir
            : files[order[0]].src.parent_path();
        tempDir = base / ".dicttool_tmp";
    }

    // 输出路径分配（含同名冲突改名，按处理顺序）——实现已搬到 dictio::，
    // 字典过滤/拆分/合并共用同一份命名规则。
    std::vector<fs::path> outPaths =
        dictio::allocateOutputPaths(files, order, opts.outputDir, inPlace, &report.warnings);
    for (std::size_t i = 0; i < n; ++i)
        results[i].outputPath = PathUtils::toQString(outPaths[i]);

    fs::path mergedPath;
    if (merge)
        mergedPath = opts.outputDir / opts.mergedFileName;

    auto cleanupAllParts = [&] {
        if (merge && !mergedPath.empty())
            removePart(mergedPath);
        for (std::size_t i = 0; i < n; ++i) {
            if (merge)
                continue;
            removePart(outPaths[i]);
        }
    };
    auto cleanupTemp = [&] {
        if (!tempDir.empty()) {
            std::error_code ec;
            fs::remove_all(tempDir, ec);
        }
    };

    const bool isRef = (opts.mode == DedupMode::Reference);
    std::uint64_t totalLines = 0, keptLines = 0, removedLines = 0;

    std::uint64_t targetTotalBytes = 0;
    for (const auto& f : files)
        targetTotalBytes += f.size;
    std::uint64_t refTotalBytes = 0;
    if (isRef) {
        for (const auto& rf : referenceFiles)
            refTotalBytes += rf.size;
    }
    const std::uint64_t safeTargetBytes = (targetTotalBytes == 0) ? 1 : targetTotalBytes;

    int lastReportedPct = -1;
    auto updateProgress = [&](int pct) {
        pct = std::clamp(pct, 0, 99);
        if (pct > lastReportedPct) {
            lastReportedPct = pct;
            reportProgress(progress, pct, keptLines, totalLines);
        }
    };

    // ── 内存路径：单遍流式 ──
    auto runMemory = [&]() -> bool {
        const std::uint64_t allBytes = isRef ? (refTotalBytes + targetTotalBytes) : targetTotalBytes;
        const std::uint64_t safeAllBytes = (allBytes == 0) ? 1 : allBytes;
        std::uint64_t completedBytes = 0;

        FingerprintSet seen;
        if (budget > 0) {
            const unsigned __int128 cap = (static_cast<unsigned __int128>(budget) * 3) / 2;
            const std::size_t capBytes = cap > static_cast<unsigned __int128>(SIZE_MAX)
                ? SIZE_MAX
                : static_cast<std::size_t>(cap);
            seen.setHardCap(capBytes);
        }
        // 参考集合先建
        if (isRef) {
            for (const auto& rf : referenceFiles) {
                if (cancelledOf(isCancelled))
                    return false;
                DictLineReader r(rf.src);
                if (!r.isOpen()) {
                    completedBytes += rf.size;
                    updateProgress(static_cast<int>(completedBytes * 100 / safeAllBytes));
                    continue;
                }
                std::uint64_t refLines = 0;
                while (auto l = r.next()) {
                    if (seen.overflowed()) {
                        report.error = QStringLiteral("内存不足，已达内存预算上限，请改用磁盘排序去重");
                        return true;
                    }
                    const std::string lineContent = prepareLine(*l, opts.autoToUtf8);
                    const std::string key = normalizeForKey(lineContent, opts.normalize);
                    seen.insert(hashLine(key));
                    if (seen.overflowed()) {
                        report.error = QStringLiteral("内存不足，已达内存预算上限，请改用磁盘排序去重");
                        return true;
                    }
                    if ((++refLines & 4095) == 0) {
                        if (cancelledOf(isCancelled))
                            return false;
                        const std::uint64_t cur = completedBytes + r.bytesRead();
                        updateProgress(static_cast<int>(cur * 100 / safeAllBytes));
                    }
                }
                completedBytes += rf.size;
                updateProgress(static_cast<int>(completedBytes * 100 / safeAllBytes));
            }
            if (seen.overflowed()) {
                report.error = QStringLiteral("内存不足，已达内存预算上限，请改用磁盘排序去重");
                return true;
            }
        }

        std::ofstream mergedOut;
        if (merge) {
            std::error_code ec;
            fs::create_directories(mergedPath.parent_path(), ec);
            fs::path part = mergedPath;
            part += ".part";
            mergedOut.open(part, std::ios::binary | std::ios::trunc);
            if (!mergedOut) {
                report.error = QStringLiteral("无法写入合并文件：")
                    + PathUtils::toQString(mergedPath);
                return true; // 非取消失败：照常返回，由外层判 ok=false
            }
        }

        bool writeFailed = false;
        for (std::size_t oi = 0; oi < n; ++oi) {
            const std::size_t i = order[oi];
            if (cancelledOf(isCancelled))
                return false;
            updateProgress(static_cast<int>(completedBytes * 100 / safeAllBytes));
            FileResult& fr = results[i];
            fr.status = QStringLiteral("处理中");
            DictLineReader reader(files[i].src);
            if (!reader.isOpen()) {
                fr.status = QStringLiteral("读取失败");
                completedBytes += files[i].size;
                updateProgress(static_cast<int>(completedBytes * 100 / safeAllBytes));
                continue;
            }
            std::uint64_t sinceCheck = 0;
            if (merge) {
                while (auto l = reader.next()) {
                    if ((++sinceCheck & 1023) == 0) {
                        if (cancelledOf(isCancelled))
                            return false;
                        const std::uint64_t cur = completedBytes + reader.bytesRead();
                        updateProgress(static_cast<int>(cur * 100 / safeAllBytes));
                    }
                    ++fr.total;
                    ++totalLines;
                    const std::string lineContent = prepareLine(*l, opts.autoToUtf8);
                    const std::string key = normalizeForKey(lineContent, opts.normalize);
                    if (opts.skipEmptyLines && key.empty()) {
                        ++fr.removed;
                        ++removedLines;
                        continue;
                    }
                    const Fingerprint fp = hashLine(key);
                    bool keep;
                    if (isRef) {
                        keep = !seen.contains(fp);
                    } else {
                        if (seen.overflowed()) {
                            report.error = QStringLiteral("内存不足，已达内存预算上限，请改用磁盘排序去重");
                            return true;
                        }
                        keep = seen.insert(fp);
                        if (!keep && seen.overflowed()) {
                            report.error = QStringLiteral("内存不足，已达内存预算上限，请改用磁盘排序去重");
                            return true;
                        }
                    }
                    if (keep) {
                        ++fr.kept;
                        ++keptLines;
                        mergedOut.write(lineContent.data(), static_cast<std::streamsize>(lineContent.size()));
                        mergedOut.put('\n');
                        if (!mergedOut) {
                            writeFailed = true;
                            break;
                        }
                    } else {
                        ++fr.removed;
                        ++removedLines;
                    }
                }
                completedBytes += files[i].size;
                updateProgress(static_cast<int>(completedBytes * 100 / safeAllBytes));
                fr.outBytes = 0;
                fr.status = writeFailed ? QStringLiteral("写入失败") : QStringLiteral("完成");
                if (writeFailed)
                    break;
            } else {
                const fs::path& finalP = outPaths[i];
                std::string werr;
                std::uint64_t kept = 0, removed = 0, total = 0;
                bool ok = writeAtomically(finalP,
                    [&](std::ofstream& out) -> bool {
                        while (auto l = reader.next()) {
                            if ((++sinceCheck & 1023) == 0) {
                                if (cancelledOf(isCancelled))
                                    return false;
                                const std::uint64_t cur = completedBytes + reader.bytesRead();
                                updateProgress(static_cast<int>(cur * 100 / safeAllBytes));
                            }
                            ++total;
                            const std::string lineContent = prepareLine(*l, opts.autoToUtf8);
                            const std::string key = normalizeForKey(lineContent, opts.normalize);
                            if (opts.skipEmptyLines && key.empty()) {
                                ++removed;
                                continue;
                            }
                            const Fingerprint fp = hashLine(key);
                            bool keep;
                            if (isRef) {
                                keep = !seen.contains(fp);
                            } else {
                                if (seen.overflowed()) {
                                    // produce 内只能 return false（触发 writeAtomically 回滚）；
                                    // 外层 !ok + overflowed 会转为 report.error + return true
                                    report.error = QStringLiteral("内存不足，已达内存预算上限，请改用磁盘排序去重");
                                    return false;
                                }
                                keep = seen.insert(fp);
                                if (!keep && seen.overflowed()) {
                                    report.error = QStringLiteral("内存不足，已达内存预算上限，请改用磁盘排序去重");
                                    return false;
                                }
                            }
                            if (keep) {
                                ++kept;
                                out.write(lineContent.data(), static_cast<std::streamsize>(lineContent.size()));
                                out.put('\n');
                                if (!out)
                                    return false;
                            } else {
                                ++removed;
                            }
                        }
                        // InPlace 时 finalP == 源文件：必须先关读句柄再 rename，
                        // 否则 Windows 下 remove(final) 因文件被占用而失败，
                        // 写失败会被记成单文件“写入失败”但整体仍 ok=true（源文件原样残留）
                        reader.close();
                        return !cancelledOf(isCancelled);
                    },
                    &werr);
                completedBytes += files[i].size;
                updateProgress(static_cast<int>(completedBytes * 100 / safeAllBytes));
                fr.total = total;
                fr.kept = kept;
                fr.removed = removed;
                totalLines += total;
                keptLines += kept;
                removedLines += removed;
                if (cancelledOf(isCancelled))
                    return false;
                if (!ok) {
                    if (seen.overflowed()) {
                        report.error = QStringLiteral("内存不足，已达内存预算上限，请改用磁盘排序去重");
                        return true;
                    }
                    fr.status = QStringLiteral("写入失败：") + QString::fromUtf8(werr);
                    continue;
                }
                std::error_code ec;
                fr.outBytes = fs::file_size(finalP, ec);
                if (ec)
                    fr.outBytes = 0;
                fr.status = QStringLiteral("完成");
            }
        }
        if (merge) {
            mergedOut.flush();
            if (!mergedOut || writeFailed) {
                report.error = QStringLiteral("无法写入合并文件");
                mergedOut.close();
                removePart(mergedPath);
                return true;
            }
            mergedOut.close();
            std::error_code ec;
            fs::path part = mergedPath;
            part += ".part";
            fs::rename(part, mergedPath, ec);
            if (ec) {
                fs::remove(mergedPath, ec);
                fs::rename(part, mergedPath, ec);
                if (ec) {
                    fs::remove(part, ec);
                    report.error = QStringLiteral("无法生成合并文件");
                    return true;
                }
            }
            std::error_code sec;
            const auto msize = fs::file_size(mergedPath, sec);
            for (std::size_t i = 0; i < n; ++i) {
                results[i].status = QStringLiteral("完成");
                results[i].outputPath = PathUtils::toQString(mergedPath);
            }
            (void)msize;
            report.mergedOutput = mergedPath;
        }
        if (seen.overflowed()) {
            report.error = QStringLiteral("内存不足，已达内存预算上限，请改用磁盘排序去重");
            return true;
        }
        return true;
    };

    // ── 磁盘路径：两遍式（建索引 → 归并得删除集 → 流式写出）──
    auto runExternal = [&]() -> bool {
        std::error_code ec;
        fs::create_directories(tempDir, ec);
        {
            ExternalSorter<RecKey, RecKeyLess> sorter(tempDir / "k", budget, nullptr, 32);
            const std::uint64_t totalScanBytes = isRef ? (refTotalBytes + targetTotalBytes) : targetTotalBytes;
            const std::uint64_t safeScanBytes = (totalScanBytes == 0) ? 1 : totalScanBytes;
            std::uint64_t completedScanBytes = 0;

            // 第 1 遍：参考 + 目标全部入索引
            if (isRef) {
                std::uint64_t refSeq = 0;
                for (const auto& rf : referenceFiles) {
                    if (cancelledOf(isCancelled))
                        return false;
                    DictLineReader r(rf.src);
                    if (!r.isOpen()) {
                        completedScanBytes += rf.size;
                        updateProgress(static_cast<int>(completedScanBytes * 35 / safeScanBytes));
                        continue;
                    }
                    while (auto l = r.next()) {
                        const std::string lineContent = prepareLine(*l, opts.autoToUtf8);
                        const std::string key = normalizeForKey(lineContent, opts.normalize);
                        if (opts.skipEmptyLines && key.empty())
                            continue;
                        const Fingerprint fp = hashLine(key);
                        if (!sorter.push(RecKey{fp.hi, fp.lo, 0, 0, refSeq++})) {
                            if (cancelledOf(isCancelled))
                                return false;
                            const std::string why = sorter.error();
                            report.error = QStringLiteral("磁盘排序失败")
                                + (why.empty() ? QString()
                                               : QStringLiteral("：") + QString::fromUtf8(why));
                            return true;
                        }
                        if ((refSeq & 4095) == 0) {
                            if (cancelledOf(isCancelled))
                                return false;
                            const std::uint64_t cur = completedScanBytes + r.bytesRead();
                            updateProgress(static_cast<int>(cur * 35 / safeScanBytes));
                        }
                    }
                    completedScanBytes += rf.size;
                    updateProgress(static_cast<int>(completedScanBytes * 35 / safeScanBytes));
                }
            }
            std::vector<std::uint64_t> fileTotals(n, 0);
            std::vector<std::uint64_t> fileSeqs(n, 0);
            for (std::size_t oi = 0; oi < n; ++oi) {
                const std::size_t i = order[oi];
                if (cancelledOf(isCancelled))
                    return false;
                DictLineReader r(files[i].src);
                if (!r.isOpen()) {
                    completedScanBytes += files[i].size;
                    updateProgress(static_cast<int>(completedScanBytes * 35 / safeScanBytes));
                    continue;
                }
                std::uint64_t seq = 0;
                while (auto l = r.next()) {
                    ++fileTotals[i];
                    const std::string lineContent = prepareLine(*l, opts.autoToUtf8);
                    const std::string key = normalizeForKey(lineContent, opts.normalize);
                    if (opts.skipEmptyLines && key.empty())
                        continue;
                    const Fingerprint fp = hashLine(key);
                    if (!sorter.push(RecKey{fp.hi, fp.lo, 1,
                                            static_cast<std::uint32_t>(oi), seq})) {
                        if (cancelledOf(isCancelled))
                            return false;
                        const std::string why = sorter.error();
                        report.error = QStringLiteral("磁盘排序失败")
                            + (why.empty() ? QString()
                                           : QStringLiteral("：") + QString::fromUtf8(why));
                        return true;
                    }
                    ++seq;
                    if ((seq & 4095) == 0) {
                        if (cancelledOf(isCancelled))
                            return false;
                        const std::uint64_t cur = completedScanBytes + r.bytesRead();
                        updateProgress(static_cast<int>(cur * 35 / safeScanBytes));
                    }
                }
                completedScanBytes += files[i].size;
                updateProgress(static_cast<int>(completedScanBytes * 35 / safeScanBytes));
                fileSeqs[i] = seq;
                results[i].total = fileTotals[i];
                totalLines += fileTotals[i];
            }
            if (cancelledOf(isCancelled))
                return false;
            if (!sorter.finish()) {
                if (cancelledOf(isCancelled))
                    return false;
                const std::string why = sorter.error();
                report.error = QStringLiteral("磁盘排序失败")
                    + (why.empty() ? QString()
                                   : QStringLiteral("：") + QString::fromUtf8(why));
                return true;
            }
            updateProgress(42);

            // 归并：同指纹分组，产出删除集
            ExternalSorter<RecDel, RecDelLess> delSorter(tempDir / "d", budget, nullptr, 32);
            {
                bool inGroup = false;
                std::uint64_t gHi = 0, gLo = 0;
                bool groupHasRef = false;
                bool groupKeepFirst = false; // 多文件模式：组内首条保留
                struct Pending {
                    std::uint32_t fileIdx;
                    std::uint64_t seq;
                };
                std::vector<Pending> pend;
                auto flushGroup = [&]() -> bool {
                    if (!inGroup)
                        return true;
                    if (isRef) {
                        if (groupHasRef) {
                            for (const auto& p : pend) {
                                if (!delSorter.push(
                                        RecDel{p.fileIdx, 0, p.seq})) {
                                    if (cancelledOf(isCancelled))
                                        return false;
                                    const std::string why = delSorter.error();
                                    report.error = QStringLiteral("磁盘排序失败")
                                        + (why.empty()
                                               ? QString()
                                               : QStringLiteral("：") + QString::fromUtf8(why));
                                    return false;
                                }
                            }
                        }
                    } else {
                        for (std::size_t k = 1; k < pend.size(); ++k) {
                            if (!delSorter.push(
                                     RecDel{pend[k].fileIdx, 0, pend[k].seq})) {
                                if (cancelledOf(isCancelled))
                                    return false;
                                const std::string why = delSorter.error();
                                report.error = QStringLiteral("磁盘排序失败")
                                    + (why.empty()
                                           ? QString()
                                           : QStringLiteral("：") + QString::fromUtf8(why));
                                return false;
                            }
                        }
                    }
                    pend.clear();
                    inGroup = false;
                    return true;
                };
                bool sinkFailed = false;
                std::uint64_t mergeCount = 0;
                const bool merged = sorter.merge([&](const RecKey& rk) -> bool {
                    if ((++mergeCount & 4095) == 0 && totalLines > 0) {
                        if (cancelledOf(isCancelled))
                            return false;
                        int p = 42 + static_cast<int>(std::min<std::uint64_t>(mergeCount, totalLines) * 8 / totalLines);
                        updateProgress(p);
                    }
                    if (cancelledOf(isCancelled))
                        return false;
                    if (!inGroup || rk.hi != gHi || rk.lo != gLo) {
                        if (!flushGroup()) {
                            // 取消（report.error 为空） vs IO 失败（已置 error）：
                            // 前者由外层取消检查收尾，后者需先落删除集错误再返回
                            sinkFailed = !report.error.isEmpty();
                            return false;
                        }
                        inGroup = true;
                        gHi = rk.hi;
                        gLo = rk.lo;
                        groupHasRef = (rk.role == 0);
                        groupKeepFirst = true;
                    }
                    if (rk.role == 1)
                        pend.push_back(Pending{rk.fileIdx, rk.seq});
                    return true;
                });
                if (sinkFailed) {
                    // delSorter.push 的 IO 失败：report.error 已置，直接返回
                    return true;
                }
                if (cancelledOf(isCancelled))
                    return false;
                if (!merged) {
                    if (cancelledOf(isCancelled))
                        return false;
                    if (!report.error.isEmpty())
                        return true;
                    const std::string why = sorter.error();
                    report.error = QStringLiteral("磁盘排序失败")
                        + (why.empty() ? QString()
                                       : QStringLiteral("：") + QString::fromUtf8(why));
                    return true;
                }
                if (!flushGroup()) {
                    if (!report.error.isEmpty())
                        return true;
                    if (cancelledOf(isCancelled))
                        return false;
                    const std::string why = delSorter.error();
                    report.error = QStringLiteral("磁盘排序失败")
                        + (why.empty() ? QString()
                                       : QStringLiteral("：") + QString::fromUtf8(why));
                    return true;
                }
            }
            if (!delSorter.finish()) {
                if (cancelledOf(isCancelled))
                    return false;
                const std::string why = delSorter.error();
                report.error = QStringLiteral("磁盘排序失败")
                    + (why.empty() ? QString()
                                   : QStringLiteral("：") + QString::fromUtf8(why));
                return true;
            }
            updateProgress(52);
            // 删除集按 (fileIdx,seq) 有序取出
            std::vector<RecDel> dels;
            {
                bool sinkFailed = false;
                const bool okm = delSorter.merge([&](const RecDel& d) -> bool {
                    if (cancelledOf(isCancelled))
                        return false;
                    try {
                        dels.push_back(d);
                    } catch (...) {
                        sinkFailed = true;
                        report.error = QStringLiteral("磁盘排序失败：内存不足");
                        return false;
                    }
                    return true;
                });
                if (sinkFailed)
                    return true;
                if (cancelledOf(isCancelled))
                    return false;
                if (!okm) {
                    if (cancelledOf(isCancelled))
                        return false;
                    if (!report.error.isEmpty())
                        return true;
                    const std::string why = delSorter.error();
                    report.error = QStringLiteral("磁盘排序失败")
                        + (why.empty() ? QString()
                                       : QStringLiteral("：") + QString::fromUtf8(why));
                    return true;
                }
            }
            if (cancelledOf(isCancelled))
                return false;
            updateProgress(55);

            // 第 2 遍：流式写出（处理顺序），删除游标顺序消费
            std::size_t delPos = 0;
            std::ofstream mergedOut;
            fs::path mergedPart;
            if (merge) {
                fs::create_directories(mergedPath.parent_path(), ec);
                mergedPart = mergedPath;
                mergedPart += ".part";
                mergedOut.open(mergedPart, std::ios::binary | std::ios::trunc);
                if (!mergedOut) {
                    report.error = QStringLiteral("无法写入合并文件：")
                        + PathUtils::toQString(mergedPath);
                    return true;
                }
            }
            std::uint64_t completedWriteBytes = 0;
            for (std::size_t oi = 0; oi < n; ++oi) {
                const std::size_t i = order[oi];
                if (cancelledOf(isCancelled))
                    return false;
                updateProgress(55 + static_cast<int>(completedWriteBytes * 44 / safeTargetBytes));
                FileResult& fr = results[i];
                fr.status = QStringLiteral("处理中");
                DictLineReader r(files[i].src);
                if (!r.isOpen()) {
                    fr.status = QStringLiteral("读取失败");
                    completedWriteBytes += files[i].size;
                    updateProgress(55 + static_cast<int>(completedWriteBytes * 44 / safeTargetBytes));
                    continue;
                }
                std::uint64_t seq = 0;
                std::uint64_t kept = 0, removed = 0;
                // 跳过空行计数（第 1 遍已剔除，这里复算以保持 removed 口径一致）
                std::uint64_t emptySkipped = 0;
                if (merge) {
                    while (auto l = r.next()) {
                        if ((seq & 1023) == 0) {
                            if (cancelledOf(isCancelled))
                                return false;
                            const std::uint64_t cur = completedWriteBytes + r.bytesRead();
                            updateProgress(55 + static_cast<int>(cur * 44 / safeTargetBytes));
                        }
                        const std::string lineContent = prepareLine(*l, opts.autoToUtf8);
                        const std::string key = normalizeForKey(lineContent, opts.normalize);
                        if (opts.skipEmptyLines && key.empty()) {
                            ++removed;
                            ++emptySkipped;
                            continue;
                        }
                        const std::uint32_t fi = static_cast<std::uint32_t>(oi);
                        bool del = (delPos < dels.size() && dels[delPos].fileIdx == fi
                            && dels[delPos].seq == seq);
                        if (del)
                            ++delPos;
                        ++seq;
                        if (del) {
                            ++removed;
                        } else {
                            ++kept;
                            mergedOut.write(lineContent.data(),
                                            static_cast<std::streamsize>(lineContent.size()));
                            mergedOut.put('\n');
                            if (!mergedOut) {
                                report.error = QStringLiteral("无法写入合并文件");
                                return true;
                            }
                        }
                    }
                    completedWriteBytes += files[i].size;
                    updateProgress(55 + static_cast<int>(completedWriteBytes * 44 / safeTargetBytes));
                    fr.kept = kept;
                    fr.removed = removed;
                    keptLines += kept;
                    removedLines += removed;
                    fr.status = QStringLiteral("完成");
                } else {
                    // C-D5：与内存路径共用 writeAtomically（.part+rename 语义收敛一处）。
                    // InPlace 时 finalP == 源文件：produce 尾部先关读句柄再返回，
                    // 否则 Windows 下 rename 因源文件被占用而失败。
                    const fs::path& finalP = outPaths[i];
                    // 局部命名 rr：外层已有 DictLineReader r（读当前文件），
                    // 故 C-D5 重构后仍从头再读一次（与旧分支语义一致）
                    DictLineReader rr(files[i].src);
                    if (!rr.isOpen()) {
                        fr.status = QStringLiteral("读取失败");
                        completedWriteBytes += files[i].size;
                        updateProgress(55 + static_cast<int>(completedWriteBytes * 44 / safeTargetBytes));
                        continue;
                    }
                    std::string werr;
                    bool writeFailed = false;
                    bool ok = writeAtomically(finalP,
                        [&](std::ofstream& out) -> bool {
                            while (auto l = rr.next()) {
                                if ((seq & 1023) == 0) {
                                    if (cancelledOf(isCancelled))
                                        return false;
                                    const std::uint64_t cur = completedWriteBytes + rr.bytesRead();
                                    updateProgress(55 + static_cast<int>(cur * 44 / safeTargetBytes));
                                }
                                const std::string lineContent = prepareLine(*l, opts.autoToUtf8);
                                const std::string key = normalizeForKey(lineContent, opts.normalize);
                                if (opts.skipEmptyLines && key.empty()) {
                                    ++removed;
                                    ++emptySkipped;
                                    continue;
                                }
                                const std::uint32_t fi =
                                    static_cast<std::uint32_t>(oi);
                                bool del = (delPos < dels.size()
                                    && dels[delPos].fileIdx == fi
                                    && dels[delPos].seq == seq);
                                if (del)
                                    ++delPos;
                                ++seq;
                                if (del) {
                                    ++removed;
                                } else {
                                    ++kept;
                                    out.write(lineContent.data(),
                                        static_cast<std::streamsize>(lineContent.size()));
                                    out.put('\n');
                                    if (!out) {
                                        writeFailed = true;
                                        return false;
                                    }
                                }
                            }
                            // InPlace 时 finalP == 源文件：先关读句柄再 rename
                            rr.close();
                            return !cancelledOf(isCancelled);
                        },
                        &werr);
                    completedWriteBytes += files[i].size;
                    updateProgress(55 + static_cast<int>(completedWriteBytes * 44 / safeTargetBytes));
                    if (cancelledOf(isCancelled))
                        return false;
                    if (!ok) {
                        fr.status = writeFailed
                            ? QStringLiteral("写入失败")
                            : QStringLiteral("写入失败：") + QString::fromUtf8(werr);
                        continue;
                    }
                    fr.kept = kept;
                    fr.removed = removed;
                    keptLines += kept;
                    removedLines += removed;
                    std::error_code sec;
                    fr.outBytes = fs::file_size(finalP, sec);
                    if (sec)
                        fr.outBytes = 0;
                    fr.status = QStringLiteral("完成");
                }
            }
            if (merge) {
                mergedOut.flush();
                mergedOut.close();
                if (!mergedOut) {
                    report.error = QStringLiteral("无法写入合并文件");
                    removePart(mergedPath);
                    return true;
                }
                std::error_code mec;
                fs::rename(mergedPart, mergedPath, mec);
                if (mec) {
                    fs::remove(mergedPath, mec);
                    fs::rename(mergedPart, mergedPath, mec);
                    if (mec) {
                        fs::remove(mergedPart, mec);
                        report.error = QStringLiteral("无法生成合并文件");
                        return true;
                    }
                }
                for (std::size_t i = 0; i < n; ++i) {
                    results[i].status = QStringLiteral("完成");
                    results[i].outputPath = PathUtils::toQString(mergedPath);
                }
                report.mergedOutput = mergedPath;
            }
        }
        return true;
    };

    bool finished = false;
    if (strategy == Strategy::External)
        finished = runExternal();
    else
        finished = runMemory();

    cleanupTemp();
    if (cancelledOf(isCancelled) || !finished) {
        cleanupAllParts();
        // 输出目录模式：删掉残留 .part（原子写已自清，这里兜底全目录扫描）
        if (!merge && !inPlace && !opts.outputDir.empty()) {
            std::error_code ec;
            for (fs::recursive_directory_iterator it(opts.outputDir,
                                                     fs::directory_options::skip_permission_denied, ec),
                 end;
                 it != end; it.increment(ec)) {
                if (ec)
                    break;
                if (!it->is_regular_file(ec))
                    continue;
                if (it->path().extension() == ".part")
                    fs::remove(it->path(), ec);
            }
        }
        if (merge && !mergedPath.empty())
            removePart(mergedPath);
        report.cancelled = true;
        report.ok = false;
        if (report.error.isEmpty())
            report.error = QStringLiteral("已取消");
        // 已统计的行数保留
        report.totalLines = totalLines;
        report.keptLines = keptLines;
        report.removedLines = removedLines;
        report.results = results;
        return report;
    }

    if (!report.error.isEmpty()) {
        cleanupAllParts();
        report.ok = false;
        report.totalLines = totalLines;
        report.keptLines = keptLines;
        report.removedLines = removedLines;
        report.results = results;
        return report;
    }

    report.ok = true;
    report.cancelled = false;
    report.totalLines = totalLines;
    report.keptLines = keptLines;
    report.removedLines = removedLines;
    report.results = results;
    reportProgress(progress, 100, keptLines, totalLines);
    return report;
}

} // namespace wifitools
