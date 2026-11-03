#include "OnlineScanBridge.h"

#include "OnlineProgressStore.h"
#include "OnlineResultStore.h"

#include <QDesktopServices>
#include <QDir>
#include <QUrl>

#include <algorithm>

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
    // 关闭窗口时先置取消位：in-flight 的 netsh 子进程会在 200ms 切片内被杀掉，
    // 不会让「退出程序」卡满 25s（P2-21）。
    m_cancelScan.store(true);
    if (m_worker.joinable()) {
        m_worker.join();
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
    m_cancelScan.store(false);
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
    m_cancelScan.store(false);
    setScanning(true);
    m_worker = std::thread([this, run, ifaces]() { runScan(run, ifaces); });
}

QVariantMap OnlineScanBridge::progressSummary(const QString& filePath)
{
    QVariantMap out;
    out.insert(QStringLiteral("traversed"), 0);
    out.insert(QStringLiteral("total"), 0);
    out.insert(QStringLiteral("pending"), 0);
    out.insert(QStringLiteral("targets"), 0);
    out.insert(QStringLiteral("savedAt"), QString());
    out.insert(QStringLiteral("resumable"), false);
    if (filePath.isEmpty())
        return out;
    OnlineProgressStore store(std::filesystem::path(filePath.toStdWString()));
    qint64 pending = 0;
    qint64 total = 0;
    for (const auto& [id, t] : store.targets()) {
        Q_UNUSED(id);
        for (const auto& r : t.pending)
            pending += std::max<qint64>(0, r.end - r.start);
        total += std::max<qint64>(t.total, 0);
    }
    out.insert(QStringLiteral("traversed"), store.totalTraversed());
    out.insert(QStringLiteral("total"), total);
    out.insert(QStringLiteral("pending"), pending);
    out.insert(QStringLiteral("targets"), static_cast<int>(store.targets().size()));
    out.insert(QStringLiteral("savedAt"), store.savedAt());
    out.insert(QStringLiteral("resumable"), store.hasResumable());
    return out;
}

void OnlineScanBridge::clearProgress(const QString& filePath)
{
    if (filePath.isEmpty())
        return;
    OnlineProgressStore store(std::filesystem::path(filePath.toStdWString()));
    store.clear();
}

QVariantList OnlineScanBridge::resultRecords(const QString& filePath)
{
    QVariantList out;
    if (filePath.isEmpty())
        return out;
    OnlineResultStore store(std::filesystem::path(filePath.toStdWString()));
    for (const auto& rec : store.records()) {
        QVariantMap m;
        m.insert(QStringLiteral("ssid"), QString::fromStdString(rec.ssid));
        m.insert(QStringLiteral("bssid"), QString::fromStdString(rec.bssid));
        m.insert(QStringLiteral("encryption"), QString::fromStdString(rec.encryption));
        m.insert(QStringLiteral("password"), QString::fromStdString(rec.password));
        m.insert(QStringLiteral("crackedAt"), rec.crackedAt);
        out << m;
    }
    return out;
}

int OnlineScanBridge::resultCount(const QString& filePath)
{
    if (filePath.isEmpty())
        return 0;
    OnlineResultStore store(std::filesystem::path(filePath.toStdWString()));
    return store.count();
}

void OnlineScanBridge::openFolder(const QString& path)
{
    if (path.isEmpty())
        return;
    QDir().mkpath(path);
    QDesktopServices::openUrl(QUrl::fromLocalFile(path));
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
        // netsh 文本路径无 rssi：把 signal 同值透传为 rssi，best_bssid 选择才有一致口径。
        bm.insert(QStringLiteral("rssi"), b.signal);
        bssids << bm;
    }
    m.insert(QStringLiteral("bssids"), bssids);
    QVariantList nicSignals;
    nicSignals.reserve(static_cast<int>(net.nicSignals.size()));
    for (const auto& s : net.nicSignals) {
        QVariantMap sm;
        sm.insert(QStringLiteral("nic"), QString::fromStdString(s.nicName));
        sm.insert(QStringLiteral("signal"), s.signal);
        nicSignals << sm;
    }
    m.insert(QStringLiteral("nicSignals"), nicSignals);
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
    scanner.setCancel(&m_cancelScan);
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
    scanner.setCancel(&m_cancelScan);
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
