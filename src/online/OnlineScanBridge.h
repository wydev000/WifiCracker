#pragma once

// 在线扫描桥：QML 可调的扫描外观 + 进度/结果只读门面。
//
// - 后台 std::thread 跑 OnlineScanner（RunFn 可注入，测试喂录制文本）；
// - scanning 忙时拒收第二次调用；
// - refreshInterfaces() → interfacesReady([{name,description,state}], errorText, locationPermission)
// - scanNetworks(ifaces) → networksReady([{ssid,signal,authentication,encryption,
//   bssids:[{bssid,signal,rssi}]}], errorText, locationPermission)
// - progressSummary(file) / clearProgress(file)：进度文件（v2，每 BSSID 游标）
// - resultRecords(file) / resultCount(file)：已猜中.txt（启动回灌绿标）
// - openFolder(path)：资源管理器打开结果目录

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
    Q_INVOKABLE bool isElevated() const;

    Q_INVOKABLE void refreshInterfaces();
    Q_INVOKABLE void scanNetworks(const QStringList& ifaces);

    /// 进度摘要：{traversed, total, pending, targets, savedAt, resumable}
    Q_INVOKABLE QVariantMap progressSummary(const QString& filePath);
    Q_INVOKABLE void clearProgress(const QString& filePath);

    /// 已猜中记录：[{ssid,bssid,encryption,password,crackedAt}]
    Q_INVOKABLE QVariantList resultRecords(const QString& filePath);
    Q_INVOKABLE int resultCount(const QString& filePath);

    /// 用资源管理器打开目录（不存在则创建）。
    Q_INVOKABLE void openFolder(const QString& path);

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
    std::atomic<bool> m_cancelScan{false};
};

} // namespace wifitools
