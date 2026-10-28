// NOMINMAX 必须在所有 include 之前：Qt 头（QString 等）在 Windows 上会间接
// 引入 windows.h，若其 min/max 宏先展开会污染下文的 std::min/std::max。
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#endif

#include "DictSplit.h"
#include "DictIo.h"
#include "DictLineReader.h"
#include "DictText.h"
#include "../utils/PathUtils.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>

namespace wifitools {

namespace {
namespace fs = std::filesystem;

int digitsOf(std::uint64_t n)
{
    int d = 1;
    while (n >= 10) {
        ++d;
        n /= 10;
    }
    return d;
}

std::string zeroPad(std::uint64_t n, int width)
{
    std::string s = std::to_string(n);
    if (static_cast<int>(s.size()) < width)
        s.insert(s.begin(), static_cast<std::size_t>(width - static_cast<int>(s.size())), '0');
    return s;
}

bool renamePartToFinal(const fs::path& finalPath, std::string* errMsg)
{
    fs::path part = finalPath;
    part += ".part";
    std::error_code ec;
    fs::rename(part, finalPath, ec);
    if (ec) {
        // Windows 上目标已存在时 rename 失败：删掉再搬（同卷内仍是快速操作）
        fs::remove(finalPath, ec);
        fs::rename(part, finalPath, ec);
        if (ec) {
            fs::remove(part, ec);
            if (errMsg)
                *errMsg = "无法替换目标文件";
            return false;
        }
    }
    return true;
}

} // namespace

QString DictSplitEngine::validate(const SplitOptions& opts)
{
    if (opts.outputDir.empty())
        return QStringLiteral("输出目录不能为空");
    if (opts.mode == SplitMode::ByCount) {
        if (opts.partCount < 1 || opts.partCount > 10000)
            return QStringLiteral("份数需在 1–10000 之间");
    } else {
        if (opts.partSizeBytes == 0)
            return QStringLiteral("每份大小需大于 0");
    }
    return {};
}

std::vector<fs::path> DictSplitEngine::partNames(const SourceFile& sf,
                                                 const SplitOptions& opts,
                                                 int n)
{
    std::vector<fs::path> out;
    if (n <= 0)
        return out;
    const int width = std::max(3, digitsOf(static_cast<std::uint64_t>(n)));
    fs::path relParent;
    std::string stem;
    std::string ext;
    if (!sf.rel.empty()) {
        relParent = sf.rel.parent_path();
        stem = sf.rel.stem().string();
        ext = sf.rel.extension().string();
    } else {
        stem = sf.src.stem().string();
        ext = sf.src.extension().string();
    }
    if (stem.empty())
        stem = sf.src.stem().string();
    out.reserve(static_cast<std::size_t>(n));
    for (int i = 1; i <= n; ++i) {
        const std::string name = stem + "_part" + zeroPad(static_cast<std::uint64_t>(i), width) + ext;
        out.push_back(opts.outputDir / relParent / name);
    }
    return out;
}

SplitEstimate DictSplitEngine::estimate(const std::vector<SourceFile>& files,
                                        const SplitOptions& opts)
{
    SplitEstimate est;
    for (const auto& sf : files)
        est.totalBytes += sf.size;
    if (opts.mode == SplitMode::ByCount) {
        const std::uint64_t pc = opts.partCount > 0 ? static_cast<std::uint64_t>(opts.partCount) : 0;
        est.estimatedParts = pc * static_cast<std::uint64_t>(files.size());
        est.totalLines = 0; // 未知：需数行遍
        est.needsTwoPass = true;
    } else {
        const std::uint64_t bpp = opts.partSizeBytes == 0 ? 1 : opts.partSizeBytes;
        std::uint64_t parts = 0;
        for (const auto& sf : files) {
            std::uint64_t p = (sf.size + bpp - 1) / bpp;
            if (p == 0)
                p = 1; // 空文件也占 1 片
            parts += p;
        }
        est.estimatedParts = parts;
        est.totalLines = 0;
        est.needsTwoPass = false;
    }
    return est;
}

SplitReport DictSplitEngine::run(const std::vector<SourceFile>& files,
                                 const SplitOptions& opts,
                                 const std::function<void(int, std::uint64_t, std::uint64_t)>& progress,
                                 const std::function<bool()>& isCancelled)
{
    SplitReport report;
    if (const QString err = validate(opts); !err.isEmpty()) {
        report.error = err;
        return report;
    }

    // 分片数护栏：estimate 先算，run 入口再查一次
    const SplitEstimate est = estimate(files, opts);
    if (est.estimatedParts > 50000) {
        report.error = QStringLiteral("每份大小过小，预计产生 %1 个文件，请调大每份大小")
                           .arg(est.estimatedParts);
        return report;
    }
    if (est.estimatedParts > 10000)
        report.warnings.push_back(QStringLiteral("分片数较多（>10000），输出文件较多"));

    std::uint64_t totalBytesAll = 0;
    for (const auto& sf : files)
        totalBytesAll += sf.size;
    std::uint64_t doneBytesAll = 0;
    std::uint64_t totalLinesAll = 0;
    std::uint64_t totalBytesOutAll = 0;

    const auto globalPct = [&](std::uint64_t done) {
        return totalBytesAll > 0 ? int(done * 100 / totalBytesAll) : 100;
    };

    for (std::size_t fi = 0; fi < files.size(); ++fi) {
        if (dictio::cancelledOf(isCancelled)) {
            report.cancelled = true;
            report.error = QStringLiteral("已取消");
            return report;
        }
        const auto& sf = files[fi];
        const fs::path srcPath = sf.src;
        SplitFileResult fr;
        fr.sourcePath = PathUtils::toQString(srcPath);

        if (opts.mode == SplitMode::ByCount) {
            // —— 数行遍（进度 0–50%）——
            DictLineReader counter(srcPath);
            if (!counter.isOpen()) {
                fr.status = QStringLiteral("读取失败");
                report.warnings.push_back(QStringLiteral("无法读取：") + fr.sourcePath);
                report.results.push_back(fr);
                doneBytesAll += sf.size;
                dictio::reportProgress(progress, globalPct(doneBytesAll), totalLinesAll, totalBytesOutAll);
                continue;
            }
            std::uint64_t total = 0;
            bool cancelledCounting = false;
            while (counter.next()) {
                ++total;
                if ((total & 0xFFFu) == 0 && dictio::cancelledOf(isCancelled)) {
                    cancelledCounting = true;
                    break;
                }
            }
            counter.close();
            if (cancelledCounting) {
                fr.status = QStringLiteral("已取消");
                report.results.push_back(fr);
                report.cancelled = true;
                report.error = QStringLiteral("已取消");
                return report;
            }
            dictio::reportProgress(progress,
                totalBytesAll > 0
                    ? int((doneBytesAll * 100 + sf.size * 50) / totalBytesAll)
                    : 50,
                totalLinesAll, totalBytesOutAll);

            const std::uint64_t pc = static_cast<std::uint64_t>(opts.partCount);
            const std::uint64_t perPart = total == 0 ? 1 : (total + pc - 1) / pc;
            const std::uint64_t actualParts = total == 0 ? 1 : (total + perPart - 1) / perPart;
            const int nParts = static_cast<int>(actualParts);
            const auto names = partNames(sf, opts, nParts);

            // —— 写出遍（进度 50–100%），单句柄顺序写 ——
            DictLineReader reader(srcPath);
            if (!reader.isOpen()) {
                fr.status = QStringLiteral("读取失败");
                report.warnings.push_back(QStringLiteral("无法读取：") + fr.sourcePath);
                report.results.push_back(fr);
                doneBytesAll += sf.size;
                dictio::reportProgress(progress, globalPct(doneBytesAll), totalLinesAll, totalBytesOutAll);
                continue;
            }
            std::uint64_t written = 0;
            bool writeCancelled = false;
            bool writeFailed = false;
            std::string failMsg;
            for (int p = 0; p < nParts; ++p) {
                const fs::path& finalPath = names[static_cast<std::size_t>(p)];
                std::error_code ec;
                fs::create_directories(finalPath.parent_path(), ec);
                fs::path partPath = finalPath;
                partPath += ".part";
                std::ofstream out(partPath, std::ios::binary | std::ios::trunc);
                if (!out) {
                    writeFailed = true;
                    failMsg = "无法写入文件";
                    break;
                }
                const std::uint64_t budget = (p == nParts - 1)
                    ? (total - written) // 最后一片兜底（total==0 时为 0 → 空文件）
                    : perPart;
                std::uint64_t inPart = 0;
                SplitPart sp;
                sp.path = finalPath;
                while (inPart < budget) {
                    auto line = reader.next();
                    if (!line)
                        break;
                    if ((written & 0xFFFu) == 0 && dictio::cancelledOf(isCancelled)) {
                        writeCancelled = true;
                        break;
                    }
                    const std::string lineContent = opts.autoToUtf8 ? dicttext::ensureUtf8(*line) : std::string(*line);
                    out.write(lineContent.data(), static_cast<std::streamsize>(lineContent.size()));
                    out.put('\n');
                    const std::uint64_t wb = std::uint64_t(lineContent.size()) + 1;
                    sp.lines += 1;
                    sp.bytes += wb;
                    ++inPart;
                    ++written;
                    totalBytesOutAll += wb;
                    if ((written & 0xFFFu) == 0) {
                        const std::uint64_t frac = total > 0 ? written * sf.size / total : sf.size;
                        dictio::reportProgress(progress,
                            totalBytesAll > 0
                                ? int((doneBytesAll * 100 + sf.size * 50 + frac * 50) / totalBytesAll)
                                : 100,
                            totalLinesAll + written, totalBytesOutAll);
                    }
                }
                out.flush();
                const bool flushOk = static_cast<bool>(out);
                out.close();
                if (writeCancelled) {
                    std::error_code rec;
                    fs::remove(partPath, rec);
                    break;
                }
                if (!flushOk) {
                    std::error_code rec;
                    fs::remove(partPath, rec);
                    writeFailed = true;
                    failMsg = "写入失败（磁盘满？）";
                    break;
                }
                if (!renamePartToFinal(finalPath, nullptr)) {
                    writeFailed = true;
                    failMsg = "无法替换目标文件";
                    break;
                }
                fr.parts.push_back(sp);
                fr.totalLines += sp.lines;
                fr.totalBytes += sp.bytes;
            }
            reader.close();
            if (writeCancelled) {
                fr.status = QStringLiteral("已取消");
                report.results.push_back(fr);
                report.cancelled = true;
                report.error = QStringLiteral("已取消");
                return report;
            }
            if (writeFailed) {
                fr.status = QStringLiteral("写入失败：") + QString::fromStdString(failMsg);
                report.warnings.push_back(fr.status);
                report.results.push_back(fr);
                report.error = QString::fromStdString(failMsg);
                return report;
            }
            fr.status = QStringLiteral("完成");
            totalLinesAll += total;
            report.results.push_back(fr);
            doneBytesAll += sf.size;
            dictio::reportProgress(progress, globalPct(doneBytesAll), totalLinesAll, totalBytesOutAll);
        } else {
            // —— BySize 单遍：单句柄顺序写 ——
            DictLineReader reader(srcPath);
            if (!reader.isOpen()) {
                fr.status = QStringLiteral("读取失败");
                report.warnings.push_back(QStringLiteral("无法读取：") + fr.sourcePath);
                report.results.push_back(fr);
                doneBytesAll += sf.size;
                dictio::reportProgress(progress, globalPct(doneBytesAll), totalLinesAll, totalBytesOutAll);
                continue;
            }
            const std::uint64_t limit = opts.partSizeBytes;
            std::uint64_t oversizeLines = 0;
            std::uint64_t fileLines = 0;
            std::uint64_t fileBytes = 0;
            std::vector<SplitPart> landed;
            std::ofstream out;
            fs::path curFinal;
            std::uint64_t curBytes = 0;
            std::uint64_t curLines = 0;
            int partIdx = 0;
            bool writeCancelled = false;
            bool writeFailed = false;
            std::string failMsg;

            // 预计算分片名：按字节估算上界，避免中途改名；超了就追加
            // 为保持命名稳定（part001…连续），先按 estimate 上界生成，写超了再延展。
            std::uint64_t bound = limit == 0 ? 1 : (sf.size + limit - 1) / limit;
            if (bound == 0)
                bound = 1;
            // bound 可能很大（护栏已拦 50000），逐个生成名
            std::vector<fs::path> names;
            names.reserve(static_cast<std::size_t>(std::min<std::uint64_t>(bound, 50001)));
            {
                // 用足够大的 n 生成前缀名：先按 bound 生成，不够再补
                SourceFile tmp = sf;
                // partNames 需要 n 定宽；bound 定宽即可（实际只会更少或略多）
                names = partNames(sf, opts, static_cast<int>(bound));
            }

            const auto finalNameFor = [&](int idx) -> fs::path {
                if (idx < static_cast<int>(names.size()))
                    return names[static_cast<std::size_t>(idx)];
                // 超出预估：沿用已生成名的宽度（names 非空时取首名数字段宽），
                // 避免与预生成名宽窄混排（part001 混 part1001）。
                int width = 3;
                if (!names.empty()) {
                    const std::string first = names.front().filename().string();
                    const auto pos = first.find("_part");
                    if (pos != std::string::npos) {
                        std::size_t e = pos + 5;
                        while (e < first.size()
                               && first[e] >= '0' && first[e] <= '9')
                            ++e;
                        width = static_cast<int>(e - (pos + 5));
                        if (width < 3)
                            width = 3;
                    }
                } else {
                    width = std::max(3, digitsOf(static_cast<std::uint64_t>(idx + 2)));
                }
                fs::path relParent;
                std::string stem, ext;
                if (!sf.rel.empty()) {
                    relParent = sf.rel.parent_path();
                    stem = sf.rel.stem().string();
                    ext = sf.rel.extension().string();
                } else {
                    stem = srcPath.stem().string();
                    ext = srcPath.extension().string();
                }
                if (stem.empty())
                    stem = srcPath.stem().string();
                return opts.outputDir / relParent
                     / (stem + "_part" + zeroPad(static_cast<std::uint64_t>(idx + 1), width) + ext);
            };

            const auto openPart = [&](const fs::path& finalP) -> bool {
                std::error_code ec;
                fs::create_directories(finalP.parent_path(), ec);
                fs::path pp = finalP;
                pp += ".part";
                out.open(pp, std::ios::binary | std::ios::trunc);
                return static_cast<bool>(out);
            };
            const auto closeAndLand = [&](const fs::path& finalP, std::uint64_t lines,
                                          std::uint64_t bytes) -> bool {
                out.flush();
                const bool okFlush = static_cast<bool>(out);
                out.close();
                if (!okFlush) {
                    std::error_code rec;
                    fs::path pp = finalP;
                    pp += ".part";
                    fs::remove(pp, rec);
                    return false;
                }
                if (!renamePartToFinal(finalP, nullptr))
                    return false;
                SplitPart sp;
                sp.path = finalP;
                sp.lines = lines;
                sp.bytes = bytes;
                landed.push_back(sp);
                return true;
            };

            curFinal = finalNameFor(0);
            if (!openPart(curFinal)) {
                writeFailed = true;
                failMsg = "无法写入文件";
            } else {
                while (auto line = reader.next()) {
                    if ((fileLines & 0xFFFu) == 0 && dictio::cancelledOf(isCancelled)) {
                        writeCancelled = true;
                        break;
                    }
                    const std::string lineContent = opts.autoToUtf8 ? dicttext::ensureUtf8(*line) : std::string(*line);
                    const std::uint64_t lb = std::uint64_t(lineContent.size()) + 1;
                    if (lb > limit)
                        ++oversizeLines;
                    if (curLines >= 1 && curBytes + lb > limit) {
                        if (!closeAndLand(curFinal, curLines, curBytes)) {
                            writeFailed = true;
                            failMsg = "无法替换目标文件";
                            break;
                        }
                        ++partIdx;
                        if (partIdx >= 50000) {
                            writeFailed = true;
                            failMsg = "每份大小过小，预计产生大量文件，请调大每份大小";
                            break;
                        }
                        curFinal = finalNameFor(partIdx);
                        curBytes = 0;
                        curLines = 0;
                        if (!openPart(curFinal)) {
                            writeFailed = true;
                            failMsg = "无法写入文件";
                            break;
                        }
                    }
                    out.write(lineContent.data(), static_cast<std::streamsize>(lineContent.size()));
                    out.put('\n');
                    curBytes += lb;
                    ++curLines;
                    ++fileLines;
                    fileBytes += lb;
                    totalBytesOutAll += lb;
                    if ((fileLines & 0xFFFu) == 0) {
                        const std::uint64_t approx = std::min(fileBytes, sf.size);
                        dictio::reportProgress(progress,
                            totalBytesAll > 0
                                ? int((doneBytesAll * 100 + approx * 100) / totalBytesAll)
                                : 100,
                            totalLinesAll + fileLines, totalBytesOutAll);
                    }
                }
            }
            if (writeCancelled) {
                out.close();
                std::error_code rec;
                fs::path pp = curFinal;
                pp += ".part";
                fs::remove(pp, rec);
                reader.close();
                fr.parts = landed;
                fr.totalLines = fileLines;
                fr.totalBytes = fileBytes;
                fr.status = QStringLiteral("已取消");
                report.results.push_back(fr);
                report.cancelled = true;
                report.error = QStringLiteral("已取消");
                return report;
            }
            if (!writeFailed) {
                if (!closeAndLand(curFinal, curLines, curBytes)) {
                    writeFailed = true;
                    failMsg = "无法替换目标文件";
                }
            } else {
                out.close();
                std::error_code rec;
                fs::path pp = curFinal;
                pp += ".part";
                fs::remove(pp, rec);
            }
            reader.close();
            if (writeFailed) {
                fr.parts = landed; // 已落盘的保留
                fr.totalLines = fileLines;
                fr.totalBytes = fileBytes;
                fr.status = QStringLiteral("写入失败：") + QString::fromStdString(failMsg);
                report.warnings.push_back(fr.status);
                report.results.push_back(fr);
                report.error = QString::fromStdString(failMsg);
                return report;
            }
            if (oversizeLines > 0)
                report.warnings.push_back(
                    QStringLiteral("有 %1 行超过每份大小，已各自独占一片").arg(oversizeLines));
            fr.parts = landed;
            fr.totalLines = fileLines;
            fr.totalBytes = fileBytes;
            fr.status = QStringLiteral("完成");
            totalLinesAll += fileLines;
            report.results.push_back(fr);
            doneBytesAll += sf.size;
            dictio::reportProgress(progress, globalPct(doneBytesAll), totalLinesAll, totalBytesOutAll);
        }
    }

    report.ok = true;
    dictio::reportProgress(progress, 100, totalLinesAll, totalBytesOutAll);
    return report;
}

} // namespace wifitools
