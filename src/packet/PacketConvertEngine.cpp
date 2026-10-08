#include "PacketConvertEngine.h"

#include "../capture/PcapReader.h"
#include "../dict/DictIo.h"
#include "../tools/HcxHash2Cap.h"
#include "../tools/HcxHashTool.h"
#include "../tools/PcapConverter.h"
#include "../utils/PathUtils.h"

#include <algorithm>
#include <cctype>
#include <fstream>

namespace wifitools::packet {

namespace fs = std::filesystem;
using capture::CaptureFormat;

namespace {

// 输出目标 → 标准后缀（含点）
std::string suffixForTarget(ConvertTarget t)
{
    switch (t) {
    case ConvertTarget::Pcap: return ".pcap";
    case ConvertTarget::Pcapng: return ".pcapng";
    case ConvertTarget::Cap: return ".cap";
    case ConvertTarget::Hc22000: return ".hc22000";
    case ConvertTarget::Hccapx: return ".hccapx";
    }
    return "";
}

CaptureFormat formatForTarget(ConvertTarget t)
{
    switch (t) {
    case ConvertTarget::Pcap: return CaptureFormat::Pcap;
    case ConvertTarget::Pcapng: return CaptureFormat::Pcapng;
    case ConvertTarget::Cap: return CaptureFormat::Cap;
    case ConvertTarget::Hc22000: return CaptureFormat::Hc22000;
    case ConvertTarget::Hccapx: return CaptureFormat::Hccapx;
    }
    return CaptureFormat::Unknown;
}

QString targetName(ConvertTarget t)
{
    switch (t) {
    case ConvertTarget::Pcap: return QStringLiteral("pcap");
    case ConvertTarget::Pcapng: return QStringLiteral("pcapng");
    case ConvertTarget::Cap: return QStringLiteral("cap");
    case ConvertTarget::Hc22000: return QStringLiteral("hc22000");
    case ConvertTarget::Hccapx: return QStringLiteral("hccapx");
    }
    return {};
}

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

// 文本哈希文件行数（hc22000 输入/输出计数用；近似口径：'\n' 数 + 末行修正）。
std::uint64_t countTextLines(const fs::path& p)
{
    std::ifstream in(p, std::ios::binary);
    if (!in)
        return 0;
    std::uint64_t nl = 0;
    char last = '\n';
    char buf[65536];
    bool any = false;
    while (in) {
        in.read(buf, sizeof(buf));
        const auto n = in.gcount();
        if (n <= 0)
            break;
        any = true;
        for (std::streamsize i = 0; i < n; ++i) {
            if (buf[i] == '\n')
                ++nl;
            last = buf[i];
        }
    }
    if (!any)
        return 0;
    return (last == '\n') ? nl : nl + 1;
}

constexpr std::uint64_t kHccapxRecordSize = 393;

std::uint64_t hccapxRecords(const fs::path& p)
{
    const auto s = fileSizeOf(p);
    return (s > 0 && s % kHccapxRecordSize == 0) ? s / kHccapxRecordSize : 0;
}

// 输出与输入同路径时强制改名（a.cap → a.cap 不覆盖源文件）。
fs::path guardSelfOverwrite(const fs::path& out, const fs::path& src)
{
    std::error_code ec;
    const auto a = fs::absolute(out, ec).lexically_normal();
    const auto b = fs::absolute(src, ec).lexically_normal();
    if (a != b)
        return out;
    fs::path renamed = out;
    renamed.replace_filename(out.stem().wstring() + L"_converted" + out.extension().wstring());
    return renamed;
}

} // namespace

bool convertTargetAllowed(CaptureFormat input, ConvertTarget output)
{
    // 哈希无链路层帧，不可还原 pcap/pcapng（提示"请用 cap"）；其余全开。
    if (capture::isHash(input)
        && (output == ConvertTarget::Pcap || output == ConvertTarget::Pcapng))
        return false;
    return true;
}

bool convertTargetLossy(CaptureFormat input, ConvertTarget output)
{
    if (capture::isCapture(input) && (output == ConvertTarget::Hc22000 || output == ConvertTarget::Hccapx))
        return true; // 丢 802.11/radiotap/时序
    if (capture::isHash(input) && output == ConvertTarget::Cap)
        return true; // M3 不可逆、无 radiotap/时序
    if (input == CaptureFormat::Hc22000 && output == ConvertTarget::Hccapx)
        return true; // 降级
    if (input == CaptureFormat::Hccapx && output == ConvertTarget::Hc22000)
        return true; // 升级/部分有损
    if (input == CaptureFormat::Pcapng
        && (output == ConvertTarget::Pcap || output == ConvertTarget::Cap))
        return true; // snaplen/精度/块丢弃
    return false;
}

QString convertLossyNote(CaptureFormat input, ConvertTarget output)
{
    if (capture::isCapture(input)
        && (output == ConvertTarget::Hc22000 || output == ConvertTarget::Hccapx))
        return QStringLiteral("有损：只保留握手哈希，丢弃原始 802.11 帧、radiotap 信号与时序，不可逆。");
    if (capture::isHash(input) && output == ConvertTarget::Cap)
        return QStringLiteral("有损应急导出：含 EAPOL M3 的记录无法转回；无 radiotap、无真实时序；仅供回灌验证，不做无损承诺。");
    if (input == CaptureFormat::Hc22000 && output == ConvertTarget::Hccapx)
        return QStringLiteral("降级：hccapx 已废弃，字段少于 22000，MESSAGEPAIR 按最坏值估算，可能变不可跑；仅为兼容旧工具链提供。");
    if (input == CaptureFormat::Hccapx && output == ConvertTarget::Hc22000)
        return QStringLiteral("升级/部分有损：hccapx 字段少于 22000，部分信息无法还原；仅为兼容旧工具链提供。");
    if (input == CaptureFormat::Pcapng
        && (output == ConvertTarget::Pcap || output == ConvertTarget::Cap))
        return QStringLiteral("基本无损，但多 IDB 取最小 snaplen 截断、纳秒精度降级、非 EPB 块与接口注释丢弃，计数显示 truncated/skipped。");
    if (capture::isCapture(input) && output == ConvertTarget::Pcapng)
        return QStringLiteral("正常无损搬运；源 snaplen 截断包保持截断，不补帧。");
    return {};
}

QString PacketConvertEngine::validate(const PacketConvertOptions& opts)
{
    if (opts.inputs.empty())
        return QStringLiteral("请先添加输入文件");
    if (opts.outputs.empty())
        return QStringLiteral("至少选择一种输出格式");
    if (opts.outputDir.empty())
        return QStringLiteral("输出目录为空");

    CaptureFormat first = CaptureFormat::Unknown;
    for (const auto& in : opts.inputs) {
        const CaptureFormat f = capture::formatFromPath(in);
        if (f == CaptureFormat::Unknown)
            return QStringLiteral("不支持的输入格式：") + QString::fromUtf8(in.data());
        if (first == CaptureFormat::Unknown)
            first = f;
        else if (f != first)
            return QStringLiteral("一次只能加入同一种格式，请分批转换");
    }
    for (const auto t : opts.outputs) {
        if (!convertTargetAllowed(first, t))
            return QStringLiteral("当前输入不支持输出 %1（哈希无链路层帧，请用 cap）").arg(targetName(t));
    }
    return {};
}

PacketConvertEstimate PacketConvertEngine::estimate(const PacketConvertOptions& opts,
                                                    std::size_t sampleBytesPerFile,
                                                    std::size_t maxSampledFiles)
{
    PacketConvertEstimate est;
    if (opts.inputs.empty() || opts.outputs.empty())
        return est;
    const CaptureFormat fmt = capture::formatFromPath(opts.inputs.front());
    est.fileCount = static_cast<std::uint64_t>(opts.inputs.size() * opts.outputs.size());
    for (const auto t : opts.outputs) {
        if (convertTargetLossy(fmt, t)) {
            est.hasLossy = true;
            break;
        }
    }
    for (const auto& in : opts.inputs)
        est.totalBytes += fileSizeOf(toFsPath(in));

    // 抓包输入才估包数：有界抽样（每文件前 sampleBytesPerFile 字节 worth 的包，
    // 最多 maxSampledFiles 个文件；默认 1MiB/20，与字典口径一致）。
    // requestEstimate 跑在 QML 线程（同步 Q_INVOKABLE），全量数包会卡 UI，
    // 此处只读前缀并按文件大小外推，保证 UI 不卡。
    if (!capture::isCapture(fmt))
        return est;
    if (sampleBytesPerFile == 0)
        sampleBytesPerFile = 1u << 20;
    std::uint64_t sampledBytesAll = 0;
    std::uint64_t sampledPacketsAll = 0;
    std::uint64_t exactBytes = 0;
    std::uint64_t exactPackets = 0;
    std::uint64_t restBytes = 0;
    std::size_t taken = 0;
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
        // 前缀采样：累计包体 + 单包容器开销（pcap 16 / pcapng EPB 32，取 32 保守）
        // 达到 sampleBytesPerFile 即停；小文件天然读完即精确计数。
        std::uint64_t n = 0;
        std::uint64_t bytes = 0;
        bool eof = false;
        while (bytes < sampleBytesPerFile) {
            auto pkt = reader.next();
            if (!pkt) {
                eof = true;
                break;
            }
            ++n;
            bytes += static_cast<std::uint64_t>(pkt->data.size()) + 32u;
        }
        if (n == 0) {
            // 空文件/不可读：0 包，不参与平均。
            continue;
        }
        sampledBytesAll += bytes;
        sampledPacketsAll += n;
        if (eof) {
            // 小文件已读完：精确计数。
            exactBytes += sz;
            exactPackets += n;
            est.packets += n;
        } else {
            // 大文件：按文件大小外推该文件包数。
            const double avg = double(bytes) / double(n);
            if (avg > 0)
                est.packets += std::uint64_t(double(sz) / avg);
        }
    }
    if (restBytes > 0) {
        double avg = 800.0;
        if (sampledPacketsAll > 0 && sampledBytesAll > 0)
            avg = double(sampledBytesAll) / double(sampledPacketsAll);
        else if (exactPackets > 0 && exactBytes > 0)
            avg = double(exactBytes) / double(exactPackets);
        if (avg > 0)
            est.packets += std::uint64_t(double(restBytes) / avg);
    }
    return est;
}

PacketConvertReport PacketConvertEngine::run(
    const PacketConvertOptions& opts,
    const std::function<void(int, std::uint64_t, std::uint64_t)>& progress,
    const std::function<bool()>& isCancelled)
{
    PacketConvertReport report;
    if (const QString err = validate(opts); !err.isEmpty()) {
        report.error = err;
        return report;
    }
    const auto cancelled = [&] { return isCancelled ? isCancelled() : false; };

    std::error_code ec;
    fs::create_directories(opts.outputDir, ec);

    const std::size_t n = opts.inputs.size();
    const std::size_t m = opts.outputs.size();
    const CaptureFormat inputFmt = capture::formatFromPath(opts.inputs.front());

    // 按输出目标分组分配输出路径（同名冲突加 " (2)"，沿用 DictIo 口径）。
    // outPaths[oi][i] = 第 oi 个输出、第 i 个输入的输出路径。
    std::vector<std::vector<fs::path>> outPaths(m);
    {
        std::vector<std::size_t> order(n);
        for (std::size_t i = 0; i < n; ++i)
            order[i] = i;
        for (std::size_t oi = 0; oi < m; ++oi) {
            std::vector<SourceFile> files;
            files.reserve(n);
            for (const auto& in : opts.inputs) {
                const fs::path p = toFsPath(in);
                SourceFile sf;
                sf.src = fs::absolute(p, ec);
                sf.rel = p.stem().string() + suffixForTarget(opts.outputs[oi]);
                sf.size = fileSizeOf(p);
                files.push_back(std::move(sf));
            }
            outPaths[oi] = dictio::allocateOutputPaths(files, order, opts.outputDir,
                                                        false, &report.warnings);
            for (std::size_t i = 0; i < n; ++i)
                outPaths[oi][i] = guardSelfOverwrite(outPaths[oi][i], files[i].src);
        }
    }

    const std::uint64_t totalPairs = static_cast<std::uint64_t>(n * m);
    std::uint64_t donePairs = 0;
    const auto pct = [&] {
        return totalPairs > 0 ? int(donePairs * 100 / totalPairs) : 100;
    };

    // 抓包→哈希时显示输入包数：每个源预数一遍（流式）。
    // withSignal 口径：抓包→哈希行 withSignal = 输入含信号包数（输出哈希无 radiotap，
    // 记输入侧信号规模供结果表 Tooltip 展示；哈希输入/哈希→cap 分支无 radiotap，记 0）。
    std::vector<std::uint64_t> inputPackets(n, 0);
    std::vector<std::uint64_t> inputSignals(n, 0);
    if (capture::isCapture(inputFmt)) {
        const bool needInputCount = std::any_of(opts.outputs.begin(), opts.outputs.end(),
            [](ConvertTarget t) {
                return t == ConvertTarget::Hc22000 || t == ConvertTarget::Hccapx;
            });
        if (needInputCount) {
            for (std::size_t i = 0; i < n; ++i) {
                capture::PcapReader reader(toFsPath(opts.inputs[i]));
                if (!reader.isOpen())
                    continue;
                std::uint64_t c = 0;
                while (reader.next())
                    ++c;
                inputPackets[i] = c;
                inputSignals[i] = reader.stats().withSignal;
            }
        }
    }

    for (std::size_t i = 0; i < n; ++i) {
        const fs::path src = toFsPath(opts.inputs[i]);
        const QString srcQ = PathUtils::toQString(src);

        // 单坏文件只记该文件失败（整批混合已在 validate 拦下）。
        const std::string sniffReason = capture::sniffCaptureFile(src, inputFmt);
        if (!sniffReason.empty()) {
            for (std::size_t oi = 0; oi < m; ++oi) {
                PacketFileResult fr;
                fr.sourcePath = srcQ;
                fr.outputPath = PathUtils::toQString(outPaths[oi][i]);
                fr.status = QStringLiteral("失败");
                fr.note = QString::fromStdString(sniffReason);
                report.results.push_back(std::move(fr));
                ++donePairs;
            }
            dictio::reportProgress(progress, pct(), donePairs, totalPairs);
            continue;
        }

        for (std::size_t oi = 0; oi < m; ++oi) {
            if (cancelled()) {
                report.cancelled = true;
                report.error = QStringLiteral("已取消");
                return report;
            }
            const ConvertTarget target = opts.outputs[oi];
            const fs::path dst = outPaths[oi][i];
            const fs::path part = fs::path(dst.wstring() + L".part");

            PacketFileResult fr;
            fr.sourcePath = srcQ;
            fr.outputPath = PathUtils::toQString(dst);
            const QString lossy = convertLossyNote(inputFmt, target);

            if (capture::isCapture(inputFmt)
                && (target == ConvertTarget::Pcap || target == ConvertTarget::Pcapng
                    || target == ConvertTarget::Cap)) {
                // 自研互转：原样搬运，保留 radiotap，保序。
                const bool toPcapng = (target == ConvertTarget::Pcapng);
                capture::PcapStats stats;
                const bool ok = capture::convertCaptureFile(
                    src, part, toPcapng, &stats, {},
                    [&cancelled] { return cancelled(); });
                if (cancelled()) {
                    std::error_code ec2;
                    fs::remove(part, ec2);
                    fr.status = QStringLiteral("已取消");
                    report.results.push_back(std::move(fr));
                    report.cancelled = true;
                    report.error = QStringLiteral("已取消");
                    return report;
                }
                if (ok) {
                    std::error_code ec2;
                    fs::remove(dst, ec2);
                    fs::rename(part, dst, ec2);
                    if (ec2) {
                        fr.status = QStringLiteral("失败");
                        fr.note = QStringLiteral("改名失败：")
                            + QString::fromStdString(ec2.message());
                    } else {
                        fr.status = QStringLiteral("完成");
                        fr.total = stats.packets;
                        fr.kept = stats.packets;
                        fr.withSignal = stats.withSignal;
                        QStringList bits;
                        if (!lossy.isEmpty() && convertTargetLossy(inputFmt, target))
                            bits << lossy;
                        else if (!lossy.isEmpty())
                            bits << lossy;
                        if (stats.truncated > 0 || stats.skipped > 0)
                            bits << QStringLiteral("truncated=%1 skipped=%2")
                                        .arg(stats.truncated)
                                        .arg(stats.skipped);
                        fr.note = bits.join(u' ');
                    }
                } else {
                    std::error_code ec2;
                    fs::remove(part, ec2);
                    fr.status = QStringLiteral("失败");
                    fr.note = QStringLiteral("抓包互转失败（文件可能损坏）");
                }
            } else if (capture::isCapture(inputFmt) && target == ConvertTarget::Hc22000) {
                const ConvertResult cr = PcapConverter::convert(src, part);
                if (cr.success) {
                    std::error_code ec2;
                    fs::remove(dst, ec2);
                    fs::rename(part, dst, ec2);
                    fr.status = QStringLiteral("完成");
                    fr.total = inputPackets[i];
                    fr.kept = static_cast<std::uint64_t>(cr.records.size());
                    fr.withSignal = inputSignals[i];
                    fr.note = lossy;
                } else {
                    std::error_code ec2;
                    fs::remove(part, ec2);
                    fr.status = QStringLiteral("失败");
                    fr.note = QString::fromStdString(cr.message);
                }
            } else if (capture::isCapture(inputFmt) && target == ConvertTarget::Hccapx) {
                const ConvertResult cr = PcapConverter::convertHccapx(src, part);
                if (cr.success) {
                    std::error_code ec2;
                    fs::remove(dst, ec2);
                    fs::rename(part, dst, ec2);
                    fr.status = QStringLiteral("完成");
                    fr.total = inputPackets[i];
                    fr.kept = hccapxRecords(dst);
                    fr.withSignal = inputSignals[i];
                    fr.note = lossy;
                } else {
                    std::error_code ec2;
                    fs::remove(part, ec2);
                    fr.status = QStringLiteral("失败");
                    fr.note = QString::fromStdString(cr.message);
                }
            } else if (capture::isHash(inputFmt) && target == ConvertTarget::Cap) {
                HcxHash2CapResult hr;
                if (inputFmt == CaptureFormat::Hc22000)
                    hr = HcxHash2Cap::fromHc22000(src, part);
                else
                    hr = HcxHash2Cap::fromHccapx(src, part);
                if (hr.success) {
                    std::error_code ec2;
                    fs::remove(dst, ec2);
                    fs::rename(part, dst, ec2);
                    fr.status = QStringLiteral("完成");
                    fr.total = (inputFmt == CaptureFormat::Hc22000)
                        ? countTextLines(src)
                        : hccapxRecords(src);
                    // cap 输出回数包数（pcap 容器可读）。
                    capture::PcapReader reader(dst);
                    std::uint64_t c = 0;
                    while (reader.isOpen() && reader.next())
                        ++c;
                    fr.kept = c;
                    QStringList bits{lossy};
                    if (hr.skippedM3 > 0)
                        bits << QStringLiteral("skipped(M3)=%1").arg(hr.skippedM3);
                    fr.note = bits.join(u' ');
                } else {
                    std::error_code ec2;
                    fs::remove(part, ec2);
                    fr.status = QStringLiteral("失败");
                    fr.note = QString::fromStdString(hr.message);
                }
            } else if (capture::isHash(inputFmt)
                       && (target == ConvertTarget::Hc22000 || target == ConvertTarget::Hccapx)) {
                HcxHashConvertResult hr;
                const bool to22000 = (target == ConvertTarget::Hc22000);
                if (inputFmt == CaptureFormat::Hc22000 && !to22000)
                    hr = HcxHashTool::toHccapx(src, part);
                else if (inputFmt == CaptureFormat::Hccapx && to22000)
                    hr = HcxHashTool::toHc22000(src, part);
                else {
                    // 同格式拷贝（hc22000→hc22000 / hccapx→hccapx）：直接复制，不走工具。
                    std::error_code ec2;
                    fs::copy_file(src, part, fs::copy_options::overwrite_existing, ec2);
                    hr.success = !ec2;
                    hr.inputFile = src;
                    hr.outputFile = part;
                    if (ec2)
                        hr.message = std::string("复制失败：") + ec2.message();
                }
                if (hr.success) {
                    std::error_code ec2;
                    fs::remove(dst, ec2);
                    fs::rename(part, dst, ec2);
                    fr.status = QStringLiteral("完成");
                    fr.total = (inputFmt == CaptureFormat::Hc22000)
                        ? countTextLines(src)
                        : hccapxRecords(src);
                    fr.kept = to22000 ? countTextLines(dst) : hccapxRecords(dst);
                    if (convertTargetLossy(inputFmt, target))
                        fr.note = lossy;
                } else {
                    std::error_code ec2;
                    fs::remove(part, ec2);
                    fr.status = QStringLiteral("失败");
                    fr.note = QString::fromStdString(hr.message);
                }
            } else {
                fr.status = QStringLiteral("跳过");
                fr.note = QStringLiteral("矩阵不应达此处：%1").arg(targetName(target));
            }

            report.results.push_back(std::move(fr));
            ++donePairs;
            dictio::reportProgress(progress, pct(), donePairs, totalPairs);
        }
    }

    report.ok = true;
    return report;
}

} // namespace wifitools::packet
