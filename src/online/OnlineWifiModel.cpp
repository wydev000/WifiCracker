#include "OnlineWifiModel.h"

#include <algorithm>
#include <climits>

namespace wifitools {

OnlineWifiModel::OnlineWifiModel(QObject* parent)
    : QAbstractListModel(parent)
{
}

int OnlineWifiModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid())
        return 0;
    return m_rows.size();
}

QVariant OnlineWifiModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size())
        return {};
    const OnlineWifiRow& r = m_rows[index.row()];
    switch (role) {
    case SsidRole:           return r.ssid;
    case SignalRole:         return r.signal;
    case AuthenticationRole: return r.authentication.isEmpty() ? QStringLiteral("-") : r.authentication;
    case EncryptionRole:     return r.encryption.isEmpty() ? QStringLiteral("-") : r.encryption;
    case BssidRole:          return r.bssid.isEmpty() ? QStringLiteral("-") : r.bssid;
    case RssiRole:           return r.rssi.isEmpty() ? QStringLiteral("-") : r.rssi;
    case ChannelRole:        return r.channel.isEmpty() ? QStringLiteral("-") : r.channel;
    case FrequencyRole:      return formatFrequency(r.frequency);
    case CheckedRole:        return r.checked;
    case CrackedRole:        return r.cracked;
    case PasswordRole:       return r.password;
    case StatusRole:         return r.status.isEmpty() ? QStringLiteral("等待") : r.status;
    case TriedRole:          return r.tried;
    case TotalRole:          return r.total;
    default:                 return {};
    }
}

QHash<int, QByteArray> OnlineWifiModel::roleNames() const
{
    return {
        {SsidRole,           "ssid"},
        {SignalRole,         "signal"},
        {AuthenticationRole, "authentication"},
        {EncryptionRole,     "encryption"},
        {BssidRole,          "bssid"},
        {RssiRole,           "rssi"},
        {ChannelRole,        "channel"},
        {FrequencyRole,      "frequency"},
        {CheckedRole,        "checked"},
        {CrackedRole,        "cracked"},
        {PasswordRole,       "password"},
        {StatusRole,         "status"},
        {TriedRole,          "tried"},
        {TotalRole,          "total"},
    };
}

bool OnlineWifiModel::setData(const QModelIndex& index, const QVariant& value, int role)
{
    if (role != CheckedRole || !index.isValid() || index.row() < 0 || index.row() >= m_rows.size())
        return false;
    const bool checked = value.toBool();
    if (m_rows[index.row()].checked == checked)
        return true;
    m_rows[index.row()].checked = checked;
    emit dataChanged(index, index, {CheckedRole});
    emit checkedChanged();
    return true;
}

Qt::ItemFlags OnlineWifiModel::flags(const QModelIndex& index) const
{
    Qt::ItemFlags f = QAbstractListModel::flags(index);
    if (index.isValid())
        f |= Qt::ItemIsUserCheckable;
    return f;
}

void OnlineWifiModel::setNetworks(const std::vector<OnlineNetwork>& nets)
{
    std::vector<OnlineWifiRow> rows;
    rows.reserve(nets.size());
    for (const auto& n : nets)
        rows.push_back(rowFromNet(n));
    applyNetworks(std::move(rows));
}

void OnlineWifiModel::setNetworkMaps(const QVariantList& nets)
{
    std::vector<OnlineWifiRow> rows;
    rows.reserve(static_cast<size_t>(nets.size()));
    for (const QVariant& v : nets)
        rows.push_back(rowFromMap(v.toMap()));
    applyNetworks(std::move(rows));
}

QVariantList OnlineWifiModel::checkedTargets() const
{
    QVariantList out;
    for (const OnlineWifiRow& r : m_rows) {
        if (!r.checked)
            continue;
        QVariantMap t;
        t.insert(QStringLiteral("ssid"), r.ssid);
        t.insert(QStringLiteral("authentication"), r.authentication);
        t.insert(QStringLiteral("encryption"), r.encryption);
        t.insert(QStringLiteral("bssid"), r.bssid);
        out << t;
    }
    return out;
}

void OnlineWifiModel::setChecked(int row, bool checked)
{
    if (row < 0 || row >= m_rows.size())
        return;
    setData(index(row, 0), checked, CheckedRole);
}

void OnlineWifiModel::setCracked(const QString& ssid, const QString& password)
{
    for (int i = 0; i < m_rows.size(); ++i) {
        if (m_rows[i].ssid != ssid)
            continue;
        m_rows[i].cracked = true;
        m_rows[i].password = password;
        m_rows[i].status = QStringLiteral("已猜中");
        emit dataChanged(index(i, 0), index(i, 0), {CrackedRole, PasswordRole, StatusRole});
    }
}

void OnlineWifiModel::setCracked(const QString& bssid, const QString& ssid, const QString& password)
{
    const QString id = identityOf(bssid, ssid);
    for (int i = 0; i < m_rows.size(); ++i) {
        if (identityOf(m_rows[i].bssid, m_rows[i].ssid) != id)
            continue;
        m_rows[i].cracked = true;
        m_rows[i].password = password;
        m_rows[i].status = QStringLiteral("已猜中");
        emit dataChanged(index(i, 0), index(i, 0), {CrackedRole, PasswordRole, StatusRole});
    }
}

void OnlineWifiModel::setTargetStatus(const QString& identity, const QString& ssid,
                                      const QString& status, qint64 tried, qint64 total,
                                      const QString& note)
{
    const QString id = identity.isEmpty() ? ssid : identity;
    for (int i = 0; i < m_rows.size(); ++i) {
        if (identityOf(m_rows[i].bssid, m_rows[i].ssid) != id)
            continue;
        m_rows[i].status = status;
        m_rows[i].tried = tried;
        m_rows[i].total = total;
        Q_UNUSED(note);
        emit dataChanged(index(i, 0), index(i, 0), {StatusRole, TriedRole, TotalRole});
    }
}

void OnlineWifiModel::applyCrackedRecords(const QVariantList& records)
{
    for (const QVariant& v : records) {
        const QVariantMap m = v.toMap();
        const QString bssid = m.value(QStringLiteral("bssid")).toString();
        const QString ssid = m.value(QStringLiteral("ssid")).toString();
        const QString password = m.value(QStringLiteral("password")).toString();
        if (ssid.isEmpty())
            continue;
        // 有 BSSID 时只按 BSSID 命中（同名不同 AP 不互相污染）；旧记录无 BSSID 才退回 SSID。
        setCracked(bssid, ssid, password);
    }
}

bool OnlineWifiModel::cracked(const QString& ssid) const
{
    for (const OnlineWifiRow& r : m_rows) {
        if (r.ssid == ssid && r.cracked)
            return true;
    }
    return false;
}

void OnlineWifiModel::setFilterText(const QString& text)
{
    if (m_filterText == text)
        return;
    m_filterText = text;
    emit filterTextChanged();
}

QString OnlineWifiModel::formatFrequency(const QString& value)
{
    if (value.isEmpty())
        return QStringLiteral("-");
    bool ok = false;
    const qlonglong freq = value.toLongLong(&ok);
    if (!ok)
        return value;
    const qlonglong mhz = freq > 10000 ? freq / 1000 : freq;
    return QStringLiteral("%1 MHz").arg(mhz);
}

QString OnlineWifiModel::identityOf(const QString& bssid, const QString& ssid)
{
    return bssid.isEmpty() ? ssid : bssid;
}

OnlineWifiRow OnlineWifiModel::rowFromNet(const OnlineNetwork& n)
{
    OnlineWifiRow r;
    r.ssid = QString::fromStdString(n.ssid);
    r.signal = n.signal;
    r.authentication = QString::fromStdString(n.authentication);
    r.encryption = QString::fromStdString(n.encryption);
    if (!n.bssids.empty())
        r.bssid = QString::fromStdString(n.bssids.front().bssid);
    return r;
}

OnlineWifiRow OnlineWifiModel::rowFromMap(const QVariantMap& m)
{
    OnlineWifiRow r;
    r.ssid = m.value(QStringLiteral("ssid")).toString();
    r.signal = m.value(QStringLiteral("signal")).toInt();
    r.authentication = m.value(QStringLiteral("authentication")).toString();
    r.encryption = m.value(QStringLiteral("encryption")).toString();
    r.rssi = m.value(QStringLiteral("rssi")).toString();
    r.channel = m.value(QStringLiteral("channel")).toString();
    r.frequency = m.value(QStringLiteral("frequency")).toString();
    const QVariantList bssids = m.value(QStringLiteral("bssids")).toList();
    if (!bssids.isEmpty()) {
        int bestIdx = 0;
        long long bestRssi = LLONG_MIN;
        for (int i = 0; i < bssids.size(); ++i) {
            const QVariantMap b = bssids.at(i).toMap();
            bool ok = false;
            long long rssi = b.value(QStringLiteral("rssi")).toString().toLongLong(&ok);
            if (!ok)
                rssi = -1000;
            if (i == 0 || rssi > bestRssi) {
                bestRssi = rssi;
                bestIdx = i;
            }
        }
        const QVariantMap best = bssids.at(bestIdx).toMap();
        r.bssid = best.value(QStringLiteral("bssid")).toString();
        if (r.rssi.isEmpty())
            r.rssi = best.value(QStringLiteral("rssi")).toString();
        if (r.channel.isEmpty())
            r.channel = best.value(QStringLiteral("channel")).toString();
        if (r.frequency.isEmpty())
            r.frequency = best.value(QStringLiteral("frequency")).toString();
    }
    if (r.bssid.isEmpty())
        r.bssid = m.value(QStringLiteral("bssid")).toString();
    return r;
}

void OnlineWifiModel::applyNetworks(std::vector<OnlineWifiRow> rows)
{
    QSet<QString> keepChecked;
    QHash<QString, QString> keepCracked; // identity -> password
    QHash<QString, QString> keepStatus;
    QHash<QString, QPair<qint64, qint64>> keepCounts;
    for (const OnlineWifiRow& r : m_rows) {
        const QString id = identityOf(r.bssid, r.ssid);
        if (r.checked)
            keepChecked.insert(id);
        if (r.cracked && !keepCracked.contains(id))
            keepCracked.insert(id, r.password);
        if (!r.status.isEmpty()) {
            keepStatus.insert(id, r.status);
            keepCounts.insert(id, {r.tried, r.total});
        }
    }
    std::stable_sort(rows.begin(), rows.end(), [](const OnlineWifiRow& a, const OnlineWifiRow& b) {
        return a.signal > b.signal;
    });
    beginResetModel();
    m_rows.clear();
    m_rows.reserve(static_cast<int>(rows.size()));
    for (auto& r : rows) {
        const QString id = identityOf(r.bssid, r.ssid);
        r.checked = keepChecked.contains(id);
        if (keepCracked.contains(id)) {
            r.cracked = true;
            r.password = keepCracked.value(id);
        }
        if (keepStatus.contains(id)) {
            r.status = keepStatus.value(id);
            const auto counts = keepCounts.value(id);
            r.tried = counts.first;
            r.total = counts.second;
        }
        m_rows.push_back(std::move(r));
    }
    endResetModel();
    emit checkedChanged();
}

} // namespace wifitools
