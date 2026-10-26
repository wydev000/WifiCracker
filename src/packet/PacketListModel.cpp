#include "PacketListModel.h"
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <algorithm>
#include <unordered_map>
#include <vector>

namespace wifitools {

namespace {

QString normalizeMacKey(const QString& raw, QString* formatted)
{
    QString hex;
    hex.reserve(raw.size());
    for (const QChar c : raw) {
        const char16_t u = c.unicode();
        if ((u >= u'0' && u <= u'9') || (u >= u'a' && u <= u'f'))
            hex.append(c.toLower());
        else if (u >= u'A' && u <= u'F')
            hex.append(c.toLower());
    }
    if (hex.size() != 12) {
        if (formatted)
            *formatted = raw.trimmed();
        return QString();
    }
    if (formatted) {
        QStringList parts;
        for (int i = 0; i < 12; i += 2)
            parts << hex.mid(i, 2);
        *formatted = parts.join(u':');
    }
    return hex;
}

} // namespace

QString PacketListModel::normMacKey(const QString& raw, QString* formatted)
{
    return normalizeMacKey(raw, formatted);
}

PacketListModel::PacketListModel(QObject* parent)
    : QAbstractListModel(parent)
{
}

int PacketListModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid())
        return 0;
    return static_cast<int>(m_visibleRows.size());
}

int PacketListModel::allPacketCount() const
{
    if (m_files.isEmpty())
        return static_cast<int>(m_legacyPackets.size());
    int sum = 0;
    for (const auto& f : m_files)
        sum += static_cast<int>(f.packets.size());
    return sum;
}

bool PacketListModel::allEnabled() const
{
    if (m_files.isEmpty())
        return true;
    for (const auto& f : m_files) {
        if (!f.enabled)
            return false;
    }
    return true;
}

void PacketListModel::setHideParent(bool hide)
{
    if (m_hideParent == hide)
        return;
    m_hideParent = hide;
    emit hideParentChanged();
    rebuildDerived();
}

void PacketListModel::setHideEmpty(bool hide)
{
    if (m_hideEmpty == hide)
        return;
    m_hideEmpty = hide;
    emit hideEmptyChanged();
    rebuildDerived();
}

QVariant PacketListModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid())
        return {};
    const int r = index.row();
    if (r < 0 || r >= m_visibleRows.size())
        return {};

    const auto& vr = m_visibleRows[r];

    if (vr.type == PacketNodeType::File) {
        if (vr.fileIndex < 0 || vr.fileIndex >= m_files.size())
            return {};
        const auto& file = m_files[vr.fileIndex];

        switch (role) {
        case NodeTypeRole:      return static_cast<int>(PacketNodeType::File); // 0
        case FileIndexRole:     return vr.fileIndex;
        case PacketIndexRole:   return -1;
        case ExpandedRole:      return file.expanded;
        case EnabledRole:       return file.enabled;
        case FilePathRole:      return file.filePath;
        case FileNameRole:      return file.fileName;
        case NameRole:          return file.fileName;
        case EssidRole:         return QString();
        case StatusRole:        return file.status.isEmpty() ? (file.loaded ? QString(QString::number(file.packets.size()) + QStringLiteral(" 帧")) : QStringLiteral("未加载明细")) : file.status;
        case PacketCountRole:   return static_cast<int>(file.packets.size());
        case IsPlaceholderRole: return !file.loaded;
        default:                return {};
        }
    }

    // vr.type == PacketNodeType::Packet
    const PacketItem* pkt = nullptr;
    QString fileBelongName = m_fileName;

    if (vr.fileIndex >= 0 && vr.fileIndex < m_files.size()) {
        const auto& file = m_files[vr.fileIndex];
        fileBelongName = file.fileName;
        if (vr.packetIndex >= 0 && vr.packetIndex < file.packets.size())
            pkt = &file.packets[vr.packetIndex];
    } else if (vr.packetIndex >= 0 && vr.packetIndex < m_legacyPackets.size()) {
        pkt = &m_legacyPackets[vr.packetIndex];
    }

    if (!pkt)
        return {};

    switch (role) {
    case NodeTypeRole:      return static_cast<int>(PacketNodeType::Packet); // 1
    case FileIndexRole:     return vr.fileIndex;
    case PacketIndexRole:   return vr.packetIndex;
    case ExpandedRole:      return false;
    case EnabledRole:       return true;
    case FilePathRole:      return vr.fileIndex >= 0 ? m_files[vr.fileIndex].filePath : QString();
    case FileNameRole:      return fileBelongName;
    case NameRole:          return pkt->essid;
    case EssidRole:         return pkt->essid;
    case StatusRole:        return QString();
    case PacketCountRole:   return 1;
    case IndexRole:         return static_cast<qulonglong>(pkt->index);
    case BssidRole:         return pkt->bssid;
    case StaRole:           return pkt->sta;
    case FrameTypeRole:     return pkt->frameType;
    case RssiRole:          return pkt->hasSignal ? QVariant(pkt->rssiDbm) : QVariant();
    case HasSignalRole:     return pkt->hasSignal;
    case ChannelRole:       return pkt->channel;
    case FreqMhzRole:       return pkt->freqMhz;
    case TimestampUsRole:   return static_cast<qulonglong>(pkt->timestampUs);
    case LenRole:           return pkt->len;
    case IsPlaceholderRole: return false;
    default:                return {};
    }
}

QHash<int, QByteArray> PacketListModel::roleNames() const
{
    return {
        {NodeTypeRole,       "nodeType"},
        {FileIndexRole,      "fileIndex"},
        {PacketIndexRole,    "packetIndex"},
        {ExpandedRole,       "expanded"},
        {EnabledRole,        "enabled"},
        {FilePathRole,       "filePath"},
        {FileNameRole,       "fileName"},
        {NameRole,           "name"},
        {EssidRole,          "essid"},
        {StatusRole,         "status"},
        {PacketCountRole,    "packetCount"},
        {IndexRole,          "pktIndex"},
        {BssidRole,          "bssid"},
        {StaRole,            "sta"},
        {FrameTypeRole,      "frameType"},
        {RssiRole,           "rssi"},
        {HasSignalRole,      "hasSignal"},
        {ChannelRole,        "channel"},
        {FreqMhzRole,        "freqMhz"},
        {TimestampUsRole,    "timestampUs"},
        {LenRole,            "pktLen"},
        {IsPlaceholderRole,  "isPlaceholder"},
    };
}

void PacketListModel::setFileName(const QString& name)
{
    if (m_fileName != name) {
        m_fileName = name;
        emit fileNameChanged();
    }
}

void PacketListModel::addFiles(const QStringList& paths)
{
    if (paths.isEmpty())
        return;
    for (const auto& raw : paths) {
        QString p = raw;
        if (p.startsWith(QStringLiteral("file:///")))
            p = p.mid(8);
        const QString norm = QDir::toNativeSeparators(QFileInfo(p).absoluteFilePath());
        if (norm.isEmpty())
            continue;
        bool exists = false;
        for (const auto& f : m_files) {
            if (f.filePath == norm) {
                exists = true;
                break;
            }
        }
        if (!exists) {
            PacketFileNode fn;
            fn.filePath = norm;
            fn.fileName = QFileInfo(norm).fileName();
            fn.status = QStringLiteral("待预览");
            fn.enabled = true;
            fn.expanded = true;
            fn.loaded = false;
            m_files.push_back(fn);
        }
    }
    rebuildDerived();
}

void PacketListModel::removeFile(int fileIndex)
{
    if (fileIndex < 0 || fileIndex >= m_files.size())
        return;
    m_files.removeAt(fileIndex);
    rebuildDerived();
}

void PacketListModel::removeFileByName(const QString& fileName)
{
    if (fileName.isEmpty())
        return;
    for (int i = 0; i < m_files.size(); ++i) {
        if (m_files[i].fileName == fileName) {
            m_files.removeAt(i);
            rebuildDerived();
            return;
        }
    }
}

void PacketListModel::setExpanded(int fileIndex, bool expanded)
{
    if (fileIndex < 0 || fileIndex >= m_files.size())
        return;
    if (m_files[fileIndex].expanded == expanded)
        return;
    m_files[fileIndex].expanded = expanded;
    rebuildDerived();
}

void PacketListModel::toggleExpanded(int fileIndex)
{
    if (fileIndex < 0 || fileIndex >= m_files.size())
        return;
    setExpanded(fileIndex, !m_files[fileIndex].expanded);
}

void PacketListModel::expandAll()
{
    bool changed = false;
    for (auto& f : m_files) {
        if (!f.expanded) {
            f.expanded = true;
            changed = true;
        }
    }
    if (changed)
        rebuildDerived();
}

void PacketListModel::collapseAll()
{
    bool changed = false;
    for (auto& f : m_files) {
        if (f.expanded) {
            f.expanded = false;
            changed = true;
        }
    }
    if (changed)
        rebuildDerived();
}

void PacketListModel::setFileEnabled(int fileIndex, bool enabled)
{
    if (fileIndex < 0 || fileIndex >= m_files.size())
        return;
    if (m_files[fileIndex].enabled == enabled)
        return;
    m_files[fileIndex].enabled = enabled;
    emit selectionChanged();
    if (!m_visibleRows.isEmpty()) {
        emit dataChanged(index(0, 0), index(static_cast<int>(m_visibleRows.size()) - 1, 0), {EnabledRole});
    }
}

void PacketListModel::selectAll(bool enabled)
{
    for (auto& f : m_files)
        f.enabled = enabled;
    emit selectionChanged();
    if (!m_visibleRows.isEmpty()) {
        emit dataChanged(index(0, 0), index(static_cast<int>(m_visibleRows.size()) - 1, 0), {EnabledRole});
    }
}

void PacketListModel::invertSelection()
{
    for (auto& f : m_files)
        f.enabled = !f.enabled;
    emit selectionChanged();
    if (!m_visibleRows.isEmpty()) {
        emit dataChanged(index(0, 0), index(static_cast<int>(m_visibleRows.size()) - 1, 0), {EnabledRole});
    }
}

QStringList PacketListModel::enabledFiles() const
{
    QStringList res;
    for (const auto& f : m_files) {
        if (f.enabled)
            res << f.filePath;
    }
    return res;
}

QStringList PacketListModel::allFiles() const
{
    QStringList res;
    for (const auto& f : m_files)
        res << f.filePath;
    return res;
}

QString PacketListModel::getFilePath(int fileIndex) const
{
    if (fileIndex >= 0 && fileIndex < m_files.size())
        return m_files[fileIndex].filePath;
    return QString();
}

int PacketListModel::findFileIndex(const QString& pathOrName) const
{
    if (pathOrName.isEmpty())
        return -1;
    for (int i = 0; i < m_files.size(); ++i) {
        if (m_files[i].filePath == pathOrName || m_files[i].fileName == pathOrName)
            return i;
    }
    return -1;
}

void PacketListModel::setFileStatus(int fileIndex, const QString& status)
{
    if (fileIndex >= 0 && fileIndex < m_files.size()) {
        m_files[fileIndex].status = status;
        if (!m_visibleRows.isEmpty()) {
            emit dataChanged(index(0, 0), index(static_cast<int>(m_visibleRows.size()) - 1, 0), {StatusRole});
        }
    }
}

void PacketListModel::ensureFilePlaceholder(const QString& fileName)
{
    if (fileName.isEmpty())
        return;
    for (const auto& f : m_files) {
        if (f.fileName == fileName)
            return;
    }
    PacketFileNode fn;
    fn.filePath = fileName;
    fn.fileName = fileName;
    fn.status = QStringLiteral("待预览");
    fn.enabled = true;
    fn.expanded = true;
    fn.loaded = false;
    m_files.push_back(fn);
    rebuildDerived();
}

int PacketListModel::packetCountForFile(const QString& fileName) const
{
    for (const auto& f : m_files) {
        if (f.fileName == fileName)
            return static_cast<int>(f.packets.size());
    }
    return 0;
}

bool PacketListModel::isFilePlaceholder(const QString& fileName) const
{
    for (const auto& f : m_files) {
        if (f.fileName == fileName)
            return !f.loaded;
    }
    return true;
}

void PacketListModel::setRows(const QVariantList& rows)
{
    m_legacyPackets.clear();
    m_legacyPackets.reserve(rows.size());
    for (const auto& v : rows) {
        const QVariantMap r = v.toMap();
        PacketItem item;
        item.index = r.value(QStringLiteral("index")).toULongLong();
        item.bssid = r.value(QStringLiteral("bssid")).toString();
        item.sta = r.value(QStringLiteral("sta")).toString();
        item.frameType = r.value(QStringLiteral("frameType")).toString();
        item.essid = r.value(QStringLiteral("essid")).toString();
        if (item.essid.isEmpty() && r.contains(QStringLiteral("name")))
            item.essid = r.value(QStringLiteral("name")).toString();
        item.hasSignal = r.value(QStringLiteral("hasSignal")).toBool()
            || r.contains(QStringLiteral("rssi"));
        if (r.contains(QStringLiteral("rssi")))
            item.rssiDbm = r.value(QStringLiteral("rssi")).toInt();
        item.channel = r.value(QStringLiteral("channel")).toInt();
        item.freqMhz = r.value(QStringLiteral("freqMhz")).toInt();
        item.timestampUs = r.value(QStringLiteral("timestampUs")).toULongLong();
        item.len = r.value(QStringLiteral("len")).toUInt();
        m_legacyPackets.push_back(item);
    }

    if (!m_files.isEmpty()) {
        m_files[0].packets = m_legacyPackets;
        m_files[0].loaded = true;
        m_files[0].status = QString(QString::number(m_legacyPackets.size()) + QStringLiteral(" 帧"));
    }

    m_bssidFilter.clear();
    m_filterKey.clear();
    m_filterActive = false;
    rebuildDerived();
    emit filterChanged();
}

void PacketListModel::setFilePackets(const QString& fileName, const QVariantList& rows)
{
    int fIdx = findFileIndex(fileName);
    if (fIdx < 0) {
        PacketFileNode fn;
        fn.filePath = fileName;
        fn.fileName = fileName;
        fn.enabled = true;
        fn.expanded = true;
        m_files.push_back(fn);
        fIdx = static_cast<int>(m_files.size()) - 1;
    }

    auto& file = m_files[fIdx];
    file.packets.clear();
    file.packets.reserve(rows.size());
    for (const auto& v : rows) {
        const QVariantMap r = v.toMap();
        PacketItem item;
        item.index = r.value(QStringLiteral("index")).toULongLong();
        item.bssid = r.value(QStringLiteral("bssid")).toString();
        item.sta = r.value(QStringLiteral("sta")).toString();
        item.frameType = r.value(QStringLiteral("frameType")).toString();
        item.essid = r.value(QStringLiteral("essid")).toString();
        if (item.essid.isEmpty() && r.contains(QStringLiteral("name")))
            item.essid = r.value(QStringLiteral("name")).toString();
        item.hasSignal = r.value(QStringLiteral("hasSignal")).toBool()
            || r.contains(QStringLiteral("rssi"));
        if (r.contains(QStringLiteral("rssi")))
            item.rssiDbm = r.value(QStringLiteral("rssi")).toInt();
        item.channel = r.value(QStringLiteral("channel")).toInt();
        item.freqMhz = r.value(QStringLiteral("freqMhz")).toInt();
        item.timestampUs = r.value(QStringLiteral("timestampUs")).toULongLong();
        item.len = r.value(QStringLiteral("len")).toUInt();
        file.packets.push_back(item);
    }
    file.loaded = true;
    file.status = QString(QString::number(file.packets.size()) + QStringLiteral(" 帧"));
    rebuildDerived();
}

void PacketListModel::setMeta(quint64 totalPackets, bool truncated)
{
    if (m_totalPackets == totalPackets && m_truncated == truncated)
        return;
    m_totalPackets = totalPackets;
    m_truncated = truncated;
    emit metaChanged();
}

void PacketListModel::clear()
{
    beginResetModel();
    m_files.clear();
    m_legacyPackets.clear();
    m_visibleRows.clear();
    m_apSummary.clear();
    m_bssidFilter.clear();
    m_filterKey.clear();
    m_filterActive = false;
    m_nameFilter.clear();
    m_channelFilter.clear();
    m_totalPackets = 0;
    m_truncated = false;
    endResetModel();
    emit metaChanged();
    emit filterChanged();
    emit apSummaryChanged();
    emit fileCountChanged();
    emit allPacketCountChanged();
}

int PacketListModel::applyBssidFilter(const QString& bssid)
{
    const QString key = normMacKey(bssid);
    QString shown;
    if (!key.isEmpty()) {
        QStringList parts;
        for (int i = 0; i < 12; i += 2)
            parts << key.mid(i, 2);
        shown = parts.join(u':');
    } else if (bssid.trimmed().isEmpty()) {
        shown = QStringLiteral("—");
    } else {
        shown = bssid.trimmed();
    }
    const QString stored = key.isEmpty() && !bssid.trimmed().isEmpty()
        ? QStringLiteral("\x01")
        : key;
    m_filterKey = stored;
    m_bssidFilter = shown;
    m_filterActive = true;
    rebuildDerived();
    emit filterChanged();

    // 统计匹配的 Packet 行数
    int matchedPackets = 0;
    for (const auto& vr : m_visibleRows) {
        if (vr.type == PacketNodeType::Packet)
            ++matchedPackets;
    }
    return matchedPackets;
}

void PacketListModel::clearBssidFilter()
{
    if (!m_filterActive)
        return;
    m_bssidFilter.clear();
    m_filterKey.clear();
    m_filterActive = false;
    rebuildDerived();
    emit filterChanged();
}

void PacketListModel::setFrameTypeFilter(const QString& ft)
{
    if (m_frameTypeFilter != ft) {
        m_frameTypeFilter = ft;
        rebuildDerived();
        emit filterChanged();
    }
}

void PacketListModel::setNameFilter(const QString& name)
{
    if (m_nameFilter != name) {
        m_nameFilter = name;
        rebuildDerived();
        emit filterChanged();
    }
}

void PacketListModel::setChannelFilter(const QString& ch)
{
    if (m_channelFilter != ch) {
        m_channelFilter = ch;
        rebuildDerived();
        emit filterChanged();
    }
}

void PacketListModel::setMinRssiFilter(int rssi)
{
    if (m_minRssiFilter != rssi) {
        m_minRssiFilter = rssi;
        if (m_minRssiFilterEnabled)
            rebuildDerived();
        emit filterChanged();
    }
}

void PacketListModel::setMinRssiFilterEnabled(bool en)
{
    if (m_minRssiFilterEnabled != en) {
        m_minRssiFilterEnabled = en;
        rebuildDerived();
        emit filterChanged();
    }
}

void PacketListModel::rebuildDerived()
{
    beginResetModel();
    m_visibleRows.clear();

    auto packetMatches = [this](const PacketItem& it) -> bool {
        if (m_filterActive && normMacKey(it.bssid) != m_filterKey)
            return false;
        if (!m_nameFilter.trimmed().isEmpty()) {
            if (!it.essid.contains(m_nameFilter.trimmed(), Qt::CaseInsensitive))
                return false;
        }
        if (!m_frameTypeFilter.trimmed().isEmpty()) {
            const QStringList allowed = m_frameTypeFilter.split(QChar(','), Qt::SkipEmptyParts);
            bool match = false;
            for (const QString& a : allowed) {
                if (it.frameType.contains(a.trimmed(), Qt::CaseInsensitive)) {
                    match = true;
                    break;
                }
            }
            if (!match)
                return false;
        }
        if (!m_channelFilter.trimmed().isEmpty()) {
            if (it.channel > 0) {
                const QStringList parts = m_channelFilter.split(QRegularExpression(QStringLiteral("[,\\s]+")), Qt::SkipEmptyParts);
                bool match = false;
                for (const QString& p : parts) {
                    bool ok = false;
                    const int ch = p.toInt(&ok);
                    if (ok && ch == it.channel) {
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
        if (m_minRssiFilterEnabled && it.hasSignal) {
            if (it.rssiDbm < m_minRssiFilter)
                return false;
        }
        return true;
    };

    if (m_files.isEmpty() && !m_legacyPackets.isEmpty()) {
        // 兼容模式：只有包无文件（直接调用 setRows 场景）
        for (int i = 0; i < m_legacyPackets.size(); ++i) {
            if (packetMatches(m_legacyPackets[i])) {
                m_visibleRows.push_back({PacketNodeType::Packet, -1, i});
            }
        }
    } else {
        for (int f = 0; f < m_files.size(); ++f) {
            const auto& file = m_files[f];
            QVector<int> matchingIndices;
            for (int p = 0; p < file.packets.size(); ++p) {
                if (packetMatches(file.packets[p])) {
                    matchingIndices.push_back(p);
                }
            }

            if (m_hideEmpty && matchingIndices.isEmpty() && file.packets.isEmpty())
                continue;

            // 未平铺（树状层级）时，插入文件节点
            if (!m_hideParent) {
                m_visibleRows.push_back({PacketNodeType::File, f, -1});
            }

            // 平铺显示或展开时，插入匹配的报文节点
            if (m_hideParent || file.expanded) {
                for (int p : matchingIndices) {
                    m_visibleRows.push_back({PacketNodeType::Packet, f, p});
                }
            }
        }
    }

    rebuildApSummary();
    endResetModel();
    emit fileCountChanged();
    emit allPacketCountChanged();
}

void PacketListModel::rebuildApSummary()
{
    std::unordered_map<QString, int> counts;
    std::unordered_map<QString, QString> display;

    auto countPacket = [&](const PacketItem& it) {
        QString shown;
        const QString k = normMacKey(it.bssid, &shown);
        auto c = counts.find(k);
        if (c == counts.end()) {
            counts.emplace(k, 1);
            display.emplace(k, shown);
        } else {
            ++c->second;
        }
    };

    if (m_files.isEmpty()) {
        for (const auto& it : m_legacyPackets)
            countPacket(it);
    } else {
        for (const auto& f : m_files) {
            for (const auto& it : f.packets)
                countPacket(it);
        }
    }

    struct AggRow { QString bssid; QString key; int count = 0; };
    std::vector<AggRow> agg;
    agg.reserve(counts.size());
    for (const auto& [k, c] : counts) {
        auto d = display.find(k);
        agg.push_back({d == display.end() ? QString() : d->second, k, c});
    }
    std::sort(agg.begin(), agg.end(), [](const AggRow& a, const AggRow& b) {
        if (a.count != b.count)
            return a.count > b.count;
        return a.bssid < b.bssid;
    });

    m_apSummary.clear();
    m_apSummary.reserve(static_cast<int>(agg.size()));
    for (const auto& a : agg) {
        QVariantMap m;
        m[QStringLiteral("bssid")] = a.bssid.isEmpty() ? QStringLiteral("—") : a.bssid;
        m[QStringLiteral("key")] = a.key;
        m[QStringLiteral("count")] = a.count;
        m_apSummary.push_back(m);
    }
    emit apSummaryChanged();
}

} // namespace wifitools
