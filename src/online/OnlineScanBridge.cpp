#include "OnlineScanBridge.h"

#include "OnlineAttemptedStore.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace wifitools {

OnlineScanBridge::OnlineScanBridge(QObject* parent)
    : QObject(parent)
{
}

OnlineScanBridge::~OnlineScanBridge()
{
    if (m_worker.joinable()) {
        if (std::this_thread::get_id() != m_worker.get_id())
            m_worker.join();
        else
            m_worker.detach();
    }
}

void OnlineScanBridge::setRunFn(OnlineScanner::RunFn run)
{
    std::scoped_lock lk(m_mutex);
    m_run = std::move(run);
}

bool OnlineScanBridge::isElevated() const
{
#ifdef Q_OS_WIN
    BOOL elevated = FALSE;
    SID_IDENTIFIER_AUTHORITY auth = SECURITY_NT_AUTHORITY;
    PSID group = nullptr;
    if (AllocateAndInitializeSid(&auth, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS,
                                 0, 0, 0, 0, 0, 0, &group)) {
        CheckTokenMembership(nullptr, group, &elevated);
        FreeSid(group);
    }
    return elevated == TRUE;
#else
    return true;
#endif
}

void OnlineScanBridge::refreshInterfaces()
{
    std::scoped_lock lk(m_lifeMutex);
    if (m_scanning.load())
        return;
    if (m_worker.joinable())
        m_worker.join();
    OnlineScanner::RunFn run;
    {
        std::scoped_lock mk(m_mutex);
        run = m_run;
    }
    setScanning(true);
    m_worker = std::thread([this, run]() { runInterfaces(run); });
}

void OnlineScanBridge::scanNetworks(const QStringList& ifaces)
{
    std::scoped_lock lk(m_lifeMutex);
    if (m_scanning.load())
        return;
    if (m_worker.joinable())
        m_worker.join();
    OnlineScanner::RunFn run;
    {
        std::scoped_lock mk(m_mutex);
        run = m_run;
    }
    setScanning(true);
    m_worker = std::thread([this, run, ifaces]() { runScan(run, ifaces); });
}

void OnlineScanBridge::clearAttempted(const QString& filePath)
{
    if (filePath.isEmpty())
        return;
    OnlineAttemptedStore store(std::filesystem::path(filePath.toStdWString()));
    store.clearAll();
}

qlonglong OnlineScanBridge::attemptedEntryCount(const QString& filePath)
{
    if (filePath.isEmpty())
        return 0;
    QFile f(filePath);
    if (!f.exists())
        return 0;
    if (!f.open(QIODevice::ReadOnly))
        return 0;
    const QByteArray data = f.readAll();
    f.close();
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(data, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        return 0;
    qlonglong total = 0;
    const QJsonObject obj = doc.object();
    for (auto it = obj.begin(); it != obj.end(); ++it) {
        if (it.value().isArray())
            total += it.value().toArray().size();
    }
    return total;
}

QVariantMap OnlineScanBridge::interfaceToMap(const OnlineInterface& fi)
{
    QVariantMap m;
    m.insert(QStringLiteral("name"), QString::fromStdString(fi.name));
    m.insert(QStringLiteral("description"), QString::fromStdString(fi.description));
    m.insert(QStringLiteral("state"), QString::fromStdString(fi.state));
    return m;
}

QVariantMap OnlineScanBridge::networkToMap(const OnlineNetwork& net)
{
    QVariantMap m;
    m.insert(QStringLiteral("ssid"), QString::fromStdString(net.ssid));
    m.insert(QStringLiteral("signal"), net.signal);
    m.insert(QStringLiteral("authentication"), QString::fromStdString(net.authentication));
    m.insert(QStringLiteral("encryption"), QString::fromStdString(net.encryption));
    QVariantList bssids;
    bssids.reserve(static_cast<int>(net.bssids.size()));
    for (const auto& b : net.bssids) {
        QVariantMap bm;
        bm.insert(QStringLiteral("bssid"), QString::fromStdString(b.bssid));
        bm.insert(QStringLiteral("signal"), b.signal);
        // rowFromMap 的 best_bssid 按 rssi 取最大：netsh 文本路径无 rssi，
        // 此处把 signal 同值透传为 rssi，保证跨网卡最强选择与首个打平口径一致。
        bm.insert(QStringLiteral("rssi"), b.signal);
        bssids << bm;
    }
    m.insert(QStringLiteral("bssids"), bssids);
    return m;
}

void OnlineScanBridge::setScanning(bool v)
{
    m_scanning.store(v);
    emit scanningChanged();
}

void OnlineScanBridge::runInterfaces(OnlineScanner::RunFn run)
{
    OnlineScanner scanner(std::move(run));
    const OnlineInterfacesResult res = scanner.interfaces();
    QVariantList maps;
    if (res.ok) {
        maps.reserve(static_cast<int>(res.interfaces.size()));
        for (const auto& fi : res.interfaces)
            maps << interfaceToMap(fi);
    }
    emit interfacesReady(maps, res.ok ? QString() : res.errorText, res.locationPermission);
    setScanning(false);
}

void OnlineScanBridge::runScan(OnlineScanner::RunFn run, QStringList ifaces)
{
    OnlineScanner scanner(std::move(run));
    const OnlineScanResult res = scanner.scanForInterfaces(ifaces);
    QVariantList maps;
    if (res.ok) {
        maps.reserve(static_cast<int>(res.networks.size()));
        for (const auto& net : res.networks)
            maps << networkToMap(net);
    }
    emit networksReady(maps, res.ok ? QString() : res.errorText, res.locationPermission);
    setScanning(false);
}

} // namespace wifitools
