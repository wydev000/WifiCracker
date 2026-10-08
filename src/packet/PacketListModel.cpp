#include "PacketListModel.h"

#include <QStringList>

#include <algorithm>
#include <unordered_map>

namespace wifitools {

namespace {
// 与 RanApExcluder::normalizeMac 同口径：大小写/冒号/横线/点不敏感，只留 12 hex。
QString normMacKey(const QString& s, QString* display = nullptr)
{
    QString hex;
    hex.reserve(12);
    for (const QChar c : s) {
        if (c.isDigit() || (c.toLower() >= u'a' && c.toLower() <= u'f'))
            hex.append(c.toLower());
    }
    if (display) {
        if (hex.size() == 12) {
            QStringList parts;
            for (int i = 0; i < 12; i += 2)
                parts << hex.mid(i, 2);
            *display = parts.join(u':');
        } else {
            *display = s;
        }
    }
    return hex.size() == 12 ? hex : QString();
}
} // namespace

PacketListModel::PacketListModel(QObject* parent)
    : QAbstractListModel(parent)
{
}

int PacketListModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid())
        return 0;
    return static_cast<int>(m_visible.size());
}

QVariant PacketListModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_visible.size())
        return {};
    const int src = m_visible[index.row()];
    if (src < 0 || src >= m_items.size())
        return {};
    const auto& item = m_items[src];
    switch (role) {
    case IndexRole:       return static_cast<qulonglong>(item.index);
    case BssidRole:       return item.bssid;
    case StaRole:         return item.sta;
    case FrameTypeRole:   return item.frameType;
    case RssiRole:        return item.hasSignal ? QVariant(item.rssiDbm) : QVariant();
    case HasSignalRole:   return item.hasSignal;
    case ChannelRole:     return item.channel;
    case FreqMhzRole:     return item.freqMhz;
    case TimestampUsRole: return static_cast<qulonglong>(item.timestampUs);
    case LenRole:         return item.len;
    default:              return {};
    }
}

QHash<int, QByteArray> PacketListModel::roleNames() const
{
    return {
        {IndexRole,       "pktIndex"},
        {BssidRole,       "bssid"},
        {StaRole,         "sta"},
        {FrameTypeRole,   "frameType"},
        {RssiRole,        "rssi"},
        {HasSignalRole,   "hasSignal"},
        {ChannelRole,     "channel"},
        {FreqMhzRole,     "freqMhz"},
        {TimestampUsRole, "timestampUs"},
        {LenRole,         "pktLen"},
    };
}

void PacketListModel::setRows(const QVariantList& rows)
{
    beginResetModel();
    m_items.clear();
    m_items.reserve(rows.size());
    for (const auto& v : rows) {
        const QVariantMap r = v.toMap();
        PacketListItem item;
        item.index = r.value(QStringLiteral("index")).toULongLong();
        item.bssid = r.value(QStringLiteral("bssid")).toString();
        item.sta = r.value(QStringLiteral("sta")).toString();
        item.frameType = r.value(QStringLiteral("frameType")).toString();
        item.hasSignal = r.value(QStringLiteral("hasSignal")).toBool()
            || r.contains(QStringLiteral("rssi"));
        if (r.contains(QStringLiteral("rssi")))
            item.rssiDbm = r.value(QStringLiteral("rssi")).toInt();
        item.channel = r.value(QStringLiteral("channel")).toInt();
        item.freqMhz = r.value(QStringLiteral("freqMhz")).toInt();
        item.timestampUs = r.value(QStringLiteral("timestampUs")).toULongLong();
        item.len = r.value(QStringLiteral("len")).toUInt();
        m_items.push_back(item);
    }
    // 新一轮预览：清空旧过滤条件（避免旧条件藏住新包表），重建聚合。
    m_bssidFilter.clear();
    m_filterKey.clear();
    m_filterActive = false;
    rebuildDerived();
    endResetModel();
    emit filterChanged();
    emit apSummaryChanged();
}

QString PacketListModel::normBssid(const QString& s)
{
    return normMacKey(s);
}

void PacketListModel::rebuildDerived()
{
    // 可见行：未激活=全部保序；激活=规整 MAC 精确匹配（保序，只藏不排）。
    // 非法输入（规整 key 为空）只能匹配同为空 BSSID 行，不会"意外全显"。
    m_visible.clear();
    m_visible.reserve(m_items.size());
    const QString key = m_filterKey;
    for (int i = 0; i < m_items.size(); ++i) {
        if (!m_filterActive || normMacKey(m_items[i].bssid) == key)
            m_visible.push_back(i);
    }
    // 聚合：按规整 key 分组计数（空 BSSID 单独成组，key=""），按 count 降序。
    std::unordered_map<QString, int> counts;
    std::unordered_map<QString, QString> display;
    counts.reserve(static_cast<std::size_t>(m_items.size() * 2 + 1));
    for (const auto& it : m_items) {
        QString shown;
        const QString k = normMacKey(it.bssid, &shown);
        auto c = counts.find(k);
        if (c == counts.end()) {
            counts.emplace(k, 1);
            display.emplace(k, shown);
        } else {
            ++c->second;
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
}

int PacketListModel::applyBssidFilter(const QString& bssid)
{
    const QString key = normMacKey(bssid);
    // 非法 MAC（凑不满 12 hex）仍激活过滤但记为"无匹配哨兵"（"\x01" 不可能等于任何规整 key），
    // 保证"点不存在的 AP → 0 行 + 明确提示"，而不是"意外全显"。
    // 展示串：合法 MAC 显示规整冒号形；空 BSSID 组显示 "—"；非法输入原样回显。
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
    beginResetModel();
    m_filterKey = stored;
    m_bssidFilter = shown;
    m_filterActive = true;
    rebuildDerived();
    endResetModel();
    emit filterChanged();
    emit apSummaryChanged();
    return static_cast<int>(m_visible.size());
}

void PacketListModel::clearBssidFilter()
{
    if (!m_filterActive)
        return;
    beginResetModel();
    m_bssidFilter.clear();
    m_filterKey.clear();
    m_filterActive = false;
    rebuildDerived();
    endResetModel();
    emit filterChanged();
    emit apSummaryChanged();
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
    if (m_items.isEmpty() && m_totalPackets == 0 && !m_truncated && !m_filterActive)
        return;
    beginResetModel();
    m_items.clear();
    m_visible.clear();
    m_apSummary.clear();
    m_bssidFilter.clear();
    m_filterKey.clear();
    m_filterActive = false;
    m_totalPackets = 0;
    m_truncated = false;
    endResetModel();
    emit metaChanged();
    emit filterChanged();
    emit apSummaryChanged();
}

} // namespace wifitools
