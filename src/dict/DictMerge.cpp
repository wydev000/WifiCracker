#include "DictMerge.h"
#include "DictIo.h"
#include "DictLineReader.h"
#include "DictText.h"
#include "../utils/PathUtils.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <numeric>

namespace wifitools {

namespace {

namespace fs = std::filesystem;

} // namespace

QString DictMergeEngine::validate(const MergeOptions& opts)
{
    if (opts.outputDir.empty())
        return QStringLiteral("输出目录不能为空");
    if (!PathUtils::isSafeFileName(PathUtils::toQString(opts.mergedFileName)))
        return QStringLiteral("合并文件名不合法");
    return {};
}

MergeReport DictMergeEngine::run(const std::vector<SourceFile>& files,
                                 const MergeOptions& opts,
                                 const std::function<void(int, std::uint64_t, std::uint64_t)>& progress,
                                 const std::function<bool()>& isCancelled)
{
    MergeReport report;
    if (const QString err = validate(opts); !err.isEmpty()) {
        report.error = err;
        return report;
    }

    std::uint64_t totalBytes = 0;
    for (const auto& sf : files)
        totalBytes += sf.size;

    const fs::path outPath = opts.outputDir / opts.mergedFileName;
    report.output = outPath;

    std::uint64_t doneBytes = 0;
    bool cancelledHere = false;
    std::string errMsg;

    // 单遍：所有源按勾选顺序依次读进同一个输出流。
    // ⚠️ 与过滤不同，合并**不需要**先统计任何东西 —— 一个输出流写到底即可。
    const bool ok = dictio::writeAtomically(outPath,
                                            [&](std::ofstream& out) {
        for (const auto& sf : files) {
            MergeItem item;
            item.sourcePath = PathUtils::toQString(sf.src);

            DictLineReader reader(sf.src);
            if (!reader.isOpen()) {
                item.status = QStringLiteral("读取失败");
                report.warnings.push_back(QStringLiteral("无法读取：") + item.sourcePath);
                report.items.push_back(item);
                continue;
            }
            while (auto line = reader.next()) {
                const std::string lineContent = opts.autoToUtf8 ? dicttext::ensureUtf8(*line) : std::string(*line);
                out.write(lineContent.data(), static_cast<std::streamsize>(lineContent.size()));
                out.put('\n');
                ++item.lines;
                item.bytes += std::uint64_t(lineContent.size()) + 1;
                if ((item.lines & 0xFFFu) == 0 && dictio::cancelledOf(isCancelled)) {
                    cancelledHere = true;
                    item.status = QStringLiteral("已取消");
                    report.items.push_back(item);
                    out.flush();
                    return false;
                }
            }
            item.status = QStringLiteral("完成");
            report.items.push_back(item);

            doneBytes += sf.size;
            const int pct = totalBytes > 0 ? int(doneBytes * 100 / totalBytes) : 100;
            dictio::reportProgress(progress, pct, item.lines, totalBytes);
        }
        out.flush();
        return true;
    },
                                            &errMsg);

    // 汇总每个源的字节（结果表用；与写出的行数口径一致：len+1）
    for (const auto& item : report.items) {
        report.totalLines += item.lines;
        report.totalBytes += item.bytes;
    }

    if (!ok) {
        if (cancelledHere) {
            report.cancelled = true;
            report.error = QStringLiteral("已取消");
            return report;
        }
        report.error = QString::fromStdString(errMsg.empty() ? std::string("合并失败") : errMsg);
        return report;
    }

    report.ok = true;
    dictio::reportProgress(progress, 100, report.totalLines, totalBytes);
    return report;
}

} // namespace wifitools