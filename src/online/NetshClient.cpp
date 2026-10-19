#include "NetshClient.h"

#include <QElapsedTimer>
#include <QFileInfo>
#include <QProcess>
#include <QStringConverter>
#include <QStringDecoder>

namespace wifitools {

namespace {
// 取消退出码（Runner 本地口径，NeTools 无此概念：其 cancel 只置 flag）
constexpr int kCancelExitCode = 130;
// 超时退出码（对齐 TimeoutExpired→124）
constexpr int kTimeoutExitCode = 124;
// 程序缺失退出码（对齐 FileNotFoundError→127）
constexpr int kMissingExitCode = 127;

QStringList withInterface(QStringList args, const QString& iface)
{
    if (!iface.isEmpty())
        args << (QStringLiteral("interface=") + iface);
    return args;
}
} // namespace

NetshClient::NetshClient(QString program, int timeoutMs)
    : m_program(std::move(program))
    , m_timeoutMs(timeoutMs)
{
}

NetshResult NetshClient::run(const QStringList& args, int timeoutMs,
                             std::atomic<bool>* cancel)
{
    const int budget = timeoutMs >= 0 ? timeoutMs : m_timeoutMs;
    const QStringList command{QStringList{m_program} + args};
    NetshResult result;
    result.command = command;

    QProcess proc;
    proc.setProgram(m_program);
    proc.setArguments(args);
    proc.start();
    // 切片等 started：waitForStarted(10000) 一次等满 10s，期间 cancel 杀不进来
    // （I-001）。改 100ms 切片轮询，总预算仍 10s；cancel 置位即 kill 走 130。
    {
        QElapsedTimer startedTimer;
        startedTimer.start();
        bool started = false;
        while (startedTimer.elapsed() < 10000) {
            if (cancel && cancel->load()) {
                proc.kill();
                proc.waitForFinished(5000);
                result.ok = false;
                result.exitCode = kCancelExitCode;
                result.stdoutText = decode(proc.readAllStandardOutput());
                result.stderrText = decode(proc.readAllStandardError());
                return result;
            }
            if (proc.waitForStarted(100))
                started = true;
            if (started || proc.state() != QProcess::Starting)
                break;
        }
        if (!started && proc.state() == QProcess::Starting) {
            proc.kill();
            result.ok = false;
            result.exitCode = kMissingExitCode; // 起不来按"程序缺失"口径
            result.stderrText = proc.errorString();
            return result;
        }
        if (proc.error() == QProcess::FailedToStart) {
            result.ok = false;
            result.exitCode = kMissingExitCode; // 对齐"未找到 netsh"→127
            result.stderrText = proc.errorString();
            return result;
        }
    }

    QElapsedTimer timer;
    timer.start();
    while (proc.state() != QProcess::NotRunning) {
        if (cancel && cancel->load()) {
            proc.kill();
            proc.waitForFinished(5000);
            result.ok = false;
            result.exitCode = kCancelExitCode;
            result.stdoutText = decode(proc.readAllStandardOutput());
            result.stderrText = decode(proc.readAllStandardError());
            return result;
        }
        if (timer.elapsed() > budget) {
            proc.kill();
            proc.waitForFinished(5000);
            result.ok = false;
            result.exitCode = kTimeoutExitCode; // 对齐超时→124
            result.stdoutText = decode(proc.readAllStandardOutput());
            result.stderrText = decode(proc.readAllStandardError());
            if (result.stderrText.isEmpty())
                result.stderrText = QStringLiteral("命令执行超时。");
            return result;
        }
        proc.waitForFinished(200); // 切片：每 200ms 查 cancel/超时
    }

    result.stdoutText = decode(proc.readAllStandardOutput());
    result.stderrText = decode(proc.readAllStandardError());
    result.exitCode = proc.exitCode();
    result.ok = (proc.exitStatus() == QProcess::NormalExit && result.exitCode == 0);
    return result;
}

NetshResult NetshClient::showInterfaces(const QString& iface)
{
    // 注意：`netsh wlan show interfaces` 本身无 interface= 参数，
    // 传名即单网卡作用域是"先按名过滤解析结果"，不要把 interface= 传给 netsh。
    return run(showInterfacesArgs(iface));
}

NetshResult NetshClient::showNetworks(const QString& iface)
{
    return run(showNetworksArgs(iface));
}

NetshResult NetshClient::addProfile(const QString& filePath, const QString& iface)
{
    return run(addProfileArgs(filePath, iface));
}

NetshResult NetshClient::deleteProfile(const QString& profileName, const QString& iface)
{
    return run(deleteProfileArgs(profileName, iface));
}

NetshResult NetshClient::connect(const QString& profileName, const QString& ssid,
                                 const QString& iface)
{
    // 生产路径：name= 是临时 profile 的唯一名、ssid= 是真实 SSID，两者必须分开传（P0-3/P0-4）。
    return run(connectArgs(profileName, ssid, iface), 40000);
}

NetshResult NetshClient::connect(const QString& ssid, const QString& iface)
{
    // 兼容重载（等价 profileName = ssid）：只给旧测试/旧调用用，生产路径走三参版。
    return connect(ssid, ssid, iface);
}

NetshResult NetshClient::disconnect(const QString& iface)
{
    return run(disconnectArgs(iface));
}

QStringList NetshClient::showInterfacesArgs(const QString& /*iface*/)
{
    return {QStringLiteral("wlan"), QStringLiteral("show"), QStringLiteral("interfaces")};
}

QStringList NetshClient::showNetworksArgs(const QString& iface)
{
    return withInterface(
        {QStringLiteral("wlan"), QStringLiteral("show"), QStringLiteral("networks"),
         QStringLiteral("mode=bssid")},
        iface);
}

QStringList NetshClient::addProfileArgs(const QString& filePath, const QString& iface)
{
    // 对齐 os.path.abspath：传绝对路径
    const QString abs = QFileInfo(filePath).absoluteFilePath();
    return withInterface({QStringLiteral("wlan"), QStringLiteral("add"),
                          QStringLiteral("profile"),
                          QStringLiteral("filename=") + abs},
                         iface);
}

QStringList NetshClient::deleteProfileArgs(const QString& profileName, const QString& iface)
{
    // 删的是 **profile 名**（临时配置的唯一名），不是 SSID：拿 SSID 当参数会删掉用户的既有配置。
    return withInterface({QStringLiteral("wlan"), QStringLiteral("delete"),
                          QStringLiteral("profile"),
                          QStringLiteral("name=") + profileName},
                         iface);
}

QStringList NetshClient::connectArgs(const QString& profileName, const QString& ssid,
                                     const QString& iface)
{
    // 必须同时传 name= 与 ssid= 双参数（对齐 netsh.py::connect），但两者**不是同一个串**：
    // name= 是 profile 名（我们自己的临时配置，WiFiTools-<20hex>），ssid= 是真实 SSID。
    // P0-3/P0-4 的根因之一就是旧实现把 SSID 同时塞给了这两个参数。
    return withInterface({QStringLiteral("wlan"), QStringLiteral("connect"),
                          QStringLiteral("name=") + profileName,
                          QStringLiteral("ssid=") + ssid},
                         iface);
}

QStringList NetshClient::connectArgs(const QString& ssid, const QString& iface)
{
    // 兼容重载（等价 profileName = ssid）：只给旧测试/旧调用用，生产路径走三参版。
    return connectArgs(ssid, ssid, iface);
}

QStringList NetshClient::disconnectArgs(const QString& iface)
{
    return withInterface({QStringLiteral("wlan"), QStringLiteral("disconnect")}, iface);
}

QString NetshClient::decode(const QByteArray& payload)
{
    if (payload.isEmpty())
        return {};
    // 对齐 _decode 顺序：OEM→ANSI→utf-8-sig→UTF-8。
    // QProcess 子进程继承控制台代码页，做不到 NeTools 那样逐次 SetConsoleCP，
    // 解码侧多试编码即等价覆盖。Qt6 无 QTextCodec，用 QStringDecoder：
    // 先试严格 UTF-8（invalidChars==0 才算过），再回退本地编码
    // （Windows 下 fromLocal8Bit = ACP；OEM 与 ACP 接近，netsh 中文输出两种都可读）。
    {
        QStringDecoder utf8(QStringConverter::Utf8);
        const QString text = utf8.decode(payload);
        if (!utf8.hasError()) {
            // utf-8-sig：吞 BOM（对齐 _decode 的 "utf-8-sig" 一段）
            if (!text.isEmpty() && text.front() == QChar(0xFEFF))
                return text.mid(1);
            return text;
        }
    }
    return QString::fromLocal8Bit(payload);
}

} // namespace wifitools
