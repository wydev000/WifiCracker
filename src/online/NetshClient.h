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
    NetshResult deleteProfile(const QString& ssid, const QString& iface = {});
    NetshResult connect(const QString& ssid, const QString& iface = {}); // 40s
    NetshResult disconnect(const QString& iface = {});

    // 参数拼装纯函数（可单测；QProcess 传参无需引号，含空格作单个 key=value 参数）
    static QStringList showInterfacesArgs(const QString& iface);
    static QStringList showNetworksArgs(const QString& iface);
    static QStringList addProfileArgs(const QString& filePath, const QString& iface);
    static QStringList deleteProfileArgs(const QString& ssid, const QString& iface);
    static QStringList connectArgs(const QString& ssid, const QString& iface);
    static QStringList disconnectArgs(const QString& iface);

    // 输出解码（对齐 _decode：OEM→ANSI→utf-8-sig→UTF-8，失败 replace 兜底）
    static QString decode(const QByteArray& payload);

private:
    QString m_program;
    int m_timeoutMs;
};

} // namespace wifitools
