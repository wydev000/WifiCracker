#include "PacketFilterEngine.h"

#include "PacketConvertEngine.h"

#include <QRegularExpression>

#include "../capture/Dot11Parser.h"
#include "../capture/PcapReader.h"
#include "../capture/RadiotapParser.h"
#include "../dict/DictIo.h"
#include "../filter/RanApExcluder.h"
#include "../utils/PathUtils.h"

namespace wifitools::packet {

namespace fs = std::filesystem;
using capture::CaptureFormat;

namespace {

fs::path toFsPath(const std::string& utf8)
{
    return PathUtils::toPath(QString::fromUtf8(utf8.data(), static_cast<qsizetype>(utf8.size())));
}

std::uint64_t fileSizeOf(const fs::path& p)
{
    std::error_code ec;
    const auto s = fs::file_size(p, ec);
    return ec ? 0 : static_cast<std::uint64_t>(s);
}

/// RawPacket → PacketInfo：radiotap 头剥离后按 802.11 解析，信号/频率/时间/长度回填。
/// 非 802.11 linktype（抓包三件套里混入以太网等）→ frameType "Unknown"，默认保留。
capture::PacketInfo infoFromPacket(const capture::RawPacket& pkt)
{
    using namespace capture;
    PacketInfo info;
    if (pkt.linktype == kDltIeee80211Radio) {
        if (const auto rt = parseRadiotap(pkt.data);
            rt && rt->headerLen < pkt.data.size()) {
            info = parseDot11(pkt.data.data() + rt->headerLen,
                              pkt.data.size() - rt->headerLen, pkt.linktype);
        } else {
            info.frameType = "Unknown";
        }
    } else if (pkt.linktype == kDltIeee80211) {
        info = parseDot11(pkt.data.data(), pkt.data.size(), pkt.linktype);
    } else {
        info.frameType = "Unknown";
    }
    info.rssiDbm = pkt.rssiDbm;
    info.freqMhz = pkt.freqMhz.value_or(0);
    info.channel = freqToChannel(info.freqMhz);
    info.timestampUs = pkt.timestampUs;
    info.len = pkt.caplen;
    return info;
}

/// 第一遍：建 BSSID→ESSID 映射（beacon/probe-resp），顺带数总包数。
std::unordered_map<std::string, std::string>
buildEssidMap(const fs::path& src, std::uint64_t& totalOut)
{
    std::unordered_map<std::string, std::string> map;
    totalOut = 0;
    capture::PcapReader reader(src);
    if (!reader.isOpen())
        return map;
    while (auto pkt = reader.next()) {
        ++totalOut;
        const capture::PacketInfo info = infoFromPacket(*pkt);
        if (info.isBeacon && !info.bssid.empty() && !info.essid.empty()
            && !map.contains(info.bssid))
            map.emplace(info.bssid, info.essid);
    }
    return map;
}

} // namespace

bool PacketFilterEngine::pass(const capture::PacketInfo& info,
                               const PacketFilterOptions& opts,
                               const std::unordered_map<std::string, std::string>& essidByBssid,
                               bool& noSignalKeptOut,
                               bool& unknownEssidKeptOut)
{
    noSignalKeptOut = false;
    unknownEssidKeptOut = false;

    // BSSID 白名单（大小写/冒号不敏感，经 RanApExcluder::normalizeMac）。
    if (!opts.bssids.empty()) {
        const std::string pktMac = RanApExcluder::normalizeMac(info.bssid);
        bool hit = false;
        for (const auto& b : opts.bssids) {
            if (pktMac == RanApExcluder::normalizeMac(b)) {
                hit = true;
                break;
            }
        }
        if (!hit)
            return false;
    }
    // ESSID / 名称关键字（大小写不敏感子串；建不出映射默认保留并计数）。
    if (!opts.essidKey.isEmpty()) {
        const auto it = info.bssid.empty() ? essidByBssid.end()
                                            : essidByBssid.find(info.bssid);
        if (it == essidByBssid.end()) {
            if (!info.essid.empty()) {
                const QString essid = QString::fromStdString(info.essid);
                if (!essid.contains(opts.essidKey, Qt::CaseInsensitive))
                    return false;
            } else {
                unknownEssidKeptOut = true;
            }
        } else {
            const QString essid =
                QString::fromUtf8(it->second.data(),
                                  static_cast<qsizetype>(it->second.size()));
            if (!essid.contains(opts.essidKey, Qt::CaseInsensitive))
                return false;
        }
    }
    // 最小信号：只丢"有信号且弱于阈值"的包，无信号包保留并计数。
    if (opts.minDbm.has_value()) {
        if (info.rssiDbm.has_value()) {
            if (*info.rssiDbm < *opts.minDbm)
                return false;
        } else {
            noSignalKeptOut = true;
        }
    }
    // 只留握手相关帧（EAPOL + beacon/probe）。
    if (opts.handshakeOnly && !info.handshakeRelated)
        return false;
    // 帧类型过滤（支持逗号分隔多个类型，大小写不敏感）
    if (!opts.frameType.trimmed().isEmpty()) {
        const QString ft = QString::fromStdString(info.frameType);
        const QStringList allowed = opts.frameType.split(QChar(','), Qt::SkipEmptyParts);
        bool match = false;
        for (const QString& a : allowed) {
            if (ft.contains(a.trimmed(), Qt::CaseInsensitive)) {
                match = true;
                break;
            }
        }
        if (!match)
            return false;
    }
    // 信道过滤（逗号/空格分隔，如 1, 6, 11）
    if (!opts.channelFilter.trimmed().isEmpty()) {
        if (info.channel > 0) {
            const QStringList parts = opts.channelFilter.split(QRegularExpression(QStringLiteral("[,\\s]+")), Qt::SkipEmptyParts);
            bool match = false;
            for (const QString& p : parts) {
                bool ok = false;
                const int ch = p.toInt(&ok);
                if (ok && ch == info.channel) {
                    match = true;
                    break;
                }
            }
            if (!match)
                return false;
        } else {
            return false;
        }
    }
    // 时间窗口（含端点）。
    if (opts.timeWindow
        && (info.timestampUs < opts.timeBeginUs || info.timestampUs > opts.timeEndUs))
        return false;
    return true;
}

QString PacketFilterEngine::validate(const PacketFilterOptions& opts)
{
    if (opts.inputs.empty())
        return QStringLiteral("请先添加输入文件");
    if (opts.outputDir.empty())
        return QStringLiteral("输出目录为空");

    CaptureFormat first = CaptureFormat::Unknown;
    for (const auto& in : opts.inputs) {
        const CaptureFormat f = capture::formatFromPath(in);
        if (capture::isHash(f))
            return QStringLiteral("哈希无帧结构，请用转换页");
        if (!capture::isCapture(f))
            return QStringLiteral("不支持的输入格式：") + QString::fromUtf8(in.data());
        if (first == CaptureFormat::Unknown)
            first = f;
        else if (f != first)
            return QStringLiteral("一次只能加入同一种格式，请分批过滤");
    }
    if (opts.timeWindow && opts.timeBeginUs > opts.timeEndUs)
        return QStringLiteral("时间窗口起止颠倒");
    return {};
}

PacketInspectResult PacketFilterEngine::inspect(const std::string& inputUtf8,
                                                std::size_t previewLimit)
{
    PacketInspectResult r;
    const CaptureFormat fmt = capture::formatFromPath(inputUtf8);
    if (!capture::isCapture(fmt)) {
        r.error = capture::isHash(fmt)
            ? QStringLiteral("哈希无帧结构，请用转换页")
            : QStringLiteral("不支持的输入格式");
        return r;
    }
    capture::PcapReader reader(toFsPath(inputUtf8));
    if (!reader.isOpen()) {
        r.error = QString::fromStdString(reader.error());
        return r;
    }
    std::uint64_t idx = 0;
    while (auto pkt = reader.next()) {
        ++idx;
        ++r.totalPackets;
        const capture::PacketInfo info = infoFromPacket(*pkt);
        if (info.rssiDbm.has_value()) {
            ++r.withSignal;
            if (!r.strongestDbm.has_value() || *info.rssiDbm > *r.strongestDbm) {
                r.strongestDbm = *info.rssiDbm;
                r.strongestBssid = QString::fromStdString(info.bssid);
            }
            if (!r.weakestDbm.has_value() || *info.rssiDbm < *r.weakestDbm)
                r.weakestDbm = *info.rssiDbm;
        }
        if (previewLimit == 0 || r.rows.size() < previewLimit) {
            PacketRow row;
            row.index = idx;
            row.bssid = QString::fromStdString(info.bssid);
            row.sta = QString::fromStdString(info.sta);
            row.frameType = QString::fromStdString(info.frameType);
            row.essid = QString::fromStdString(info.essid);
            row.rssiDbm = info.rssiDbm;
            row.channel = info.channel;
            row.freqMhz = info.freqMhz;
            row.timestampUs = info.timestampUs;
            row.len = info.len;
            r.rows.push_back(std::move(row));
        }
    }
    r.truncated = previewLimit > 0 && r.totalPackets > r.rows.size();
    r.ok = true;
    return r;
}

PacketFilterEstimate PacketFilterEngine::estimate(const PacketFilterOptions& opts,
                                                  std::size_t samplePacketsPerFile,
                                                  std::size_t maxSampledFiles)
{
    PacketFilterEstimate est;
    if (samplePacketsPerFile == 0)
        samplePacketsPerFile = 2000;
    std::size_t taken = 0;
    std::uint64_t sampled = 0;
    std::uint64_t sampledKept = 0;
    std::uint64_t sampledBytesAll = 0;
    std::uint64_t exactBytes = 0;
    std::uint64_t exactPackets = 0;
    std::uint64_t restBytes = 0;
    for (const auto& in : opts.inputs) {
        const fs::path p = toFsPath(in);
        const auto sz = fileSizeOf(p);
        if (taken >= maxSampledFiles) {
            restBytes += sz;
            continue;
        }
        ++taken;
        capture::PcapReader reader(p);
        if (!reader.isOpen()) {
            restBytes += sz;
            continue;
        }
        // 有界前缀：最多读前 samplePacketsPerFile 包（默认 2000/最多 20 文件），
        // 小文件读完即精确计数，大文件按文件大小外推总数；requestEstimate 跑在
        // QML 线程，全量数包会卡 UI，此处只读前缀保证不卡。
        std::unordered_map<std::string, std::string> map;
        std::uint64_t n = 0;
        std::uint64_t bytes = 0;
        bool eof = false;
        while (n < samplePacketsPerFile) {
            auto pkt = reader.next();
            if (!pkt) {
                eof = true;
                break;
            }
            const capture::PacketInfo info = infoFromPacket(*pkt);
            if (info.isBeacon && !info.bssid.empty() && !info.essid.empty()
                && !map.contains(info.bssid))
                map.emplace(info.bssid, info.essid);
            bool noSig = false, unkEssid = false;
            ++sampled;
            if (pass(info, opts, map, noSig, unkEssid))
                ++sampledKept;
            ++n;
            bytes += static_cast<std::uint64_t>(pkt->data.size()) + 32u;
        }
        if (n == 0)
            continue;
        sampledBytesAll += bytes;
        sampled += n;
        if (eof) {
            exactBytes += sz;
            exactPackets += n;
            est.estimatedPackets += n;
        } else {
            const double avg = double(bytes) / double(n);
            if (avg > 0)
                est.estimatedPackets += std::uint64_t(double(sz) / avg);
        }
    }
    if (restBytes > 0) {
        double avg = 800.0;
        if (sampled > 0 && sampledBytesAll > 0)
            avg = double(sampledBytesAll) / double(sampled);
        else if (exactPackets > 0 && exactBytes > 0)
            avg = double(exactBytes) / double(exactPackets);
        if (avg > 0)
            est.estimatedPackets += std::uint64_t(double(restBytes) / avg);
    }
    est.passRate = sampled > 0 ? double(sampledKept) / double(sampled) : 1.0;
    est.estimatedKept = std::uint64_t(double(est.estimatedPackets) * est.passRate);
    return est;
}

PacketFilterReport PacketFilterEngine::run(
    const PacketFilterOptions& opts,
    const std::function<void(int, std::uint64_t, std::uint64_t)>& progress,
    const std::function<bool()>& isCancelled)
{
    PacketFilterReport report;
    if (const QString err = validate(opts); !err.isEmpty()) {
        report.error = err;
        return report;
    }
    const auto cancelled = [&] { return isCancelled ? isCancelled() : false; };

    std::error_code ec;
    fs::create_directories(opts.outputDir, ec);

    const std::size_t n = opts.inputs.size();
    std::vector<std::uint64_t> fileSizes(n, 0);
    std::uint64_t totalBytes = 0;
    for (std::size_t i = 0; i < n; ++i) {
        fileSizes[i] = fileSizeOf(toFsPath(opts.inputs[i]));
        totalBytes += fileSizes[i];
    }

    // 输出路径分配（同名冲突加 " (2)"，沿用 DictIo 口径）。
    std::vector<fs::path> outPaths;
    {
        std::vector<SourceFile> files;
        files.reserve(n);
        std::vector<std::size_t> order(n);
        for (std::size_t i = 0; i < n; ++i) {
            order[i] = i;
            const fs::path p = toFsPath(opts.inputs[i]);
            SourceFile sf;
            sf.src = fs::absolute(p, ec);
            sf.rel = p.stem().string() + "_filtered"
                + capture::suffixFor(capture::formatFromPath(opts.inputs[i]));
            sf.size = fileSizes[i];
            files.push_back(std::move(sf));
        }
        outPaths = dictio::allocateOutputPaths(files, order, opts.outputDir,
                                               false, &report.warnings);
    }

    std::uint64_t doneBytes = 0;
    const auto pct = [&](double frac = 0.0, std::size_t cur = 0) {
        if (totalBytes == 0)
            return 100;
        const double done = double(doneBytes) + double(fileSizes[cur]) * frac;
        return int(done * 100.0 / double(totalBytes));
    };

    for (std::size_t i = 0; i < n; ++i) {
        const fs::path src = toFsPath(opts.inputs[i]);
        const QString srcQ = PathUtils::toQString(src);
        const CaptureFormat fmt = capture::formatFromPath(opts.inputs[i]);
        PacketFileResult fr;
        fr.sourcePath = srcQ;
        fr.outputPath = PathUtils::toQString(outPaths[i]);

        if (cancelled()) {
            report.cancelled = true;
            report.error = QStringLiteral("已取消");
            return report;
        }

        const std::string sniffReason = capture::sniffCaptureFile(src, fmt);
        if (!sniffReason.empty()) {
            fr.status = QStringLiteral("失败");
            fr.note = QString::fromStdString(sniffReason);
            report.results.push_back(std::move(fr));
            doneBytes += fileSizes[i];
            dictio::reportProgress(progress, pct(), report.keptPackets, report.totalPackets);
            continue;
        }

        // 第一遍：ESSID 映射 + 总包数（供进度分母）。
        std::uint64_t total = 0;
        const auto essidMap = buildEssidMap(src, total);
        fr.total = total;
        report.totalPackets += total;

        // 第二遍：判定 + 写 .part。
        const fs::path part = fs::path(outPaths[i].wstring() + L".part");
        capture::PcapReader reader(src);
        capture::PcapWriter writer;
        const bool toPcapng = (fmt == CaptureFormat::Pcapng);
        bool writerOpen = false;
        std::uint64_t done = 0;
        std::uint64_t kept = 0;
        std::uint64_t noSig = 0;
        std::uint64_t unkEssid = 0;
        std::uint64_t keptSignal = 0;
        bool ok = reader.isOpen();
        if (!ok)
            report.warnings.push_back(srcQ + QStringLiteral("：")
                                      + QString::fromStdString(reader.error()));
        bool cancelledHere = false;
        while (ok) {
            auto pkt = reader.next();
            if (!pkt)
                break;
            const capture::PacketInfo info = infoFromPacket(*pkt);
            bool noSigOne = false, unkOne = false;
            const bool keep = pass(info, opts, essidMap, noSigOne, unkOne);
            if (noSigOne)
                ++noSig;
            if (unkOne)
                ++unkEssid;
            if (keep) {
                if (info.rssiDbm.has_value())
                    ++keptSignal;
                if (!writerOpen) {
                    writerOpen = writer.open(part, toPcapng, reader.linktype(),
                                             reader.snaplen());
                    if (!writerOpen) {
                        ok = false;
                        report.warnings.push_back(
                            srcQ + QStringLiteral("：无法创建输出：")
                            + QString::fromStdString(writer.error()));
                        break;
                    }
                }
                if (!writer.write(*pkt)) {
                    ok = false;
                    report.warnings.push_back(
                        srcQ + QStringLiteral("：写入失败：")
                        + QString::fromStdString(writer.error()));
                    break;
                }
                ++kept;
            }
            ++done;
            if ((done & 0xFFu) == 0) {
                if (cancelled()) {
                    cancelledHere = true;
                    break;
                }
                dictio::reportProgress(progress,
                    pct(total > 0 ? double(done) / double(total) : 1.0, i),
                    report.keptPackets + kept, report.totalPackets);
            }
        }
        writer.close();
        if (cancelledHere || cancelled()) {
            std::error_code ec2;
            fs::remove(part, ec2);
            fr.status = QStringLiteral("已取消");
            fr.kept = kept;
            fr.withSignal = keptSignal;
            report.results.push_back(std::move(fr));
            report.cancelled = true;
            report.error = QStringLiteral("已取消");
            report.keptPackets += kept;
            report.removedPackets += (done > kept ? done - kept : 0);
            report.noSignalKept += noSig;
            report.unknownEssidKept += unkEssid;
            return report;
        }
        if (!ok) {
            std::error_code ec2;
            fs::remove(part, ec2);
            fr.status = QStringLiteral("失败");
            fr.kept = kept;
            fr.withSignal = keptSignal;
            report.results.push_back(std::move(fr));
            report.keptPackets += kept;
            report.removedPackets += (done > kept ? done - kept : 0);
            doneBytes += fileSizes[i];
            continue;
        }
        if (!writerOpen) {
            // 全被滤掉：仍写合法空容器（linktype 兜底 RADIOTAP）。
            const std::uint32_t lt = reader.linktype() != 0 ? reader.linktype() : 127u;
            if (!writer.open(part, toPcapng, lt, reader.snaplen())) {
                std::error_code ec2;
                fs::remove(part, ec2);
                fr.status = QStringLiteral("失败");
                fr.note = QStringLiteral("无法创建输出：")
                    + QString::fromStdString(writer.error());
                report.results.push_back(std::move(fr));
                doneBytes += fileSizes[i];
                continue;
            }
            writer.close();
        }
        {
            std::error_code ec2;
            fs::remove(outPaths[i], ec2);
            fs::rename(part, outPaths[i], ec2);
            if (ec2) {
                fr.status = QStringLiteral("失败");
                fr.note = QStringLiteral("改名失败：")
                    + QString::fromStdString(ec2.message());
            } else {
                fr.status = QStringLiteral("完成");
                fr.kept = kept;
                fr.withSignal = keptSignal;
                QStringList bits;
                if (unkEssid > 0)
                    bits << QStringLiteral("未知ESSID保留=%1").arg(unkEssid);
                if (noSig > 0)
                    bits << QStringLiteral("无信号保留=%1").arg(noSig);
                fr.note = bits.join(u' ');
            }
        }
        report.results.push_back(std::move(fr));
        report.keptPackets += kept;
        report.removedPackets += (done > kept ? done - kept : 0);
        report.noSignalKept += noSig;
        report.unknownEssidKept += unkEssid;
        doneBytes += fileSizes[i];
        dictio::reportProgress(progress, pct(), report.keptPackets, report.totalPackets);
    }

    report.ok = true;
    return report;
}

} // namespace wifitools::packet
