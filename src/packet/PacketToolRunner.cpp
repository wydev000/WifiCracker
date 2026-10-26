#include "PacketToolRunner.h"

#include "../capture/PcapReader.h"
#include "../utils/PathUtils.h"

#include <QDir>
#include <QFileInfo>

namespace wifitools {

namespace {

using capture::CaptureFormat;
using packet::ConvertTarget;

QString targetName(int t)
{
    switch (static_cast<ConvertTarget>(t)) {
    case ConvertTarget::Pcap:   return QStringLiteral("pcap");
    case ConvertTarget::Pcapng: return QStringLiteral("pcapng");
    case ConvertTarget::Cap:    return QStringLiteral("cap");
    case ConvertTarget::Hc22000: return QStringLiteral("hc22000");
    case ConvertTarget::Hccapx: return QStringLiteral("hccapx");
    }
    return QStringLiteral("?");
}

QString formatName(CaptureFormat f)
{
    switch (f) {
    case CaptureFormat::Pcap:    return QStringLiteral("pcap");
    case CaptureFormat::Pcapng:  return QStringLiteral("pcapng");
    case CaptureFormat::Cap:     return QStringLiteral("cap");
    case CaptureFormat::Hc22000: return QStringLiteral("hc22000");
    case CaptureFormat::Hccapx:  return QStringLiteral("hccapx");
    case CaptureFormat::Unknown: break;
    }
    return QStringLiteral("未知格式");
}

QString formatBytes(std::uint64_t bytes)
{
    if (bytes >= (1ULL << 30))
        return QString::number(bytes / 1073741824.0, 'f', 1) + QStringLiteral(" GB");
    if (bytes >= (1ULL << 20))
        return QString::number(bytes / 1048576.0, 'f', 1) + QStringLiteral(" MB");
    if (bytes >= (1ULL << 10))
        return QString::number(bytes / 1024.0, 'f', 1) + QStringLiteral(" KB");
    return QString::number(bytes) + QStringLiteral(" B");
}

QString formatPackets(std::uint64_t n)
{
    if (n >= 100000000ULL)
        return QString::number(n / 100000000.0, 'f', 1) + QStringLiteral(" 亿包");
    if (n >= 10000ULL)
        return QString::number(n / 10000.0, 'f', 1) + QStringLiteral(" 万包");
    return QString::number(n) + QStringLiteral(" 包");
}

bool validTarget(int t)
{
    return t >= static_cast<int>(ConvertTarget::Pcap)
        && t <= static_cast<int>(ConvertTarget::Hccapx);
}

bool validFormat(int f)
{
    return f >= static_cast<int>(CaptureFormat::Pcap)
        && f <= static_cast<int>(CaptureFormat::Hccapx);
}

} // namespace

PacketConvertRequest PacketConvertRequest::fromVariantMap(const QVariantMap& m)
{
    PacketConvertRequest r;
    if (m.contains(QStringLiteral("sourcePaths")))
        r.sourcePaths = m.value(QStringLiteral("sourcePaths")).toStringList();
    else
        r.sourcePaths = m.value(QStringLiteral("targetPaths")).toStringList();
    if (m.contains(QStringLiteral("outputDir")))
        r.outputDir = m.value(QStringLiteral("outputDir")).toString();
    const QVariantList ts = m.value(QStringLiteral("targets")).toList();
    for (const auto& t : ts) {
        const int v = t.toInt();
        if (validTarget(v) && !r.targets.contains(v))
            r.targets.append(v);
    }
    return r;
}

packet::PacketConvertOptions PacketConvertRequest::toOptions() const
{
    packet::PacketConvertOptions o;
    o.inputs.reserve(static_cast<std::size_t>(sourcePaths.size()));
    for (const auto& s : sourcePaths)
        o.inputs.push_back(s.toUtf8().toStdString());
    o.outputs.reserve(static_cast<std::size_t>(targets.size()));
    for (const int t : targets)
        o.outputs.push_back(static_cast<ConvertTarget>(t));
    if (!outputDir.isEmpty())
        o.outputDir = PathUtils::toPath(outputDir);
    return o;
}

PacketFilterRequest PacketFilterRequest::fromVariantMap(const QVariantMap& m)
{
    PacketFilterRequest r;
    if (m.contains(QStringLiteral("sourcePaths")))
        r.sourcePaths = m.value(QStringLiteral("sourcePaths")).toStringList();
    else
        r.sourcePaths = m.value(QStringLiteral("targetPaths")).toStringList();
    if (m.contains(QStringLiteral("outputDir")))
        r.outputDir = m.value(QStringLiteral("outputDir")).toString();
    if (m.contains(QStringLiteral("bssids")))
        r.bssids = m.value(QStringLiteral("bssids")).toStringList();
    if (m.contains(QStringLiteral("essidKey")))
        r.essidKey = m.value(QStringLiteral("essidKey")).toString();
    else if (m.contains(QStringLiteral("nameFilter")))
        r.essidKey = m.value(QStringLiteral("nameFilter")).toString();
    else if (m.contains(QStringLiteral("name")))
        r.essidKey = m.value(QStringLiteral("name")).toString();
    if (m.contains(QStringLiteral("useMinDbm")))
        r.useMinDbm = m.value(QStringLiteral("useMinDbm")).toBool();
    if (m.contains(QStringLiteral("minDbm")))
        r.minDbm = m.value(QStringLiteral("minDbm")).toInt();
    if (m.contains(QStringLiteral("frameType")))
        r.frameType = m.value(QStringLiteral("frameType")).toString();
    if (m.contains(QStringLiteral("channel")))
        r.channelFilter = m.value(QStringLiteral("channel")).toString();
    else if (m.contains(QStringLiteral("channelFilter")))
        r.channelFilter = m.value(QStringLiteral("channelFilter")).toString();
    if (m.contains(QStringLiteral("handshakeOnly")))
        r.handshakeOnly = m.value(QStringLiteral("handshakeOnly")).toBool();
    if (m.contains(QStringLiteral("timeWindow")))
        r.timeWindow = m.value(QStringLiteral("timeWindow")).toBool();
    if (m.contains(QStringLiteral("timeBeginUs")))
        r.timeBeginUs = m.value(QStringLiteral("timeBeginUs")).toULongLong();
    if (m.contains(QStringLiteral("timeEndUs")))
        r.timeEndUs = m.value(QStringLiteral("timeEndUs")).toULongLong();
    return r;
}

packet::PacketFilterOptions PacketFilterRequest::toOptions() const
{
    packet::PacketFilterOptions o;
    o.inputs.reserve(static_cast<std::size_t>(sourcePaths.size()));
    for (const auto& s : sourcePaths)
        o.inputs.push_back(s.toUtf8().toStdString());
    if (!outputDir.isEmpty())
        o.outputDir = PathUtils::toPath(outputDir);
    o.bssids.reserve(static_cast<std::size_t>(bssids.size()));
    for (const auto& b : bssids)
        o.bssids.push_back(b.toUtf8().toStdString());
    o.essidKey = essidKey;
    if (useMinDbm)
        o.minDbm = minDbm;
    o.frameType = frameType;
    o.channelFilter = channelFilter;
    o.handshakeOnly = handshakeOnly;
    o.timeWindow = timeWindow;
    o.timeBeginUs = timeBeginUs;
    o.timeEndUs = timeEndUs;
    return o;
}

PacketToolRunner::PacketToolRunner(QObject* parent)
    : QObject(parent)
{
}

PacketToolRunner::~PacketToolRunner()
{
    m_cancel.store(true);
    if (m_worker.joinable())
        m_worker.join();
}

QString PacketToolRunner::statusText() const
{
    std::lock_guard<std::mutex> lk(m_mutex);
    return m_statusText;
}

QString PacketToolRunner::lastOutputDir() const
{
    std::lock_guard<std::mutex> lk(m_mutex);
    return m_lastDir;
}

void PacketToolRunner::setStatus(const QString& s)
{
    std::lock_guard<std::mutex> lk(m_mutex);
    m_statusText = s;
}

void PacketToolRunner::setLastOutputDir(const QString& dir)
{
    std::lock_guard<std::mutex> lk(m_mutex);
    m_lastDir = dir;
}

void PacketToolRunner::emitLog(const QString& line)
{
    emit logLine(line);
}

void PacketToolRunner::emitProgress(int pct, const QString& text)
{
    if (pct < 0)
        pct = 0;
    if (pct > 100)
        pct = 100;
    m_percent.store(pct);
    setStatus(text);
    emit progressChanged(pct, text);
}

QString PacketToolRunner::startThreaded()
{
    if (m_running.load())
        return QStringLiteral("任务正在运行中，请等待完成或取消后再试");
    if (m_worker.joinable())
        m_worker.join();
    m_cancel.store(false);
    m_running.store(true);
    m_percent.store(0);
    setStatus(QStringLiteral("准备中"));
    emit runningChanged();
    return {};
}

QString PacketToolRunner::startConvert(const PacketConvertRequest& req)
{
    if (m_running.load())
        return QStringLiteral("任务正在运行中，请等待完成或取消后再试");
    if (req.sourcePaths.isEmpty())
        return QStringLiteral("请先添加输入文件");
    if (req.targets.isEmpty())
        return QStringLiteral("至少选择一种输出格式");
    if (req.outputDir.isEmpty())
        return QStringLiteral("输出目录为空，请先选择输出目录");
    if (const QString err = packet::PacketConvertEngine::validate(req.toOptions());
        !err.isEmpty())
        return err;
    if (const QString busy = startThreaded(); !busy.isEmpty())
        return busy;
    setLastOutputDir(req.outputDir);
    PacketConvertRequest copy = req;
    m_worker = std::thread([this, copy]() { runConvertInternal(copy); });
    return {};
}

QString PacketToolRunner::startConvertFromMap(const QVariantMap& map)
{
    return startConvert(PacketConvertRequest::fromVariantMap(map));
}

QString PacketToolRunner::startFilter(const PacketFilterRequest& req)
{
    if (m_running.load())
        return QStringLiteral("任务正在运行中，请等待完成或取消后再试");
    if (req.sourcePaths.isEmpty())
        return QStringLiteral("请先添加输入文件");
    if (req.outputDir.isEmpty())
        return QStringLiteral("输出目录为空，请先选择输出目录");
    if (const QString err = packet::PacketFilterEngine::validate(req.toOptions());
        !err.isEmpty())
        return err;
    if (const QString busy = startThreaded(); !busy.isEmpty())
        return busy;
    setLastOutputDir(req.outputDir);
    PacketFilterRequest copy = req;
    m_worker = std::thread([this, copy]() { runFilterInternal(copy); });
    return {};
}

QString PacketToolRunner::startFilterFromMap(const QVariantMap& map)
{
    return startFilter(PacketFilterRequest::fromVariantMap(map));
}

QString PacketToolRunner::inspectPackets(const QString& path, std::size_t previewLimit)
{
    if (m_running.load())
        return QStringLiteral("任务正在运行中，请等待完成或取消后再试");
    if (path.isEmpty())
        return QStringLiteral("请先选择要预览的文件");
    if (const QString busy = startThreaded(); !busy.isEmpty())
        return busy;
    m_worker = std::thread([this, path, previewLimit]() {
        runInspectInternal(path, previewLimit);
    });
    return {};
}

QString PacketToolRunner::inspectPacketsFromMap(const QVariantMap& map)
{
    const QString path = map.value(QStringLiteral("path")).toString();
    std::size_t limit = 5000;
    if (map.contains(QStringLiteral("previewLimit")))
        limit = static_cast<std::size_t>(map.value(QStringLiteral("previewLimit"))
                                              .toULongLong());
    return inspectPackets(path, limit);
}

void PacketToolRunner::cancel()
{
    m_cancel.store(true);
}

int PacketToolRunner::detectFormat(const QString& path) const
{
    return static_cast<int>(
        capture::formatFromPath(path.toUtf8().toStdString()));
}

QString PacketToolRunner::suffixForFormat(int fmt) const
{
    if (!validFormat(fmt))
        return {};
    return QString::fromStdString(
        capture::suffixFor(static_cast<CaptureFormat>(fmt)));
}

bool PacketToolRunner::convertAllowed(int inputFormat, int target) const
{
    if (!validFormat(inputFormat) || !validTarget(target))
        return false;
    return packet::convertTargetAllowed(static_cast<CaptureFormat>(inputFormat),
                                       static_cast<ConvertTarget>(target));
}

bool PacketToolRunner::convertLossy(int inputFormat, int target) const
{
    if (!validFormat(inputFormat) || !validTarget(target))
        return false;
    return packet::convertTargetLossy(static_cast<CaptureFormat>(inputFormat),
                                      static_cast<ConvertTarget>(target));
}

QString PacketToolRunner::lossyNote(int inputFormat, int target) const
{
    if (!validFormat(inputFormat) || !validTarget(target))
        return {};
    return packet::convertLossyNote(static_cast<CaptureFormat>(inputFormat),
                                    static_cast<ConvertTarget>(target));
}

void PacketToolRunner::requestEstimate(const QVariantMap& map)
{
    const QString tool = map.value(QStringLiteral("tool")).toString().toLower();

    auto emitNoInputsHint = [this]() {
        emit estimateReady(QStringLiteral("添加抓包文件后显示预计规模"));
    };

    // —— 转换：输入 N×格式 → 输出列表（有损标出），预计笛卡尔积文件数 ——
    if (tool == QStringLiteral("convert")) {
        const PacketConvertRequest req = PacketConvertRequest::fromVariantMap(map);
        if (req.sourcePaths.isEmpty() || req.targets.isEmpty()) {
            emitNoInputsHint();
            return;
        }
        const packet::PacketConvertEstimate est =
            packet::PacketConvertEngine::estimate(req.toOptions());
        const CaptureFormat fmt = capture::formatFromPath(
            req.sourcePaths.front().toUtf8().toStdString());
        QStringList outs;
        for (const int t : req.targets) {
            QString name = targetName(t);
            if (packet::convertTargetLossy(fmt, static_cast<ConvertTarget>(t)))
                name += QStringLiteral("（有损）");
            outs << name;
        }
        QString text = QStringLiteral("输入 %1×%2 → 输出 %3，预计 %4 个文件")
                           .arg(req.sourcePaths.size())
                           .arg(formatName(fmt))
                           .arg(outs.join(QStringLiteral(" + ")))
                           .arg(est.fileCount);
        if (est.packets > 0)
            text += QStringLiteral(" · 约 %1").arg(formatPackets(est.packets));
        text += QStringLiteral(" · %1").arg(formatBytes(est.totalBytes));
        emit estimateReady(text);
        return;
    }

    // —— 过滤：抽样通过率 → 预计保留包数 ——
    if (tool == QStringLiteral("filter")) {
        const PacketFilterRequest req = PacketFilterRequest::fromVariantMap(map);
        if (req.sourcePaths.isEmpty()) {
            emitNoInputsHint();
            return;
        }
        const packet::PacketFilterEstimate est =
            packet::PacketFilterEngine::estimate(req.toOptions());
        const int ratePct = static_cast<int>(est.passRate * 100.0 + 0.5);
        const QString text =
            QStringLiteral("共 %1 个文件 · 预计 %2 · 抽样通过率 %3% · 预计保留 %4")
                .arg(req.sourcePaths.size())
                .arg(formatPackets(est.estimatedPackets))
                .arg(ratePct)
                .arg(formatPackets(est.estimatedKept));
        emit estimateReady(text);
        return;
    }

    emitNoInputsHint();
}

void PacketToolRunner::runConvertInternal(PacketConvertRequest req)
{
    emitLog(QStringLiteral("开始转换：%1 个输入 × %2 种输出")
                .arg(req.sourcePaths.size())
                .arg(req.targets.size()));
    emitProgress(0, QStringLiteral("准备中"));

    auto report = packet::PacketConvertEngine::run(
        req.toOptions(),
        [this](int pct, std::uint64_t, std::uint64_t) {
            emitProgress(pct, pct >= 100 ? QStringLiteral("完成")
                                          : QStringLiteral("转换中"));
        },
        [this]() { return m_cancel.load(); });

    QVariantList rows;
    rows.reserve(static_cast<int>(report.results.size()));
    for (const auto& fr : report.results) {
        QVariantMap r;
        r[QStringLiteral("sourcePath")] = fr.sourcePath;
        r[QStringLiteral("outputPath")] = fr.outputPath;
        r[QStringLiteral("status")] = fr.status;
        r[QStringLiteral("total")] = static_cast<qulonglong>(fr.total);
        r[QStringLiteral("kept")] = static_cast<qulonglong>(fr.kept);
        r[QStringLiteral("withSignal")] = static_cast<qulonglong>(fr.withSignal);
        r[QStringLiteral("note")] = fr.note;
        rows.append(r);
    }
    emit resultsReady(rows);
    for (const auto& w : report.warnings)
        emitLog(w);

    if (report.cancelled || m_cancel.load()) {
        emitLog(QStringLiteral("已取消"));
        emitProgress(m_percent.load(), QStringLiteral("已取消"));
        m_running.store(false);
        emit runningChanged();
        emit finished(false, QStringLiteral("已取消"));
        return;
    }

    if (report.ok) {
        std::uint64_t done = 0;
        for (const auto& fr : report.results) {
            if (fr.status == QStringLiteral("完成"))
                ++done;
        }
        emitLog(QStringLiteral("完成：%1 / %2 个输出")
                    .arg(done)
                    .arg(report.results.size()));
        emitProgress(100, QStringLiteral("完成"));
        m_running.store(false);
        emit runningChanged();
        emit finished(true, QStringLiteral("完成"));
    } else {
        const QString msg = report.error.isEmpty() ? QStringLiteral("转换失败")
                                                   : report.error;
        emitLog(msg);
        emitProgress(m_percent.load(), msg);
        m_running.store(false);
        emit runningChanged();
        emit finished(false, msg);
    }
}

void PacketToolRunner::runFilterInternal(PacketFilterRequest req)
{
    emitLog(QStringLiteral("开始过滤：%1 个输入").arg(req.sourcePaths.size()));
    emitProgress(0, QStringLiteral("准备中"));

    auto report = packet::PacketFilterEngine::run(
        req.toOptions(),
        [this](int pct, std::uint64_t, std::uint64_t) {
            emitProgress(pct, pct >= 100 ? QStringLiteral("完成")
                                          : QStringLiteral("过滤中"));
        },
        [this]() { return m_cancel.load(); });

    QVariantList rows;
    rows.reserve(static_cast<int>(report.results.size()));
    for (const auto& fr : report.results) {
        QVariantMap r;
        r[QStringLiteral("sourcePath")] = fr.sourcePath;
        r[QStringLiteral("outputPath")] = fr.outputPath;
        r[QStringLiteral("status")] = fr.status;
        r[QStringLiteral("total")] = static_cast<qulonglong>(fr.total);
        r[QStringLiteral("kept")] = static_cast<qulonglong>(fr.kept);
        r[QStringLiteral("withSignal")] = static_cast<qulonglong>(fr.withSignal);
        r[QStringLiteral("note")] = fr.note;
        rows.append(r);
    }
    emit resultsReady(rows);
    for (const auto& w : report.warnings)
        emitLog(w);

    if (report.cancelled || m_cancel.load()) {
        emitLog(QStringLiteral("已取消"));
        emitProgress(m_percent.load(), QStringLiteral("已取消"));
        m_running.store(false);
        emit runningChanged();
        emit finished(false, QStringLiteral("已取消"));
        return;
    }

    if (report.ok) {
        QString done = QStringLiteral("完成：保留 %1 包，剔除 %2 包")
                           .arg(report.keptPackets)
                           .arg(report.removedPackets);
        if (report.unknownEssidKept > 0)
            done += QStringLiteral("（未知 ESSID 保留 %1）")
                        .arg(report.unknownEssidKept);
        if (report.noSignalKept > 0)
            done += QStringLiteral("（无信号保留 %1）").arg(report.noSignalKept);
        emitLog(done);
        emitProgress(100, QStringLiteral("完成"));
        m_running.store(false);
        emit runningChanged();
        emit finished(true, QStringLiteral("完成"));
    } else {
        const QString msg = report.error.isEmpty() ? QStringLiteral("过滤失败")
                                                   : report.error;
        emitLog(msg);
        emitProgress(m_percent.load(), msg);
        m_running.store(false);
        emit runningChanged();
        emit finished(false, msg);
    }
}

void PacketToolRunner::runInspectInternal(QString path, std::size_t previewLimit)
{
    emitProgress(0, QStringLiteral("预览加载中"));

    const auto result = packet::PacketFilterEngine::inspect(
        path.toUtf8().toStdString(), previewLimit);

    if (!result.ok) {
        const QString msg = result.error.isEmpty() ? QStringLiteral("预览失败")
                                                   : result.error;
        emitLog(msg);
        emitProgress(m_percent.load(), msg);
        m_running.store(false);
        emit runningChanged();
        emit finished(false, msg);
        return;
    }

    QVariantList rows;
    rows.reserve(static_cast<int>(result.rows.size()));
    for (const auto& row : result.rows) {
        QVariantMap r;
        r[QStringLiteral("index")] = static_cast<qulonglong>(row.index);
        r[QStringLiteral("bssid")] = row.bssid;
        r[QStringLiteral("sta")] = row.sta;
        r[QStringLiteral("frameType")] = row.frameType;
        r[QStringLiteral("essid")] = row.essid;
        if (row.rssiDbm.has_value())
            r[QStringLiteral("rssi")] = *row.rssiDbm;
        r[QStringLiteral("hasSignal")] = row.rssiDbm.has_value();
        r[QStringLiteral("channel")] = row.channel;
        r[QStringLiteral("freqMhz")] = row.freqMhz;
        r[QStringLiteral("timestampUs")] = static_cast<qulonglong>(row.timestampUs);
        r[QStringLiteral("len")] = row.len;
        rows.append(r);
    }
    emit resultsReady(rows);

    // 聚合条文案（QML 直接显示；截断子串同时是 QML 截断提示条的判断依据）。
    QString agg;
    if (result.withSignal == 0) {
        agg = QStringLiteral("共 %1 包 / 无信号信息（非 Monitor 抓包或已剥离）")
                  .arg(result.totalPackets);
    } else {
        agg = QStringLiteral("共 %1 包 / 有信号 %2 包 / 最强 %3 dBm(%4) / 最弱 %5 dBm")
                  .arg(result.totalPackets)
                  .arg(result.withSignal)
                  .arg(result.strongestDbm.value_or(0))
                  .arg(result.strongestBssid)
                  .arg(result.weakestDbm.value_or(0));
    }
    if (result.truncated) {
        agg += QStringLiteral(" · 仅预览前 %1 包（共 %2 包），完整结果以运行输出为准")
                   .arg(rows.size())
                   .arg(result.totalPackets);
    }
    emit estimateReady(agg);

    emitProgress(100, QStringLiteral("预览就绪"));
    m_running.store(false);
    emit runningChanged();
    emit finished(true, QStringLiteral("预览就绪"));
}

} // namespace wifitools
