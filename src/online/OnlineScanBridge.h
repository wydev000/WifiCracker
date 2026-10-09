#pragma once

// 在线扫描桥：QML 可调的扫描外观（Task 8 最小形态）。
//
// 现状缺口：OnlineScanner 是纯 C++（无 QObject/QML_ELEMENT），QML 调不到；
// OnlineInterfaceModel 只有 setInterfaces(std::vector)，QML 喂不进结果。
// 本桥是薄外观，不碰 Scanner/Runner 现有语义：
// - 后台 std::thread 跑 OnlineScanner（RunFn 可注入，测试喂录制文本）；
// - scanning 属性忙时拒收第二次调用（QML 据此禁用扫描按钮）；
// - refreshInterfaces() → interfacesReady([{name,description,state}], errorText,
//   locationPermission)；
// - scanNetworks(ifaces) → networksReady([{ssid,signal,authentication,encryption,
//   bssids:[{bssid,signal}]}], errorText, locationPermission)
//   （口径与 OnlineWifiModel::setNetworkMaps 输入一致，QML 直接喂模型）；
// - clearAttempted(filePath) + attemptedEntryCount(filePath)（已试记录管理门面）。

#include "NetshOutput.h"
#include "OnlineScanner.h"

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <atomic>
#include <mutex>
#include <thread>

namespace wifitools {

class OnlineScanBridge : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool scanning READ scanning NOTIFY scanningChanged)
public:
    explicit OnlineScanBridge(QObject* parent = nullptr);
    ~OnlineScanBridge() override;

    bool scanning() const { return m_scanning.load(); }

    /// 测试注入录制 netsh 文本；空 = 真实 NetshClient。
    void setRunFn(OnlineScanner::RunFn run);

    /// 是否管理员提权运行：仅行内警告条用（非管理员只警告不拦截）。
    /// Windows 下用 CheckTokenMembership 查 Administrators SID；非 Windows 恒 true。
    Q_INVOKABLE bool isElevated() const;

    Q_INVOKABLE void refreshInterfaces();
    Q_INVOKABLE void scanNetworks(const QStringList& ifaces);
    Q_INVOKABLE void clearAttempted(const QString& filePath);
    Q_INVOKABLE qlonglong attemptedEntryCount(const QString& filePath);

signals:
    void scanningChanged();
    void interfacesReady(const QVariantList& interfaces, const QString& errorText,
                         bool locationPermission);
    void networksReady(const QVariantList& networks, const QString& errorText,
                       bool locationPermission);

private:
    static QVariantMap interfaceToMap(const OnlineInterface& fi);
    static QVariantMap networkToMap(const OnlineNetwork& net);

    void setScanning(bool v);
    void runInterfaces(OnlineScanner::RunFn run);
    void runScan(OnlineScanner::RunFn run, QStringList ifaces);

    mutable std::mutex m_mutex;
    OnlineScanner::RunFn m_run;
    std::mutex m_lifeMutex;
    std::thread m_worker;
    std::atomic<bool> m_scanning{false};
};

} // namespace wifitools
