#include "OnlineWifiModel.h"

#include <QClipboard>
#include <QGuiApplication>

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
    return m_filterText.isEmpty() ? m_rows.size() : m_filteredIndices.size();
}

int OnlineWifiModel::count() const
{
    return rowCount();
}

int OnlineWifiModel::actualIndex(int viewRow) const
{
    if (m_filterText.isEmpty())
        return viewRow;
    if (viewRow < 0 || viewRow >= m_filteredIndices.size())
        return -1;
    return m_filteredIndices[viewRow];
}

int OnlineWifiModel::viewIndex(int actualRow) const
{
    if (m_filterText.isEmpty())
        return actualRow;
    for (int i = 0; i < m_filteredIndices.size(); ++i) {
        if (m_filteredIndices[i] == actualRow)
            return i;
    }
    return -1;
}

void OnlineWifiModel::updateFiltered()
{
    m_filteredIndices.clear();
    if (m_filterText.isEmpty())
        return;
    const QString pattern = m_filterText.toLower();
    for (int i = 0; i < m_rows.size(); ++i) {
        if (m_rows[i].ssid.toLower().contains(pattern)) {
            m_filteredIndices.push_back(i);
        }
    }
}

QVariant OnlineWifiModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid())
        return {};
    const int actual = actualIndex(index.row());
    if (actual < 0 || actual >= m_rows.size())
        return {};
    const OnlineWifiRow& r = m_rows[actual];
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
    case NoteRole:           return r.note;
    case VisibleNicsRole:    return formatVisibleNics(r);
    case NicSignalsRole: {
        QVariantList list;
        for (const auto& s : r.nicSignals) {
            QVariantMap m;
            m.insert(QStringLiteral("nic"), QString::fromStdString(s.nicName));
            m.insert(QStringLiteral("signal"), s.signal);
            list << m;
        }
        return list;
    }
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
        {NoteRole,           "note"},
        {VisibleNicsRole,    "visibleNics"},
        {NicSignalsRole,     "nicSignals"},
    };
}

bool OnlineWifiModel::setData(const QModelIndex& index, const QVariant& value, int role)
{
    if (role != CheckedRole || !index.isValid())
        return false;
    const int actual = actualIndex(index.row());
    if (actual < 0 || actual >= m_rows.size())
        return false;
    const bool checked = value.toBool();
    if (m_rows[actual].checked == checked)
        return true;
    m_rows[actual].checked = checked;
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
        QVariantList sigs;
        for (const auto& s : r.nicSignals) {
            QVariantMap sm;
            sm.insert(QStringLiteral("nic"), QString::fromStdString(s.nicName));
            sm.insert(QStringLiteral("signal"), s.signal);
            sigs << sm;
        }
        t.insert(QStringLiteral("nicSignals"), sigs);
        out << t;
    }
    return out;
}

void OnlineWifiModel::setChecked(int row, bool checked)
{
    if (row < 0 || row >= rowCount())
        return;
    setData(index(row, 0), checked, CheckedRole);
}

void OnlineWifiModel::selectAll(bool checked)
{
    if (m_rows.empty())
        return;
    bool anyChanged = false;
    for (auto& r : m_rows) {
        if (r.checked != checked) {
            r.checked = checked;
            anyChanged = true;
        }
    }
    if (anyChanged) {
        const int total = rowCount();
        if (total > 0)
            emit dataChanged(index(0, 0), index(total - 1, 0), {CheckedRole});
        emit checkedChanged();
    }
}

bool OnlineWifiModel::allChecked() const
{
    if (m_rows.empty())
        return false;
    for (const auto& r : m_rows) {
        if (!r.checked)
            return false;
    }
    return true;
}

void OnlineWifiModel::setCracked(const QString& ssid, const QString& password)
{
    for (int i = 0; i < m_rows.size(); ++i) {
        if (m_rows[i].ssid != ssid)
            continue;
        m_rows[i].cracked = true;
        m_rows[i].password = password;
        m_rows[i].status = QStringLiteral("已猜中");
        const int vRow = viewIndex(i);
        if (vRow >= 0)
            emit dataChanged(index(vRow, 0), index(vRow, 0), {CrackedRole, PasswordRole, StatusRole});
    }
}

void OnlineWifiModel::setCracked(const QString& bssid, const QString& ssid, const QString& password)
{
    const QString id = identityOf(bssid, ssid);
    bool matched = false;
    for (int i = 0; i < m_rows.size(); ++i) {
        if (!bssid.isEmpty()) {
            if (identityOf(m_rows[i].bssid, m_rows[i].ssid).compare(id, Qt::CaseInsensitive) != 0)
                continue;
        } else {
            // P1-1: 旧记录无 BSSID 时回退为按 SSID 匹配
            if (m_rows[i].ssid != ssid)
                continue;
        }
        m_rows[i].cracked = true;
        m_rows[i].password = password;
        m_rows[i].status = QStringLiteral("已猜中");
        matched = true;
        const int vRow = viewIndex(i);
        if (vRow >= 0)
            emit dataChanged(index(vRow, 0), index(vRow, 0), {CrackedRole, PasswordRole, StatusRole});
    }
    // 容错：如果按 BSSID 严格匹配未命中任何行，但当前列表中存在同名 SSID 的网络（多频合一 2.4G/5G 或 Mesh），
    // 允许按 SSID 回退命中，避免因频段切换导致绿标丢失。
    if (!matched && !ssid.isEmpty()) {
        for (int i = 0; i < m_rows.size(); ++i) {
            if (m_rows[i].ssid == ssid) {
                m_rows[i].cracked = true;
                m_rows[i].password = password;
                m_rows[i].status = QStringLiteral("已猜中");
                const int vRow = viewIndex(i);
                if (vRow >= 0)
                    emit dataChanged(index(vRow, 0), index(vRow, 0), {CrackedRole, PasswordRole, StatusRole});
            }
        }
    }
}

void OnlineWifiModel::setTargetStatus(const QString& identity, const QString& ssid,
                                      const QString& status, qint64 tried, qint64 total,
                                      const QString& note)
{
    const QString id = identity.isEmpty() ? ssid : identity;
    for (int i = 0; i < m_rows.size(); ++i) {
        const QString rowId = identityOf(m_rows[i].bssid, m_rows[i].ssid);
        if (rowId.compare(id, Qt::CaseInsensitive) != 0 && (identity.isEmpty() || m_rows[i].ssid != ssid))
            continue;
        if (!status.isEmpty())
            m_rows[i].status = status;
        m_rows[i].tried = tried;
        m_rows[i].total = total;
        if (!note.isEmpty())
            m_rows[i].note = note;
        const int vRow = viewIndex(i);
        if (vRow >= 0)
            emit dataChanged(index(vRow, 0), index(vRow, 0), {StatusRole, TriedRole, TotalRole, NoteRole});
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
    beginResetModel();
    m_filterText = text;
    updateFiltered();
    endResetModel();
    emit filterTextChanged();
    emit countChanged();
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
    r.nicSignals = n.nicSignals;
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
    if (m.contains(QStringLiteral("nicSignals"))) {
        for (const auto& v : m.value(QStringLiteral("nicSignals")).toList()) {
            const auto sm = v.toMap();
            r.nicSignals.push_back({
                sm.value(QStringLiteral("nic")).toString().toStdString(),
                sm.value(QStringLiteral("signal")).toInt()
            });
        }
    }
    return r;
}

void OnlineWifiModel::applyNetworks(std::vector<OnlineWifiRow> rows)
{
    QSet<QString> keepChecked;
    QHash<QString, QString> keepCracked; // identity (lower) -> password
    QHash<QString, QString> keepCrackedBySsid; // ssid -> password
    QHash<QString, QString> keepStatus;
    QHash<QString, QPair<qint64, qint64>> keepCounts;
    for (const OnlineWifiRow& r : m_rows) {
        const QString id = identityOf(r.bssid, r.ssid).toLower();
        if (r.checked)
            keepChecked.insert(id);
        if (r.cracked) {
            if (!keepCracked.contains(id))
                keepCracked.insert(id, r.password);
            if (!r.ssid.isEmpty() && !keepCrackedBySsid.contains(r.ssid))
                keepCrackedBySsid.insert(r.ssid, r.password);
        }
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
        const QString id = identityOf(r.bssid, r.ssid).toLower();
        r.checked = keepChecked.contains(id);
        if (keepCracked.contains(id)) {
            r.cracked = true;
            r.password = keepCracked.value(id);
        } else if (keepCrackedBySsid.contains(r.ssid)) {
            r.cracked = true;
            r.password = keepCrackedBySsid.value(r.ssid);
        }
        if (keepStatus.contains(id)) {
            r.status = keepStatus.value(id);
            const auto counts = keepCounts.value(id);
            r.tried = counts.first;
            r.total = counts.second;
        }
        m_rows.push_back(std::move(r));
    }
    updateFiltered();
    endResetModel();
    emit countChanged();
    emit checkedChanged();
}

void OnlineWifiModel::setInterfaceOrder(const QStringList& ifaceNames)
{
    if (m_ifaceOrder == ifaceNames)
        return;
    m_ifaceOrder = ifaceNames;
    if (!m_rows.empty())
        emit dataChanged(index(0, 0), index(m_rows.size() - 1, 0), {VisibleNicsRole});
}

QString OnlineWifiModel::formatVisibleNics(const OnlineWifiRow& r) const
{
    if (r.nicSignals.empty()) {
        if (r.signal > 0)
            return QStringLiteral("%1%").arg(r.signal);
        return QStringLiteral("-");
    }
    QStringList parts;
    for (const auto& sig : r.nicSignals) {
        QString prefix;
        const QString nameQ = QString::fromStdString(sig.nicName);
        const int idx = m_ifaceOrder.indexOf(nameQ);
        if (idx >= 0 && idx < 26) {
            prefix = QStringLiteral("[%1] ").arg(QChar(static_cast<ushort>('A' + idx)));
        } else if (idx >= 26) {
            prefix = QStringLiteral("[%1] ").arg(idx + 1);
        } else if (!nameQ.isEmpty() && m_ifaceOrder.size() > 1) {
            prefix = QStringLiteral("[%1] ").arg(nameQ);
        }
        parts << QStringLiteral("%1%2%").arg(prefix).arg(sig.signal);
    }
    return parts.join(QStringLiteral(", "));
}

void OnlineWifiModel::copyToClipboard(const QString& text) const
{
    if (auto* cb = QGuiApplication::clipboard())
        cb->setText(text);
}

} // namespace wifitools
