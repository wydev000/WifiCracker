#include "CrackTargetTreeModel.h"

#include "../capture/CaptureTypes.h"
#include "../capture/Dot11Parser.h"
#include "../capture/PcapReader.h"
#include "../capture/RadiotapParser.h"
#include "../filter/RanApExcluder.h"
#include "../model/Hc22000Record.h"
#include "../parser/CrackedListParser.h"
#include "../quality/HandshakeQuality.h"
#include "../utils/PathUtils.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QGuiApplication>
#include <QClipboard>
#include <algorithm>
#include <unordered_map>

namespace wifitools {

namespace {

QString normalizeMacInternal(QString mac)
{
    mac.remove(QLatin1Char(':'));
    mac.remove(QLatin1Char('-'));
    return mac.toLower();
}

QString apKey(const QString& normalizedMac, const QString& essid)
{
    return normalizedMac + QLatin1Char('\x1F') + essid;
}

QString apKey(const WifiNode& node)
{
    return apKey(normalizeMacInternal(node.mac), node.essid);
}

QString normalizePath(QString path)
{
    path = PathUtils::urlToLocalPath(path);
    path.replace(QLatin1Char('\\'), QLatin1Char('/'));
    return path;
}

QHash<QString, ApSignalMeta> scanPcapApSignalMeta(const QString& filePath)
{
    QHash<QString, ApSignalMeta> result;
    const std::string pathUtf8 = filePath.toStdString();
    auto fmt = capture::formatFromPath(pathUtf8);
    if (!capture::isCapture(fmt))
        return result;

    capture::PcapReader reader(PathUtils::toPath(filePath));
    if (!reader.isOpen())
        return result;

    std::size_t count = 0;
    while (auto rawOpt = reader.next()) {
        if (++count > 5000)
            break;

        const auto& raw = *rawOpt;
        int freq = raw.freqMhz.value_or(0);
        std::optional<int> rssi = raw.rssiDbm;

        std::size_t offset = 0;
        if (raw.linktype == capture::kDltIeee80211Radio) {
            auto rt = capture::parseRadiotap(raw.data);
            if (!rt)
                continue;
            offset = rt->headerLen;
        } else if (raw.linktype != capture::kDltIeee80211) {
            continue;
        }

        if (offset >= raw.data.size())
            continue;

        auto d11 = capture::parseDot11(raw.data.data() + offset, raw.data.size() - offset, raw.linktype);
        if (d11.bssid.empty())
            continue;

        QString macKey = QString::fromStdString(d11.bssid);
        macKey.remove(QLatin1Char(':')).remove(QLatin1Char('-'));
        macKey = macKey.toLower();

        auto& meta = result[macKey];
        if (freq > 0) {
            meta.freqMhz = freq;
            meta.channel = capture::freqToChannel(freq);
        }
        if (rssi.has_value()) {
            meta.hasSignal = true;
            if (*rssi > meta.rssiDbm)
                meta.rssiDbm = *rssi;
        }
    }
    return result;
}

} // namespace

CrackTargetTreeModel::CrackTargetTreeModel(QObject* parent)
    : QAbstractListModel(parent)
{
}

int CrackTargetTreeModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid())
        return 0;
    return m_visibleRows.size();
}

QVariant CrackTargetTreeModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_visibleRows.size())
        return {};

    const auto& vrow = m_visibleRows[index.row()];
    if (vrow.fileIndex < 0 || vrow.fileIndex >= m_files.size())
        return {};

    const auto& file = m_files[vrow.fileIndex];

    if (vrow.type == NodeType::File) {
        switch (role) {
        case NodeTypeRole:         return int(NodeType::File);
        case FilePathRole:         return file.filePath;
        case FileNameRole:         return file.fileName;
        case MacRole:              return QString();
        case MacFormattedRole:     return QString();
        case EssidRole:            return file.fileName;
        case HandshakeTypeRole:    return QString();
        case QualityScoreRole:     return 0;
        case PasswordRole:         return QString();
        case StatusRole: {
            if (m_loading && (file.status.isEmpty() || file.status == tr("待转换") || file.status == tr("加载中")))
                return tr("加载中");
            if (file.status == tr("待转换") || file.status == tr("加载中") || file.status.startsWith(tr("转换中")) || file.status.startsWith(tr("加载中")) || file.status == tr("失败"))
                return file.status;
            if (file.status == tr("无握手包"))
                return file.status;
            int validCount = 0;
            for (const auto& w : file.wifis) {
                if (!w.duplicate)
                    validCount++;
            }
            if (validCount > 0)
                return tr("%1 个有效包").arg(validCount);
            if (file.wifis.isEmpty())
                return tr("无握手包");
            return tr("0 个有效包");
        }
        case StatusCodeRole: {
            if (m_loading && (file.status.isEmpty() || file.status == tr("待转换") || file.status == tr("加载中")))
                return 6; // Loading
            return -1;
        }
        case EnabledRole:          return file.enabled;
        case PartiallyCheckedRole: return file.partiallyChecked;
        case ExpandedRole:         return file.expanded;
        case CrackedRole:          return false;
        case SkippedRole:          return false;
        case DuplicateRole:        return false;
        case LineRole:             return QString();
        case WifiCountRole:        return file.wifis.size();
        case DedupStatsRole: {
            int validCount = 0;
            for (const auto& w : file.wifis) {
                if (!w.duplicate)
                    validCount++;
            }
            return tr("%1 个有效包").arg(validCount);
        }
        case FileIndexRole:        return vrow.fileIndex;
        case WifiIndexRole:        return -1;
        case IsDirRole:            return file.isDir;
        case PacketCountRole:      return file.packetFiles.size();
        case RssiRole:             return {};
        case HasSignalRole:        return false;
        case ChannelRole:          return {};
        case FreqMhzRole:          return {};
        case ChannelTextRole:      return QString();
        case RssiTextRole:         return QString();
        default:                   return {};
        }
    }

    // NodeType::Wifi
    if (vrow.wifiIndex < 0 || vrow.wifiIndex >= file.wifis.size())
        return {};

    const auto& wifi = file.wifis[vrow.wifiIndex];
    const bool isRunningTarget = m_running && wifi.enabled && !wifi.duplicate
                                 && (!m_filterSkipped || !wifi.skipped) && !wifi.cracked;

    switch (role) {
    case NodeTypeRole:         return int(NodeType::Wifi);
    case FilePathRole:         return file.filePath;
    case FileNameRole:         return file.fileName;
    case MacRole:              return wifi.mac;
    case MacFormattedRole:     return formatMac(wifi.mac);
    case EssidRole:            return wifi.essid;
    case HandshakeTypeRole:    return wifi.handshakeType;
    case QualityScoreRole:     return wifi.qualityScore;
    case PasswordRole:         return wifi.password;
    case StatusRole: {
        if (wifi.cracked)
            return tr("已破解");
        if (isRunningTarget)
            return tr("正在跑");
        if (m_loading)
            return tr("加载中");
        if (wifi.duplicate)
            return tr("重复");
        if (wifi.skipped)
            return tr("已跑过");
        if (!wifi.enabled)
            return tr("未勾选");
        return tr("待跑");
    }
    case StatusCodeRole: {
        if (wifi.cracked)
            return 2; // Cracked
        if (isRunningTarget)
            return 1; // Running
        if (m_loading)
            return 6; // Loading
        if (wifi.duplicate)
            return 4; // Duplicate
        if (wifi.skipped)
            return 3; // Skipped
        if (!wifi.enabled)
            return 5; // Disabled
        return 0;     // Pending
    }
    case EnabledRole:          return wifi.enabled;
    case PartiallyCheckedRole: return false;
    case ExpandedRole:         return false;
    case CrackedRole:          return wifi.cracked;
    case SkippedRole:          return wifi.skipped;
    case DuplicateRole:        return wifi.duplicate;
    case LineRole:             return wifi.line;
    case WifiCountRole:        return 0;
    case DedupStatsRole:       return QString();
    case FileIndexRole:        return vrow.fileIndex;
    case WifiIndexRole:        return vrow.wifiIndex;
    case IsDirRole:            return false;
    case PacketCountRole:      return 0;
    case RssiRole:             return wifi.hasSignal ? QVariant(wifi.rssiDbm) : QVariant();
    case HasSignalRole:        return wifi.hasSignal;
    case ChannelRole:          return wifi.channel > 0 ? QVariant(wifi.channel) : QVariant();
    case FreqMhzRole:          return wifi.freqMhz > 0 ? QVariant(wifi.freqMhz) : QVariant();
    case ChannelTextRole: {
        if (wifi.channel > 0 && wifi.freqMhz > 0)
            return QStringLiteral("%1 / %2").arg(wifi.freqMhz).arg(wifi.channel);
        if (wifi.channel > 0)
            return QString::number(wifi.channel);
        return QStringLiteral("—");
    }
    case RssiTextRole: {
        if (wifi.hasSignal)
            return QStringLiteral("%1 dBm").arg(wifi.rssiDbm);
        return QStringLiteral("—");
    }
    default:                   return {};
    }
}

QHash<int, QByteArray> CrackTargetTreeModel::roleNames() const
{
    return {
        {NodeTypeRole,         "nodeType"},
        {FilePathRole,         "filePath"},
        {FileNameRole,         "fileName"},
        {MacRole,              "mac"},
        {MacFormattedRole,     "macFormatted"},
        {EssidRole,            "essid"},
        {HandshakeTypeRole,    "handshakeType"},
        {QualityScoreRole,     "qualityScore"},
        {PasswordRole,         "password"},
        {StatusRole,           "status"},
        {StatusCodeRole,       "statusCode"},
        {EnabledRole,          "enabled"},
        {PartiallyCheckedRole, "partiallyChecked"},
        {ExpandedRole,         "expanded"},
        {CrackedRole,          "cracked"},
        {SkippedRole,          "skipped"},
        {DuplicateRole,        "duplicate"},
        {LineRole,             "line"},
        {WifiCountRole,        "wifiCount"},
        {DedupStatsRole,       "dedupStats"},
        {FileIndexRole,        "fileIndex"},
        {WifiIndexRole,        "wifiIndex"},
        {IsDirRole,            "isDir"},
        {PacketCountRole,      "packetCount"},
        {RssiRole,             "rssi"},
        {HasSignalRole,        "hasSignal"},
        {ChannelRole,          "channel"},
        {FreqMhzRole,          "freqMhz"},
        {ChannelTextRole,      "channelText"},
        {RssiTextRole,         "rssiText"},
    };
}

QString CrackTargetTreeModel::normalizeMac(QString mac)
{
    return normalizeMacInternal(mac);
}

QString CrackTargetTreeModel::formatMac(QString mac)
{
    mac.remove(QLatin1Char(':'));
    mac.remove(QLatin1Char('-'));
    mac = mac.toUpper();
    if (mac.size() == 12) {
        QString out;
        out.reserve(17);
        for (int i = 0; i < 12; i += 2) {
            if (i > 0)
                out.append(QLatin1Char(':'));
            out.append(mac.mid(i, 2));
        }
        return out;
    }
    return mac;
}

int CrackTargetTreeModel::findFileIndex(const QString& filePath) const
{
    const QString norm = normalizePath(filePath).toLower();
    for (int i = 0; i < m_files.size(); ++i) {
        if (normalizePath(m_files[i].filePath).toLower() == norm)
            return i;
        for (const auto& pf : m_files[i].packetFiles) {
            if (normalizePath(pf).toLower() == norm)
                return i;
        }
    }
    return -1;
}

QStringList CrackTargetTreeModel::packetFilesForIndex(int fileIndex) const
{
    if (fileIndex < 0 || fileIndex >= m_files.size())
        return {};
    const auto& f = m_files[fileIndex];
    if (f.isDir)
        return f.packetFiles;
    return QStringList{ f.filePath };
}

QStringList CrackTargetTreeModel::addPaths(const QStringList& paths)
{
    bool added = false;
    QStringList allNewPackets;

    for (const auto& rawPath : paths) {
        QString norm = normalizePath(rawPath);
        if (norm.isEmpty())
            norm = rawPath;

        QFileInfo fi(norm);
        // 如果是真实存在的目录：加载里面所有的抓包文件，并以目录名为父项的名字
        if (fi.exists() && fi.isDir()) {
            QString dirName = fi.fileName();
            if (dirName.isEmpty())
                dirName = fi.absoluteFilePath();

            // 检查该目录是否已存在
            bool dirExists = false;
            for (const auto& f : m_files) {
                if (normalizePath(f.filePath).toLower() == norm.toLower()) {
                    dirExists = true;
                    break;
                }
            }
            if (dirExists)
                continue;

            // 递归扫描该目录下所有抓包与哈希文件 (.pcap / .pcapng / .cap / .hccapx / .hc22000 / .22000)
            QDirIterator it(norm,
                            QStringList{
                                QStringLiteral("*.pcap"), QStringLiteral("*.pcapng"), QStringLiteral("*.cap"),
                                QStringLiteral("*.hccapx"), QStringLiteral("*.hc22000"), QStringLiteral("*.22000")
                            },
                            QDir::Files,
                            QDirIterator::Subdirectories);
            QStringList foundPackets;
            while (it.hasNext()) {
                foundPackets.append(normalizePath(it.next()));
            }

            if (foundPackets.isEmpty())
                continue;

            FileNode node;
            node.filePath = norm;
            node.fileName = dirName; // 以目录名为父项的名字
            node.status = tr("待转换");
            node.enabled = true;
            node.partiallyChecked = false;
            node.expanded = true;
            node.isDir = true;
            node.packetFiles = foundPackets;
            for (const auto& pf : foundPackets) {
                node.packetStats[normalizePath(pf).toLower()] = PacketStat{};
            }

            m_files.push_back(node);
            added = true;
            allNewPackets.append(foundPackets);
        } else {
            // 普通抓包/哈希文件（或测试虚拟路径）
            if (fi.exists() && !fi.isDir()) {
                const QString ext = fi.suffix().toLower();
                static const QSet<QString> validExts{
                    QStringLiteral("pcap"), QStringLiteral("pcapng"), QStringLiteral("cap"),
                    QStringLiteral("hccapx"), QStringLiteral("hc22000"), QStringLiteral("22000")
                };
                if (!validExts.contains(ext))
                    continue;
            }

            if (findFileIndex(norm) >= 0)
                continue;

            FileNode node;
            node.filePath = norm;
            node.fileName = fi.fileName();
            if (node.fileName.isEmpty())
                node.fileName = norm;
            node.status = tr("待转换");
            node.enabled = true;
            node.partiallyChecked = false;
            node.expanded = true;
            node.isDir = false;
            node.packetFiles = { norm };
            node.packetStats[norm.toLower()] = PacketStat{};

            m_files.push_back(node);
            added = true;
            allNewPackets.append(norm);
        }
    }

    if (added) {
        rebuildVisibleRows();
        emit fileCountChanged();
        emit selectionChanged();
    }
    return allNewPackets;
}

void CrackTargetTreeModel::addFiles(const QStringList& paths)
{
    addPaths(paths);
}

void CrackTargetTreeModel::removeFile(int fileIndex)
{
    if (fileIndex < 0 || fileIndex >= m_files.size())
        return;

    m_pcapMetaCache.remove(normalizePath(m_files[fileIndex].filePath));
    m_files.removeAt(fileIndex);
    recalculateDuplicates();
    rebuildVisibleRows();

    emit fileCountChanged();
    emit allWifiCountChanged();
    emit totalCountChanged();
    emit pendingCountChanged();
    emit crackedCountChanged();
    emit runningCountChanged();
    emit ranCountChanged();
    emit skippedCountChanged();
    emit selectionChanged();
}

void CrackTargetTreeModel::removeAt(int visibleRow)
{
    if (visibleRow < 0 || visibleRow >= m_visibleRows.size())
        return;
    const auto& vrow = m_visibleRows[visibleRow];
    if (vrow.type == NodeType::File) {
        removeFile(vrow.fileIndex);
    }
}

void CrackTargetTreeModel::clear()
{
    if (m_files.isEmpty())
        return;

    m_pcapMetaCache.clear();
    m_files.clear();
    rebuildVisibleRows();

    emit fileCountChanged();
    emit allWifiCountChanged();
    emit totalCountChanged();
    emit pendingCountChanged();
    emit crackedCountChanged();
    emit runningCountChanged();
    emit ranCountChanged();
    emit skippedCountChanged();
    emit selectionChanged();
}

void CrackTargetTreeModel::setExpanded(int fileIndex, bool expanded)
{
    if (fileIndex < 0 || fileIndex >= m_files.size())
        return;
    if (m_files[fileIndex].expanded == expanded)
        return;

    m_files[fileIndex].expanded = expanded;
    rebuildVisibleRows();
}

void CrackTargetTreeModel::toggleExpanded(int fileIndex)
{
    if (fileIndex < 0 || fileIndex >= m_files.size())
        return;
    setExpanded(fileIndex, !m_files[fileIndex].expanded);
}

void CrackTargetTreeModel::collapseAll()
{
    bool changed = false;
    for (auto& file : m_files) {
        if (file.expanded) {
            file.expanded = false;
            changed = true;
        }
    }
    if (changed)
        rebuildVisibleRows();
}

void CrackTargetTreeModel::expandAll()
{
    bool changed = false;
    for (auto& file : m_files) {
        if (!file.expanded) {
            file.expanded = true;
            changed = true;
        }
    }
    if (changed)
        rebuildVisibleRows();
}

void CrackTargetTreeModel::updateFileCascade(int fileIndex)
{
    if (fileIndex < 0 || fileIndex >= m_files.size())
        return;
    auto& file = m_files[fileIndex];
    if (file.wifis.isEmpty()) {
        file.partiallyChecked = false;
        return;
    }

    int enabledCount = 0;
    for (const auto& w : file.wifis) {
        if (w.enabled)
            ++enabledCount;
    }

    if (enabledCount == file.wifis.size()) {
        file.enabled = true;
        file.partiallyChecked = false;
    } else if (enabledCount == 0) {
        file.enabled = false;
        file.partiallyChecked = false;
    } else {
        file.enabled = false;
        file.partiallyChecked = true;
    }
}

void CrackTargetTreeModel::setFileEnabled(int fileIndex, bool enabled)
{
    if (fileIndex < 0 || fileIndex >= m_files.size())
        return;

    auto& file = m_files[fileIndex];
    file.enabled = enabled;
    file.partiallyChecked = false;
    for (auto& w : file.wifis)
        w.enabled = enabled;

    rebuildVisibleRows();
    emit totalCountChanged();
    emit pendingCountChanged();
    emit crackedCountChanged();
    emit runningCountChanged();
    emit selectionChanged();
}

void CrackTargetTreeModel::setWifiEnabled(int fileIndex, int wifiIndex, bool enabled)
{
    if (fileIndex < 0 || fileIndex >= m_files.size())
        return;
    auto& file = m_files[fileIndex];
    if (wifiIndex < 0 || wifiIndex >= file.wifis.size())
        return;

    file.wifis[wifiIndex].enabled = enabled;
    updateFileCascade(fileIndex);

    rebuildVisibleRows();
    emit totalCountChanged();
    emit pendingCountChanged();
    emit crackedCountChanged();
    emit runningCountChanged();
    emit selectionChanged();
}

void CrackTargetTreeModel::setItemEnabled(int visibleRow, bool enabled)
{
    if (visibleRow < 0 || visibleRow >= m_visibleRows.size())
        return;
    const auto& vrow = m_visibleRows[visibleRow];
    if (vrow.type == NodeType::File) {
        setFileEnabled(vrow.fileIndex, enabled);
    } else {
        setWifiEnabled(vrow.fileIndex, vrow.wifiIndex, enabled);
    }
}

void CrackTargetTreeModel::selectAll(bool enabled)
{
    for (auto& file : m_files) {
        file.enabled = enabled;
        file.partiallyChecked = false;
        for (auto& w : file.wifis)
            w.enabled = enabled;
    }

    rebuildVisibleRows();
    emit totalCountChanged();
    emit pendingCountChanged();
    emit crackedCountChanged();
    emit runningCountChanged();
    emit selectionChanged();
}

void CrackTargetTreeModel::invertSelection()
{
    for (int f = 0; f < m_files.size(); ++f) {
        auto& file = m_files[f];
        for (auto& w : file.wifis)
            w.enabled = !w.enabled;
        updateFileCascade(f);
    }

    rebuildVisibleRows();
    emit totalCountChanged();
    emit pendingCountChanged();
    emit crackedCountChanged();
    emit runningCountChanged();
    emit selectionChanged();
}

bool CrackTargetTreeModel::allEnabled() const
{
    if (m_files.isEmpty())
        return true;
    for (const auto& file : m_files) {
        if (!file.enabled || file.partiallyChecked)
            return false;
    }
    return true;
}

void CrackTargetTreeModel::setFileStatus(int fileIndex, const QString& status)
{
    if (fileIndex < 0 || fileIndex >= m_files.size())
        return;
    if (m_files[fileIndex].status == status)
        return;

    m_files[fileIndex].status = status;
    rebuildVisibleRows();
}

void CrackTargetTreeModel::setFileStatusByPath(const QString& filePath, const QString& status)
{
    const int idx = findFileIndex(filePath);
    if (idx >= 0)
        setFileStatus(idx, status);
}

void CrackTargetTreeModel::setFileStatusByResult(const QString& inputFile, const QString& message,
                                                bool success, int pairsWritten, int exitCode)
{
    Q_UNUSED(message)
    const int idx = findFileIndex(inputFile);
    if (idx < 0)
        return;

    auto& file = m_files[idx];
    if (!file.isDir) {
        QString st = tr("失败");
        if (success) {
            st = tr("已转换");
        } else if (exitCode == 0 && pairsWritten == 0) {
            st = tr("无握手包");
        }
        setFileStatus(idx, st);
        return;
    }

    // 目录节点：追踪各包完成进度
    const QString normInput = normalizePath(inputFile).toLower();
    auto& ps = file.packetStats[normInput];
    ps.finished = true;
    ps.success = success;
    ps.pairsWritten = pairsWritten;
    ps.exitCode = exitCode;

    int finishedCount = 0;
    int successCount = 0;
    int totalPairs = 0;
    for (const auto& p : file.packetStats) {
        if (p.finished) {
            finishedCount++;
            if (p.success) {
                successCount++;
                totalPairs += p.pairsWritten;
            }
        }
    }

    const int totalPackets = file.packetFiles.size();
    if (finishedCount < totalPackets) {
        setFileStatus(idx, tr("转换中「%1/%2」").arg(finishedCount).arg(totalPackets));
    } else {
        if (successCount > 0 || !file.wifis.isEmpty()) {
            setFileStatus(idx, tr("已转换"));
        } else if (finishedCount == totalPackets && totalPairs == 0) {
            setFileStatus(idx, tr("无握手包"));
        } else {
            setFileStatus(idx, tr("失败"));
        }
    }
}

void CrackTargetTreeModel::setFileMergeStats(const QString& filePath, int kept, int total)
{
    const int idx = findFileIndex(filePath);
    if (idx < 0)
        return;

    auto& file = m_files[idx];
    if (!file.isDir) {
        setFileStatus(idx, tr("已转换"));
        return;
    }

    // 目录节点：累加内部包的去重统计
    const QString norm = normalizePath(filePath).toLower();
    auto& ps = file.packetStats[norm];
    ps.kept = kept;
    ps.total = total;

    setFileStatus(idx, tr("已转换"));
}

void CrackTargetTreeModel::addRecord(const QString& mac, const QString& essid,
                                     const QString& sourceFile, const QString& line,
                                     const QVariant& rssi, int channel, int freqMhz)
{
    int fIdx = findFileIndex(sourceFile);
    if (fIdx < 0) {
        // 自动按来源文件登记 FileNode
        FileNode fn;
        fn.filePath = sourceFile;
        fn.fileName = QFileInfo(sourceFile).fileName();
        fn.status = tr("已转换");
        fn.enabled = true;
        fn.partiallyChecked = false;
        fn.expanded = true;
        fn.isDir = false;
        fn.packetFiles = { sourceFile };
        fn.packetStats[sourceFile.toLower()] = PacketStat{ true, true, 1, 0, -1, -1 };
        m_files.push_back(fn);
        fIdx = m_files.size() - 1;
        emit fileCountChanged();
    }

    auto& file = m_files[fIdx];
    // 检查本父项内是否已有该条记录
    for (const auto& existing : file.wifis) {
        if (!line.isEmpty() && existing.line == line)
            return;
        // 单文件父项：同 AP 记录已存在时直接忽略
        // 目录父项：若来自同一源抓包文件则忽略，来自不同抓包文件则放行由 recalculateDuplicates 评定优选
        if (!file.isDir && existing.mac.compare(mac, Qt::CaseInsensitive) == 0 && existing.essid == essid)
            return;
        if (file.isDir && existing.mac.compare(mac, Qt::CaseInsensitive) == 0 && existing.essid == essid && existing.sourceFile == sourceFile)
            return;
    }

    WifiNode wifi;
    wifi.mac = mac;
    wifi.essid = essid;
    wifi.sourceFile = sourceFile;
    wifi.line = line;
    wifi.enabled = file.enabled;

    // 解析质量分与类型
    if (!line.isEmpty()) {
        auto recOpt = Hc22000Record::parse(line.toStdString());
        if (recOpt) {
            const auto q = HandshakeQuality::score(*recOpt);
            wifi.handshakeType = (recOpt->type == 1) ? QStringLiteral("PMKID") : QStringLiteral("EAPOL");
            wifi.qualityScore = std::max(0, int(q.score));
        } else {
            wifi.handshakeType = line.contains(QStringLiteral("PMKID")) ? QStringLiteral("PMKID") : QStringLiteral("EAPOL");
            wifi.qualityScore = 10;
        }
    } else {
        wifi.handshakeType = QStringLiteral("EAPOL");
        wifi.qualityScore = 10;
    }

    // 设置信号与信道
    if (channel > 0) {
        wifi.channel = channel;
        wifi.freqMhz = freqMhz;
    }
    if (rssi.isValid() && !rssi.isNull()) {
        wifi.hasSignal = true;
        wifi.rssiDbm = rssi.toInt();
    }

    // 若未传入信道或信号，且源文件是抓包文件，尝试从缓存中查找/解析
    if (!wifi.hasSignal || wifi.channel <= 0) {
        const QString normSource = normalizePath(sourceFile);
        if (!normSource.isEmpty()) {
            if (!m_pcapMetaCache.contains(normSource) && QFileInfo::exists(normSource)) {
                m_pcapMetaCache.insert(normSource, scanPcapApSignalMeta(normSource));
            }
            const auto& fileMap = m_pcapMetaCache.value(normSource);
            const QString normMac = normalizeMacInternal(mac);
            if (fileMap.contains(normMac)) {
                const auto& meta = fileMap.value(normMac);
                if (wifi.channel <= 0 && meta.channel > 0) {
                    wifi.channel = meta.channel;
                    wifi.freqMhz = meta.freqMhz;
                }
                if (!wifi.hasSignal && meta.hasSignal) {
                    wifi.hasSignal = true;
                    wifi.rssiDbm = meta.rssiDbm;
                }
            }
        }
    }

    file.wifis.push_back(wifi);
    updateFileCascade(fIdx);

    recalculateDuplicates();
    rebuildVisibleRows();

    emit allWifiCountChanged();
    emit totalCountChanged();
    emit pendingCountChanged();
    emit crackedCountChanged();
    emit runningCountChanged();
    emit ranCountChanged();
    emit skippedCountChanged();
}

void CrackTargetTreeModel::recalculateDuplicates()
{
    // 按复合键 (MAC, ESSID) 分组评估
    struct WifiRef {
        int fileIndex;
        int wifiIndex;
        int qualityScore;
    };

    std::unordered_map<std::string, std::vector<WifiRef>> groups;
    for (int f = 0; f < m_files.size(); ++f) {
        for (int w = 0; w < m_files[f].wifis.size(); ++w) {
            const auto& wifi = m_files[f].wifis[w];
            const std::string key = apKey(wifi).toStdString();
            groups[key].push_back({f, w, wifi.qualityScore});
        }
    }

    for (auto& [key, list] : groups) {
        if (list.empty())
            continue;

        // 寻找最高分。若相同，保留 fileIndex 较小、wifiIndex 较小者
        int bestIdx = 0;
        for (size_t i = 1; i < list.size(); ++i) {
            if (list[i].qualityScore > list[bestIdx].qualityScore) {
                bestIdx = int(i);
            } else if (list[i].qualityScore == list[bestIdx].qualityScore) {
                if (list[i].fileIndex < list[bestIdx].fileIndex ||
                    (list[i].fileIndex == list[bestIdx].fileIndex && list[i].wifiIndex < list[bestIdx].wifiIndex)) {
                    bestIdx = int(i);
                }
            }
        }

        // 检查该组是否已有密码或已被破解/跳过
        bool anyCracked = false;
        QString pwd;
        bool anySkipped = false;
        for (const auto& ref : list) {
            const auto& w = m_files[ref.fileIndex].wifis[ref.wifiIndex];
            if (w.cracked) {
                anyCracked = true;
                if (pwd.isEmpty() && !w.password.isEmpty())
                    pwd = w.password;
            }
            if (w.skipped)
                anySkipped = true;
        }

        for (size_t i = 0; i < list.size(); ++i) {
            auto& w = m_files[list[i].fileIndex].wifis[list[i].wifiIndex];
            w.duplicate = (int(i) != bestIdx);
            if (anyCracked) {
                w.cracked = true;
                if (!pwd.isEmpty())
                    w.password = pwd;
            }
            if (anySkipped) {
                w.skipped = true;
            }
        }
    }
}

void CrackTargetTreeModel::pruneToSources(const QStringList& allSources)
{
    QSet<QString> keep;
    for (const auto& s : allSources)
        keep.insert(normalizePath(s).toLower());

    bool changed = false;
    for (int i = m_files.size() - 1; i >= 0; --i) {
        const auto& f = m_files[i];
        bool shouldKeep = keep.contains(normalizePath(f.filePath).toLower());
        if (!shouldKeep && f.isDir) {
            for (const auto& pf : f.packetFiles) {
                if (keep.contains(normalizePath(pf).toLower())) {
                    shouldKeep = true;
                    break;
                }
            }
        }
        if (!shouldKeep) {
            m_files.removeAt(i);
            changed = true;
        }
    }

    if (changed) {
        recalculateDuplicates();
        rebuildVisibleRows();
        emit fileCountChanged();
        emit allWifiCountChanged();
        emit totalCountChanged();
        emit pendingCountChanged();
        emit crackedCountChanged();
        emit runningCountChanged();
        emit ranCountChanged();
        emit skippedCountChanged();
        emit selectionChanged();
    }
}

void CrackTargetTreeModel::applyCrackedInfos(const QVariantList& infos)
{
    if (infos.isEmpty())
        return;

    QHash<QString, QString> pwdByKey;
    QHash<QString, QString> pwdByLine;

    for (const auto& item : infos) {
        const auto map = item.toMap();
        const QString line = map.value(QStringLiteral("line")).toString();
        const QString pwd = map.value(QStringLiteral("password")).toString();
        const QString key = map.value(QStringLiteral("key")).toString();

        if (!key.isEmpty())
            pwdByKey.insert(key, pwd);
        if (!line.isEmpty())
            pwdByLine.insert(line, pwd);
    }

    bool changed = false;
    for (auto& file : m_files) {
        for (auto& w : file.wifis) {
            const QString k = apKey(w);
            bool hit = false;
            QString pwd;

            if (pwdByKey.contains(k)) {
                hit = true;
                pwd = pwdByKey.value(k);
            } else if (!w.line.isEmpty() && pwdByLine.contains(w.line)) {
                hit = true;
                pwd = pwdByLine.value(w.line);
            }

            if (hit) {
                if (!w.cracked || (w.password.isEmpty() && !pwd.isEmpty())) {
                    w.cracked = true;
                    if (!pwd.isEmpty())
                        w.password = pwd;
                    changed = true;
                }
            }
        }
    }

    if (changed) {
        recalculateDuplicates();
        rebuildVisibleRows();
        emit crackedCountChanged();
        emit runningCountChanged();
        emit pendingCountChanged();
    }
}

void CrackTargetTreeModel::setCracked(const QString& mac, const QString& password)
{
    const QString normMac = normalizeMacInternal(mac);
    bool changed = false;
    for (auto& file : m_files) {
        for (auto& w : file.wifis) {
            if (normalizeMacInternal(w.mac) == normMac) {
                w.cracked = true;
                if (!password.isEmpty())
                    w.password = password;
                changed = true;
            }
        }
    }

    if (changed) {
        recalculateDuplicates();
        rebuildVisibleRows();
        emit crackedCountChanged();
        emit runningCountChanged();
        emit pendingCountChanged();
    }
}

void CrackTargetTreeModel::syncCrackedFromKeys(const QStringList& keys,
                                               const QVariantMap& pwdByKey)
{
    QSet<QString> keySet;
    for (const auto& k : keys)
        keySet.insert(k);

    bool changed = false;
    for (auto& file : m_files) {
        for (auto& w : file.wifis) {
            const QString k = apKey(w);
            const bool shouldBe = keySet.contains(k);
            if (w.cracked != shouldBe) {
                w.cracked = shouldBe;
                if (!shouldBe)
                    w.password.clear();
                changed = true;
            }
            if (shouldBe && w.password.isEmpty() && pwdByKey.contains(k)) {
                const QString p = pwdByKey.value(k).toString();
                if (!p.isEmpty()) {
                    w.password = p;
                    changed = true;
                }
            }
        }
    }

    if (changed) {
        recalculateDuplicates();
        rebuildVisibleRows();
        emit crackedCountChanged();
        emit runningCountChanged();
    }
}

void CrackTargetTreeModel::setSkipped(const QStringList& keys)
{
    QSet<QString> keySet;
    for (const auto& k : keys)
        keySet.insert(k);

    bool changed = false;
    for (auto& file : m_files) {
        for (auto& w : file.wifis) {
            const QString k = apKey(w);
            const bool s = keySet.contains(k);
            if (w.skipped != s) {
                w.skipped = s;
                changed = true;
            }
        }
    }

    if (changed) {
        recalculateDuplicates();
        rebuildVisibleRows();
        emit skippedCountChanged();
        emit ranCountChanged();
        emit runningCountChanged();
        emit pendingCountChanged();
    }
}

QStringList CrackTargetTreeModel::enabledFiles() const
{
    QStringList out;
    for (const auto& file : m_files) {
        if (file.enabled || file.partiallyChecked) {
            if (file.isDir) {
                for (const auto& pf : file.packetFiles)
                    out.push_back(pf);
            } else {
                out.push_back(file.filePath);
            }
        }
    }
    return out;
}

QStringList CrackTargetTreeModel::allFiles() const
{
    QStringList out;
    for (const auto& file : m_files) {
        out.push_back(file.filePath);
        if (file.isDir) {
            for (const auto& pf : file.packetFiles) {
                if (!out.contains(pf))
                    out.push_back(pf);
            }
        }
    }
    return out;
}

QStringList CrackTargetTreeModel::enabledLines() const
{
    QStringList lines;
    for (const auto& file : m_files) {
        for (const auto& wifi : file.wifis) {
            if (!wifi.enabled || wifi.duplicate)
                continue;
            if (m_filterSkipped && (wifi.skipped || wifi.cracked))
                continue;
            if (!wifi.line.isEmpty())
                lines.push_back(wifi.line);
        }
    }
    return lines;
}

QStringList CrackTargetTreeModel::enabledUncrackedLines() const
{
    QStringList lines;
    for (const auto& file : m_files) {
        for (const auto& wifi : file.wifis) {
            if (!wifi.enabled || wifi.duplicate)
                continue;
            if (!wifi.cracked && !wifi.line.isEmpty())
                lines.push_back(wifi.line);
        }
    }
    return lines;
}

QStringList CrackTargetTreeModel::enabledCrackedLines() const
{
    QStringList lines;
    for (const auto& file : m_files) {
        for (const auto& wifi : file.wifis) {
            if (!wifi.enabled || wifi.duplicate)
                continue;
            if (wifi.cracked && !wifi.line.isEmpty())
                lines.push_back(wifi.line);
        }
    }
    return lines;
}

QVariantList CrackTargetTreeModel::enabledCrackedRecords() const
{
    QVariantList records;
    for (const auto& file : m_files) {
        for (const auto& wifi : file.wifis) {
            if (wifi.enabled && !wifi.duplicate && wifi.cracked && !wifi.line.isEmpty()) {
                QVariantMap m;
                m[QStringLiteral("line")] = wifi.line;
                m[QStringLiteral("password")] = wifi.password;
                records.append(m);
            }
        }
    }
    return records;
}

QVariantMap CrackTargetTreeModel::crackedRecordByLine(const QString& line) const
{
    for (const auto& file : m_files) {
        for (const auto& wifi : file.wifis) {
            if (wifi.cracked && wifi.line == line) {
                QVariantMap m;
                m[QStringLiteral("line")] = wifi.line;
                m[QStringLiteral("password")] = wifi.password;
                return m;
            }
        }
    }
    return {};
}

int CrackTargetTreeModel::exportCracked(const QString& filePath,
                                       const QString& passwordTxtPath,
                                       const QString& crackedTxtPath) const
{
    std::unordered_map<std::string, std::string> pwdByKey;
    bool needIngest = false;
    for (const auto& file : m_files) {
        for (const auto& wifi : file.wifis) {
            if (wifi.cracked && !wifi.duplicate && wifi.enabled && wifi.password.isEmpty()) {
                needIngest = true;
                break;
            }
        }
        if (needIngest)
            break;
    }

    if (needIngest) {
        std::scoped_lock lk(PathUtils::historyWriteMutex());
        auto ingest = [&](const QString& path) {
            if (path.isEmpty() || !QFileInfo::exists(path))
                return;
            for (const auto& e : CrackedListParser::parseFile(PathUtils::toPath(path))) {
                if (!e.password.empty())
                    pwdByKey[CrackedListParser::apKey(e)] = e.password;
            }
        };
        ingest(crackedTxtPath);
        ingest(passwordTxtPath);
    }

    QStringList lines;
    for (const auto& file : m_files) {
        for (const auto& wifi : file.wifis) {
            if (!wifi.cracked || wifi.duplicate || !wifi.enabled)
                continue;

            QString essid = wifi.essid;
            essid.replace(QLatin1Char('\r'), QLatin1Char(' '))
                 .replace(QLatin1Char('\n'), QLatin1Char(' '))
                 .replace(QLatin1Char('\t'), QLatin1Char(' '));

            QString pwd = wifi.password;
            if (pwd.isEmpty()) {
                const auto it = pwdByKey.find(apKey(wifi).toStdString());
                if (it != pwdByKey.end())
                    pwd = QString::fromStdString(it->second);
            }
            lines.append(pwd.isEmpty() ? essid : essid + QLatin1Char('\t') + pwd);
        }
    }

    if (lines.isEmpty())
        return 0;
    if (filePath.isEmpty())
        return -1;

    const QFileInfo info(filePath);
    QDir().mkpath(info.absolutePath());

    QFile outFile(filePath);
    if (!outFile.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return -1;

    QByteArray data;
    data.reserve((lines.size() * 32) + 3);
    data.append("\xEF\xBB\xBF");
    for (const auto& line : lines)
        data.append(line.toUtf8()).append('\n');

    if (outFile.write(data) != data.size())
        return -1;

    return lines.size();
}

void CrackTargetTreeModel::copyToClipboard(const QString& text) const
{
    if (auto* cb = QGuiApplication::clipboard()) {
        cb->setText(text);
    }
}

int CrackTargetTreeModel::runningTargetCount() const
{
    return runningCount();
}

QStringList CrackTargetTreeModel::activeTargetSummaries() const
{
    QStringList summaries;
    for (const auto& file : m_files) {
        for (const auto& wifi : file.wifis) {
            if (!wifi.enabled || wifi.duplicate)
                continue;
            if (m_filterSkipped && (wifi.skipped || wifi.cracked))
                continue;
            summaries.push_back(QStringLiteral("%1 (%2)").arg(wifi.essid, formatMac(wifi.mac)));
        }
    }
    return summaries;
}

int CrackTargetTreeModel::allWifiCount() const
{
    int count = 0;
    for (const auto& file : m_files)
        count += file.wifis.size();
    return count;
}

int CrackTargetTreeModel::totalCount() const
{
    // 非重复的有效总数
    int count = 0;
    for (const auto& file : m_files) {
        for (const auto& w : file.wifis) {
            if (!w.duplicate)
                ++count;
        }
    }
    return count;
}

int CrackTargetTreeModel::pendingCount() const
{
    int count = 0;
    for (const auto& file : m_files) {
        for (const auto& w : file.wifis) {
            if (!w.duplicate && !w.cracked && (!m_filterSkipped || !w.skipped) && w.enabled)
                ++count;
        }
    }
    return count;
}

int CrackTargetTreeModel::crackedCount() const
{
    int count = 0;
    for (const auto& file : m_files) {
        for (const auto& w : file.wifis) {
            if (!w.duplicate && w.cracked)
                ++count;
        }
    }
    return count;
}

int CrackTargetTreeModel::runningCount() const
{
    int count = 0;
    for (const auto& file : m_files) {
        for (const auto& w : file.wifis) {
            if (m_running && w.enabled && !w.duplicate
                && (!m_filterSkipped || !w.skipped) && !w.cracked)
                ++count;
        }
    }
    return count;
}

int CrackTargetTreeModel::ranCount() const
{
    int count = 0;
    for (const auto& file : m_files) {
        for (const auto& w : file.wifis) {
            if (!w.duplicate && w.skipped)
                ++count;
        }
    }
    return count;
}

int CrackTargetTreeModel::skippedCount() const
{
    if (!m_filterSkipped)
        return 0;
    int count = 0;
    for (const auto& file : m_files) {
        for (const auto& w : file.wifis) {
            if (!w.duplicate && (w.skipped || w.cracked))
                ++count;
        }
    }
    return count;
}

void CrackTargetTreeModel::setFilterSkipped(bool filter)
{
    if (m_filterSkipped == filter)
        return;
    m_filterSkipped = filter;
    rebuildVisibleRows();
    emit filterSkippedChanged();
    emit runningCountChanged();
    emit pendingCountChanged();
    emit skippedCountChanged();
}

void CrackTargetTreeModel::setHideDuplicates(bool hide)
{
    if (m_hideDuplicates == hide)
        return;
    m_hideDuplicates = hide;
    rebuildVisibleRows();
    emit hideDuplicatesChanged();
}

void CrackTargetTreeModel::setHideEmpty(bool hide)
{
    if (m_hideEmpty == hide)
        return;
    m_hideEmpty = hide;
    rebuildVisibleRows();
    emit hideEmptyChanged();
}

void CrackTargetTreeModel::setHideParent(bool hide)
{
    if (m_hideParent == hide)
        return;
    m_hideParent = hide;
    rebuildVisibleRows();
    emit hideParentChanged();
}

void CrackTargetTreeModel::setRunning(bool r)
{
    if (m_running == r)
        return;
    m_running = r;
    rebuildVisibleRows();
    emit runningChanged();
    emit runningCountChanged();
    emit pendingCountChanged();
}

void CrackTargetTreeModel::setLoading(bool l)
{
    if (m_loading == l)
        return;
    m_loading = l;
    rebuildVisibleRows();
    emit loadingChanged();
    if (!m_visibleRows.isEmpty()) {
        emit dataChanged(index(0, 0), index(m_visibleRows.size() - 1, 0),
                         {StatusRole, StatusCodeRole});
    }
}

void CrackTargetTreeModel::setFilterChip(const QString& chip)
{
    if (m_filterChip == chip)
        return;
    m_filterChip = chip;
    rebuildVisibleRows();
    emit filterChipChanged();
}

void CrackTargetTreeModel::setSearchKeyword(const QString& keyword)
{
    if (m_searchKeyword == keyword)
        return;
    m_searchKeyword = keyword.trimmed();
    rebuildVisibleRows();
    emit searchKeywordChanged();
}

bool CrackTargetTreeModel::passesFilterChip(const WifiNode& wifi) const
{
    if (m_filterChip == QStringLiteral("pending")) {
        return !wifi.duplicate && !wifi.cracked && (!m_filterSkipped || !wifi.skipped) && wifi.enabled;
    }
    if (m_filterChip == QStringLiteral("running")) {
        return m_running && wifi.enabled && !wifi.duplicate &&
               (!m_filterSkipped || !wifi.skipped) && !wifi.cracked;
    }
    if (m_filterChip == QStringLiteral("cracked")) {
        return wifi.cracked;
    }
    if (m_filterChip == QStringLiteral("ran")) {
        return wifi.skipped;
    }
    if (m_filterChip == QStringLiteral("skipped")) {
        return m_filterSkipped && (wifi.skipped || wifi.cracked);
    }
    return true; // "all"
}

bool CrackTargetTreeModel::passesSearch(const WifiNode& wifi, const FileNode& file) const
{
    if (m_searchKeyword.isEmpty())
        return true;
    if (wifi.essid.contains(m_searchKeyword, Qt::CaseInsensitive))
        return true;
    if (wifi.mac.contains(m_searchKeyword, Qt::CaseInsensitive))
        return true;
    if (formatMac(wifi.mac).contains(m_searchKeyword, Qt::CaseInsensitive))
        return true;
    if (file.fileName.contains(m_searchKeyword, Qt::CaseInsensitive))
        return true;
    return false;
}

void CrackTargetTreeModel::rebuildVisibleRows()
{
    beginResetModel();
    m_visibleRows.clear();

    const bool filterActive = (m_filterChip != QStringLiteral("all") || !m_searchKeyword.isEmpty());

    for (int f = 0; f < m_files.size(); ++f) {
        const auto& file = m_files[f];
        QVector<int> matchingWifiIndices;

        for (int w = 0; w < file.wifis.size(); ++w) {
            const auto& wifi = file.wifis[w];
            if (m_hideDuplicates && wifi.duplicate)
                continue;
            if (!passesFilterChip(wifi))
                continue;
            if (!passesSearch(wifi, file))
                continue;
            matchingWifiIndices.push_back(w);
        }

        if (filterActive && matchingWifiIndices.isEmpty())
            continue;

        // 隐藏空包：根据当前是否有显示的子项来决定！
        // 若勾选「隐藏空包」，且该文件当前没有任何显示的子 WIFI 目标（且非待转换状态），跳过展示
        if (m_hideEmpty && matchingWifiIndices.isEmpty() && file.status != tr("待转换"))
            continue;

        // 若未开启「隐藏父项」，添加文件行
        if (!m_hideParent) {
            m_visibleRows.push_back({NodeType::File, f, -1});
        }

        // 若隐藏了父项，直接平铺展示所有匹配的子项；否则在展开时添加子 WIFI 行
        if (m_hideParent || file.expanded) {
            for (int w : matchingWifiIndices) {
                m_visibleRows.push_back({NodeType::Wifi, f, w});
            }
        }
    }

    endResetModel();
}

} // namespace wifitools
