#include "OnlineScanner.h"

#include <algorithm>

namespace wifitools {

OnlineScanner::OnlineScanner(RunFn run)
    : m_run(std::move(run))
{
    if (!m_run) {
        m_run = [this](const QStringList& args, int timeoutMs) {
            NetshClient client;
            return client.run(args, timeoutMs, m_cancel);
        };
    }
}

QString OnlineScanner::locationHint()
{
    // 照抄 NeTools 的 LOCATION_PERMISSION_HINT
    return QStringLiteral("Windows 位置服务未开启，netsh 无法访问 WLAN 信息。"
                          "请按 Win+R，粘贴 ms-settings:privacy-location 回车，"
                          "打开「定位服务」和「允许应用访问位置」后重试。");
}

OnlineInterfacesResult OnlineScanner::interfaces()
{
    OnlineInterfacesResult res;
    const NetshResult r = m_run(NetshClient::showInterfacesArgs({}), 25000);
    if (!r.ok) {
        const QString detail = !r.stderrText.isEmpty() ? r.stderrText
                             : !r.stdoutText.isEmpty() ? r.stdoutText
                                                       : QStringLiteral("获取无线网卡失败");
        const std::string detailUtf8 = detail.toStdString();
        if (NetshOutput::isLocationPermissionError(detailUtf8)) {
            res.locationPermission = true;
            res.errorText = QStringLiteral("获取无线网卡信息失败：") + locationHint()
                + QStringLiteral("\n原始错误：") + detail;
        } else {
            res.errorText = detail;
        }
        return res;
    }
    res.ok = true;
    res.interfaces = NetshOutput::parseInterfaces(r.stdoutText.toStdString());
    return res;
}

OnlineScanResult OnlineScanner::scan(const QString& iface)
{
    OnlineScanResult res;
    const NetshResult r = m_run(NetshClient::showNetworksArgs(iface), 25000);
    if (!r.ok) {
        const QString detail = !r.stderrText.isEmpty() ? r.stderrText
                             : !r.stdoutText.isEmpty() ? r.stdoutText
                                                       : QStringLiteral("扫描 WiFi 失败");
        const std::string detailUtf8 = detail.toStdString();
        if (NetshOutput::isLocationPermissionError(detailUtf8)) {
            res.locationPermission = true;
            res.errorText = locationHint() + QStringLiteral("\n原始错误：") + detail;
        } else {
            res.errorText = detail;
        }
        return res;
    }
    res.ok = true;
    res.networks = NetshOutput::parseNetworks(r.stdoutText.toStdString());
    const std::string ifaceStd = iface.toStdString();
    for (auto& net : res.networks) {
        if (net.nicSignals.empty()) {
            net.nicSignals.push_back({ifaceStd, net.signal});
        }
    }
    return res;
}

OnlineScanResult OnlineScanner::scanForInterfaces(const QStringList& ifaces)
{
    // Best-effort：逐网卡扫描，单张网卡失败不掀翻整桌——成功网卡的结果照单全收；
    // 全部失败才返回失败（位置权限失败优先，便于 QML 弹指引；否则返回首个失败）。
    OnlineScanResult res;
    res.ok = true;
    std::vector<OnlineNetwork> all;
    OnlineScanResult firstFailure;
    OnlineScanResult locationFailure;
    bool hasFailure = false;
    bool hasLocationFailure = false;
    for (const QString& iface : ifaces) {
        OnlineScanResult one = scan(iface);
        if (!one.ok) {
            if (!hasFailure) {
                firstFailure = one;
                hasFailure = true;
            }
            if (one.locationPermission && !hasLocationFailure) {
                locationFailure = one;
                hasLocationFailure = true;
            }
            continue;
        }
        all.insert(all.end(), one.networks.begin(), one.networks.end());
    }
    if (!all.empty() || !hasFailure) {
        res.networks = mergeNetworks(std::move(all));
        return res;
    }
    return hasLocationFailure ? locationFailure : firstFailure;
}

std::vector<OnlineNetwork> OnlineScanner::mergeNetworks(std::vector<OnlineNetwork> segments)
{
    // 口径与 NetshOutput::parseNetworks 合并层一致（跨网卡二次合并复用）：
    // 空 SSID 丢弃；同 SSID 取信号最强；降序。
    std::vector<OnlineNetwork> merged;
    for (auto& net : segments) {
        if (net.ssid.empty())
            continue;
        auto it = std::find_if(merged.begin(), merged.end(), [&](const OnlineNetwork& e) {
            return e.ssid == net.ssid;
        });
        if (it == merged.end()) {
            merged.push_back(net);
            continue;
        }
        it->signal = std::max(it->signal, net.signal);
        it->bssids.insert(it->bssids.end(), net.bssids.begin(), net.bssids.end());
        if (it->authentication.empty())
            it->authentication = net.authentication;
        if (it->encryption.empty())
            it->encryption = net.encryption;
        for (const auto& sig : net.nicSignals) {
            auto sIt = std::find_if(it->nicSignals.begin(), it->nicSignals.end(),
                                    [&](const OnlineNicSignal& s) { return s.nicName == sig.nicName; });
            if (sIt != it->nicSignals.end()) {
                sIt->signal = std::max(sIt->signal, sig.signal);
            } else {
                it->nicSignals.push_back(sig);
            }
        }
        std::sort(it->nicSignals.begin(), it->nicSignals.end(),
                  [](const OnlineNicSignal& a, const OnlineNicSignal& b) { return a.signal > b.signal; });
    }
    std::sort(merged.begin(), merged.end(),
              [](const OnlineNetwork& a, const OnlineNetwork& b) { return a.signal > b.signal; });
    return merged;
}

} // namespace wifitools
