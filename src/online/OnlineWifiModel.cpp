#include "OnlineWifiModel.h"

#include <algorithm>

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
        emit dataChanged(index(i, 0), index(i, 0), {CrackedRole, PasswordRole});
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

OnlineWifiRow OnlineWifiModel::rowFromNet(const OnlineNetwork& n)
{
    OnlineWifiRow r;
    r.ssid = QString::fromStdString(n.ssid);
    r.signal = n.signal;
    r.authentication = QString::fromStdString(n.authentication);
    r.encryption = QString::fromStdString(n.encryption);
    // netsh 文本路径无 rssi/channel/frequency；bssid 取首个（max 打平取首个口径）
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
        // best_bssid 口径：按 rssi 最大，缺失按 -1000（与 NeTools max 一致，打平取首个）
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
    QHash<QString, QString> keepCracked; // ssid -> password
    for (const OnlineWifiRow& r : m_rows) {
        if (r.checked)
            keepChecked.insert(r.ssid);
        if (r.cracked && !keepCracked.contains(r.ssid))
            keepCracked.insert(r.ssid, r.password);
    }
    std::stable_sort(rows.begin(), rows.end(), [](const OnlineWifiRow& a, const OnlineWifiRow& b) {
        return a.signal > b.signal;
    });
    beginResetModel();
    m_rows.clear();
    m_rows.reserve(static_cast<int>(rows.size()));
    for (auto& r : rows) {
        r.checked = keepChecked.contains(r.ssid);
        if (keepCracked.contains(r.ssid)) {
            r.cracked = true;
            r.password = keepCracked.value(r.ssid);
        }
        m_rows.push_back(std::move(r));
    }
    endResetModel();
    emit checkedChanged();
}

} // namespace wifitools
