#pragma once

// 在线扫描器（对标 NeTools WifiScanner.interfaces/scan，Phase B 只做 netsh 版）。
//
// - interfaces() = `netsh wlan show interfaces` 解析；失败且命中位置权限时
//   locationPermission=true + ms-settings 指引文案（照抄 NeTools 指引，不做
//   interfaces_from_wlan_api 的 getmac/GUID fallback 链——带坑，不移植）。
// - scan(iface) = 单网卡 show networks mode=bssid 解析；
//   scanForInterfaces(names) = best-effort：逐网卡调用，单网卡失败只跳过该网卡，
//   成功网卡按 SSID 取信号最强合并降序（对齐 scan_for_interfaces 的 by_ssid + 倒序；
//   空 SSID 隐藏网络合并层丢弃）；全部失败才返回失败（位置权限优先）。
// - ipconfig 补 IPv4 在 Phase B 直接跳过（NeTools 表格从不显示 IP，省一次子进程）。
// - netsh 调用经可注入的 RunFn（默认 NetshClient），测试喂录制文本即可。

#include "NetshClient.h"
#include "NetshOutput.h"

#include <QStringList>
#include <atomic>
#include <functional>
#include <vector>

namespace wifitools {

struct OnlineInterfacesResult {
    bool ok = false;
    bool locationPermission = false;
    QString errorText;
    std::vector<OnlineInterface> interfaces;
};

struct OnlineScanResult {
    bool ok = false;
    bool locationPermission = false;
    QString errorText;
    std::vector<OnlineNetwork> networks;
};

class OnlineScanner {
public:
    using RunFn = std::function<NetshResult(const QStringList& args, int timeoutMs)>;

    explicit OnlineScanner(RunFn run = {});
    OnlineScanner(const OnlineScanner&) = delete;
    OnlineScanner& operator=(const OnlineScanner&) = delete;
    OnlineScanner(OnlineScanner&&) = delete;
    OnlineScanner& operator=(OnlineScanner&&) = delete;

    /// 取消位（可选）：默认走真实 NetshClient 时，置位会在 200ms 切片内杀掉 in-flight
    /// netsh 子进程，关闭窗口不再干等 25s 超时（P2-21）。注入 RunFn 的测试不受影响。
    void setCancel(std::atomic<bool>* cancel) { m_cancel = cancel; }
    bool cancelled() const { return m_cancel && m_cancel->load(); }

    OnlineInterfacesResult interfaces();
    OnlineScanResult scan(const QString& iface);
    OnlineScanResult scanForInterfaces(const QStringList& ifaces);

    /// 合并层：空 SSID 丢弃；同 SSID 取信号最强 + bssids 拼接；按信号降序。
    /// （parseNetworks 内部已有同口径合并；此函数供跨网卡二次合并与单测。）
    static std::vector<OnlineNetwork> mergeNetworks(std::vector<OnlineNetwork> segments);

    static QString locationHint();

private:
    RunFn m_run;
    std::atomic<bool>* m_cancel = nullptr;
};

} // namespace wifitools
