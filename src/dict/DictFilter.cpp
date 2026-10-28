#include "DictFilter.h"
#include "DictIo.h"
#include "DictLineReader.h"
#include "DictText.h"
#include "../utils/PathUtils.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <numeric>

namespace wifitools {

namespace {

namespace fs = std::filesystem;

/// 判定用的预转换形式：把 QString 的「包含/排除文本」在**每个文件开始前**
/// 转成一次 UTF-8 字节串，避免每行都做 QString→UTF-8 转换。
/// 判定的语义完全等价于 pass(line, opts)，只是省掉了热点里的重复转换。
struct Prepared {
    bool lengthFilter = false;
    int minLength = 0;
    int maxLength = 0;
    CjkPolicy cjk = CjkPolicy::Any;
    std::string contains;
    std::string excludes;
    bool hasContains = false;
    bool hasExcludes = false;
};

Prepared prepare(const FilterOptions& opts)
{
    Prepared p;
    p.lengthFilter = opts.lengthFilter;
    p.minLength = opts.minLength;
    p.maxLength = opts.maxLength;
    p.cjk = opts.cjkPolicy;
    if (!opts.containsText.isEmpty()) {
        p.contains = opts.containsText.toUtf8().toStdString();
        p.hasContains = true;
    }
    if (!opts.excludesText.isEmpty()) {
        p.excludes = opts.excludesText.toUtf8().toStdString();
        p.hasExcludes = true;
    }
    return p;
}

bool passPrepared(std::string_view line, const Prepared& p)
{
    // inspectLine 一次同时给出 chars 与 hasCjk，两个条件共用一次解码：
    // 只有「长度与汉字都不看」时才完全跳过（纯 ASCII 快路径之外也不必多跑）。
    const bool needLength = p.lengthFilter;
    const bool needCjk = p.cjk != CjkPolicy::Any;
    if (needLength || needCjk) {
        const auto info = dicttext::inspectLine(line);

        // ① 长度：按 UTF-8 字符数（不是字节数），闭区间
        // 防御：validate() 已拦负值；此处再钳到 0，避免 -1 经 uint64 转换绕回 2^64-1
        if (needLength) {
            const auto minL =
                p.minLength > 0 ? static_cast<std::uint64_t>(p.minLength) : std::uint64_t(0);
            const auto maxL =
                p.maxLength > 0 ? static_cast<std::uint64_t>(p.maxLength) : std::uint64_t(0);
            if (info.chars < minL || info.chars > maxL)
                return false;
        }

        // ② 汉字
        if (needCjk) {
            if (p.cjk == CjkPolicy::OnlyCjk && !info.hasCjk)
                return false;
            if (p.cjk == CjkPolicy::NoCjk && info.hasCjk)
                return false;
        }
    }

    // ③ 排除文本：命中即剔除 —— **必须排在包含之前**，两者同时命中时以排除为准
    if (p.hasExcludes && line.find(p.excludes) != std::string_view::npos)
        return false;

    // ④ 包含文本：非空时必须命中（空行因此被剔除，符合直觉）
    if (p.hasContains && line.find(p.contains) == std::string_view::npos)
        return false;

    return true;
}

} // namespace

bool DictFilterEngine::pass(std::string_view line, const FilterOptions& opts)
{
    if (opts.autoToUtf8) {
        const std::string utf8 = dicttext::ensureUtf8(line);
        return passPrepared(utf8, prepare(opts));
    }
    return passPrepared(line, prepare(opts));
}

QString DictFilterEngine::validate(const FilterOptions& opts)
{
    if (opts.writeTarget == WriteTarget::OutputDir && opts.outputDir.empty())
        return QStringLiteral("输出目录不能为空");
    if (opts.minLength < 0 || opts.maxLength < 0)
        return QStringLiteral("长度不能为负");
    if (opts.minLength > opts.maxLength)
        return QStringLiteral("最小长度不能大于最大长度");
    return {};
}

FilterEstimate DictFilterEngine::estimate(const std::vector<SourceFile>& files,
                                          const FilterOptions& opts,
                                          std::size_t sampleBytesPerFile,
                                          std::size_t maxSampledFiles)
{
    FilterEstimate est;
    const Prepared p = prepare(opts);
    std::uint64_t totalBytes = 0;
    for (const auto& sf : files)
        totalBytes += sf.size;

    std::uint64_t sampledLines = 0;
    std::uint64_t sampledKept = 0;
    std::size_t taken = 0;
    for (const auto& sf : files) {
        if (taken >= maxSampledFiles)
            break;
        ++taken;
        DictLineReader reader(sf.src);
        if (!reader.isOpen())
            continue;
        std::size_t read = 0;
        while (auto line = reader.next()) {
            ++sampledLines;
            const std::string lineContent = opts.autoToUtf8 ? dicttext::ensureUtf8(*line) : std::string(*line);
            if (passPrepared(lineContent, p))
                ++sampledKept;
            read += line->size() + 1;
            if (read >= sampleBytesPerFile)
                break;
        }
        est.sampledBytes += reader.lineCount() > 0 ? read : 0;
    }

    est.passRate = sampledLines > 0 ? double(sampledKept) / double(sampledLines) : 1.0;
    const double avgLineBytes =
        sampledLines > 0 ? double(est.sampledBytes) / double(sampledLines) : 10.0;
    est.estimatedLines = avgLineBytes > 0 ? std::uint64_t(double(totalBytes) / avgLineBytes) : 0;
    est.estimatedKept = std::uint64_t(double(est.estimatedLines) * est.passRate);
    return est;
}

FilterReport DictFilterEngine::run(const std::vector<SourceFile>& files,
                                   const FilterOptions& opts,
                                   const std::function<void(int, std::uint64_t, std::uint64_t)>& progress,
                                   const std::function<bool()>& isCancelled)
{
    FilterReport report;
    if (const QString err = validate(opts); !err.isEmpty()) {
        report.error = err;
        return report;
    }

    const std::size_t n = files.size();
    const bool inPlace = opts.writeTarget == WriteTarget::InPlace;

    std::uint64_t totalBytes = 0;
    for (const auto& sf : files)
        totalBytes += sf.size;

    // 处理顺序 = 勾选顺序（与 expand() 返回顺序一致）
    std::vector<std::size_t> order(n);
    std::iota(order.begin(), order.end(), 0);
    const auto outPaths = dictio::allocateOutputPaths(files, order, opts.outputDir, inPlace,
                                                      &report.warnings);

    const Prepared p = prepare(opts);
    std::uint64_t doneBytes = 0;
    std::uint64_t totalLines = 0;
    std::uint64_t keptLines = 0;
    std::uint64_t removedLines = 0;

    const auto pct = [&](std::uint64_t done) {
        return totalBytes > 0 ? int(done * 100 / totalBytes) : 0;
    };

    for (std::size_t oi = 0; oi < n; ++oi) {
        if (dictio::cancelledOf(isCancelled)) {
            report.cancelled = true;
            report.error = QStringLiteral("已取消");
            report.totalLines = totalLines;
            report.keptLines = keptLines;
            report.removedLines = removedLines;
            return report;  // 已完成文件的结果保留在 report.results 里
        }
        const std::size_t i = order[oi];
        const auto& sf = files[i];
        FileResult fr;
        fr.sourcePath = PathUtils::toQString(sf.src);
        fr.outputPath = PathUtils::toQString(outPaths[i]);
        fr.inBytes = sf.size;

        DictLineReader reader(sf.src);
        if (!reader.isOpen()) {
            fr.status = QStringLiteral("读取失败");
            report.results.push_back(fr);
            report.warnings.push_back(QStringLiteral("无法读取：") + fr.sourcePath);
            // 读不出来的文件按 0 字节计入进度，避免进度条卡住
            doneBytes += sf.size;
            dictio::reportProgress(progress, pct(doneBytes), keptLines, totalLines);
            continue;
        }

        bool cancelledHere = false;
        std::uint64_t outBytes = 0;
        std::string errMsg;
        const bool ok = dictio::writeAtomically(outPaths[i],
                                               [&](std::ofstream& out) {
                while (auto line = reader.next()) {
                    ++fr.total;
                    const std::string lineContent = opts.autoToUtf8 ? dicttext::ensureUtf8(*line) : std::string(*line);
                    if (passPrepared(lineContent, p)) {
                        out.write(lineContent.data(), static_cast<std::streamsize>(lineContent.size()));
                        out.put('\n');
                        outBytes += std::uint64_t(lineContent.size()) + 1;
                        ++fr.kept;
                    } else {
                        ++fr.removed;
                    }
                    // 每 4096 行查一次取消：dictio::writeAtomically 的约定是
                    // produce 返回 false 即回滚（含删除 .part），取消走这条路。
                    if ((fr.total & 0xFFFu) == 0 && dictio::cancelledOf(isCancelled)) {
                        cancelledHere = true;
                        out.flush();
                        // InPlace 时 finalPath == 源文件：必须先关读句柄，
                        // 否则外层 writeAtomically 的 rename/remove 因源文件被占用而失败
                        // （见 DictIo.h 约定 #2，与 DedupEngine 同法）。
                        reader.close();
                        return false;
                    }
                }
                out.flush();
                // 同上：正常完成也要先关读句柄再 rename（InPlace 覆盖源文件）。
                reader.close();
                return true;
            },
                                               &errMsg);

        // 覆盖原文件时必须先关掉读句柄，否则 Windows 上 remove(part→src) 失败
        reader.close();

        if (!ok) {
            if (cancelledHere) {
                report.cancelled = true;
                report.error = QStringLiteral("已取消");
                totalLines += fr.total;
                keptLines += fr.kept;
                removedLines += fr.removed;
                report.results.push_back(fr);
                break;
            }
            fr.status = QStringLiteral("写入失败：") + QString::fromStdString(errMsg);
            report.warnings.push_back(fr.status);
            totalLines += fr.total;
            keptLines += fr.kept;
            removedLines += fr.removed;
            report.results.push_back(fr);
            continue;
        }

        fr.outBytes = outBytes;
        fr.status = QStringLiteral("完成");
        totalLines += fr.total;
        keptLines += fr.kept;
        removedLines += fr.removed;
        doneBytes += sf.size;
        report.results.push_back(fr);
        dictio::reportProgress(progress, pct(doneBytes), keptLines, totalLines);
    }

    if (report.cancelled) {
        report.totalLines = totalLines;
        report.keptLines = keptLines;
        report.removedLines = removedLines;
        return report;
    }

    report.ok = true;
    report.totalLines = totalLines;
    report.keptLines = keptLines;
    report.removedLines = removedLines;
    dictio::reportProgress(progress, 100, keptLines, totalLines);
    return report;
}

} // namespace wifitools