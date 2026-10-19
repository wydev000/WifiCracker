#pragma once

// netsh QProcess 封装（对标 NeTools NetshManager）。
//
// 返回码口径对齐 NeTools：程序缺失→127、超时→124、取消→130、未知异常→1。
// 切片等待：每 200ms 查 cancel，置位则 kill in-flight（NeTools 只置 flag，
// 最坏卡满 25s 超时，这个毛病不跟）。
// 输出按 OEM→ANSI→utf-8-sig→UTF-8 试解码（对齐 _decode 四段顺序）。
// Runner 工作线程内同步调用，无 QObject（QProcess 局部创建，线程内可用）。
//
// ⚠️ 形参一律叫 iface 不叫 interface：Windows SDK 的 rpc.h 把 interface
// 定义成宏（#define interface struct），叫 interface 编译期直接炸。

#include <QString>
#include <QStringList>
#include <atomic>

namespace wifitools {

struct NetshResult {
    bool ok = false;
    QString stdoutText;
    QString stderrText;
    int exitCode = 1;
    QStringList command;
};

class NetshClient {
public:
    explicit NetshClient(QString program = QStringLiteral("netsh"), int timeoutMs = 25000);

    NetshResult run(const QStringList& args, int timeoutMs = -1,
                    std::atomic<bool>* cancel = nullptr);

    NetshResult showInterfaces(const QString& iface = {});
    NetshResult showNetworks(const QString& iface = {});
    NetshResult addProfile(const QString& filePath, const QString& iface = {});
    /// profileName 是 profile 名（**不是 SSID**）：临时 profile 用 WiFiTools-<20hex> 唯一名，
    /// 这样删掉的永远是我们自己创建的配置，不会误删用户机器上该 WiFi 的既有配置（P0-4）。
    NetshResult deleteProfile(const QString& profileName, const QString& iface = {});
    /// 生产路径：name= 用 profile 名、ssid= 用真实 SSID，两者**必须分开**。
    /// ⚠️ 三参版**不能**给 iface 默认值——与下面两参兼容重载同时存在时，
    /// `connect("a","b")` 会二义（编译期 ambiguous），所以 iface 必须显式传。
    NetshResult connect(const QString& profileName, const QString& ssid, const QString& iface);
    /// 兼容重载（等价 profileName = ssid；只给旧测试/旧调用用，生产路径用三参版）。
    NetshResult connect(const QString& ssid, const QString& iface = {}); // 40s
    NetshResult disconnect(const QString& iface = {});

    // 参数拼装纯函数（可单测；QProcess 传参无需引号，含空格作单个 key=value 参数）
    static QStringList showInterfacesArgs(const QString& iface);
    static QStringList showNetworksArgs(const QString& iface);
    static QStringList addProfileArgs(const QString& filePath, const QString& iface);
    static QStringList deleteProfileArgs(const QString& profileName, const QString& iface);
    /// `wlan connect name=<profileName> ssid=<ssid> [interface=<iface>]`（生产路径，三参）。
    /// ⚠️ 同样不给 iface 默认值，否则与下面的两参兼容重载二义。
    static QStringList connectArgs(const QString& profileName, const QString& ssid,
                                   const QString& iface);
    /// 兼容重载（等价 profileName = ssid；只给旧测试/旧调用用）。
    static QStringList connectArgs(const QString& ssid, const QString& iface);
    static QStringList disconnectArgs(const QString& iface);

    // 输出解码（对齐 _decode：OEM→ANSI→utf-8-sig→UTF-8，失败 replace 兜底）
    static QString decode(const QByteArray& payload);

private:
    QString m_program;
    int m_timeoutMs;
};

} // namespace wifitools
