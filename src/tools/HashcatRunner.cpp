#include "HashcatRunner.h"

#include "../utils/Encoding.h"
#include "../utils/PathUtils.h"

#include <QProcess>
#include <QProcessEnvironment>
#include <QElapsedTimer>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QString>
#include <QStringList>

#include <filesystem>

#ifdef _WIN32
#include <windows.h>
#include <tlhelp32.h>
#endif

namespace wifitools {

namespace {
std::filesystem::path g_toolPath;

#ifdef _WIN32
/// 挂起/恢复目标进程内所有线程（Windows）
/// @param pid    目标进程 PID（QProcess::processId()）
/// @param suspend true=挂起，false=恢复
void setProcessSuspended(qint64 pid, bool suspend)
{
    if (pid <= 0)
        return;
    const DWORD targetPid = static_cast<DWORD>(pid);
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
        return;
    THREADENTRY32 te;
    te.dwSize = sizeof(te);
    if (Thread32First(snapshot, &te)) {
        do {
            if (te.th32OwnerProcessID == targetPid) {
                HANDLE thread = OpenThread(THREAD_SUSPEND_RESUME, FALSE,
                                           te.th32ThreadID);
                if (thread) {
                    if (suspend)
                        SuspendThread(thread);
                    else
                        ResumeThread(thread);
                    CloseHandle(thread);
                }
            }
        } while (Thread32Next(snapshot, &te));
    }
    CloseHandle(snapshot);
}

/// 请求 hashcat 正常结束（等同其 "f"/Ctrl+C 行为，保存 restore 断点）
/// 原理：附接子进程控制台并发送 CTRL_C 事件，若 hashcat 未捕获则等同直接退出。
/// @return 是否成功发送
bool requestGracefulExit(qint64 pid)
{
    if (pid <= 0)
        return false;
    const DWORD targetPid = static_cast<DWORD>(pid);
    FreeConsole();
    if (!AttachConsole(targetPid))
        return false;
    SetConsoleCtrlHandler(nullptr, TRUE); // 忽略发到本进程的 Ctrl+C
    const bool sent = GenerateConsoleCtrlEvent(CTRL_C_EVENT, 0) != 0;
    FreeConsole();
    return sent;
}

/// 定位 CUDA Toolkit bin 目录（须含 nvrtc64_*.dll）。
/// hashcat 7.x 通过加载 NVRTC 启用 CUDA 后端；若子进程 PATH 中没有 CUDA bin，
/// 会输出 "Failed to initialize NVIDIA RTC library / CUDA SDK Toolkit not
/// installed" 并退回 OpenCL。原始 .bat 脚本由控制台启动，继承含 CUDA bin
/// 的系统 PATH，故无此警告，这里为 QProcess 补齐同样的查找逻辑。
QString findCudaBinDir()
{
    static const QString installBase =
        QStringLiteral("NVIDIA GPU Computing Toolkit/CUDA");
    const auto env = QProcessEnvironment::systemEnvironment();

    // 1) 优先 CUDA_PATH_V<major>_<minor>（明确版本），取最高版本
    QString best;
    for (const auto& key : env.keys()) {
        if (!key.startsWith(QStringLiteral("CUDA_PATH_V"),
                            Qt::CaseInsensitive))
            continue;
        const QString bin = env.value(key) + QStringLiteral("/bin");
        if (!QDir(bin).entryList({QStringLiteral("nvrtc64*.dll")}).isEmpty()
            && (best.isEmpty() || key.compare(best, Qt::CaseInsensitive) > 0))
            best = bin;
    }
    if (!best.isEmpty())
        return best;
    // 2) CUDA_PATH 统称变量
    if (env.contains(QStringLiteral("CUDA_PATH"))) {
        const QString bin = env.value(QStringLiteral("CUDA_PATH"))
                            + QStringLiteral("/bin");
        if (!QDir(bin).entryList({QStringLiteral("nvrtc64*.dll")}).isEmpty())
            return bin;
    }
    // 3) 兜底扫描常见安装目录（新版本优先）
    const QStringList roots = { QStringLiteral("C:/Program Files/")
                                    + installBase,
                                QStringLiteral("C:/Program Files (x86)/")
                                    + installBase };
    for (const auto& root : roots) {
        const auto verDirs =
            QDir(root).entryList({QStringLiteral("v*")},
                                 QDir::Dirs | QDir::NoDotAndDotDot,
                                 QDir::Name | QDir::Reversed);
        for (const auto& v : verDirs) {
            const QString bin =
                root + QLatin1Char('/') + v + QStringLiteral("/bin");
            if (!QDir(bin).entryList({QStringLiteral("nvrtc64*.dll")}).isEmpty())
                return bin;
        }
    }
    return {};
}

/// 为子进程准备环境：把 CUDA Toolkit bin 前置到 PATH，
/// 使 hashcat 能加载 NVRTC，行为与原始控制台脚本一致。
void prepareChildEnvironment(QProcess& proc)
{
    const QString cudaBin = findCudaBinDir();
    if (cudaBin.isEmpty())
        return;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    QStringList path = env.value(QStringLiteral("Path"))
                           .split(QLatin1Char(';'), Qt::SkipEmptyParts);
    if (path.contains(cudaBin, Qt::CaseInsensitive))
        return;
    path.prepend(cudaBin);
    env.insert(QStringLiteral("Path"), path.join(QLatin1Char(';')));
    proc.setProcessEnvironment(env);
}
#endif

} // namespace

void HashcatRunner::setToolPath(const std::filesystem::path& toolPath)
{
    g_toolPath = toolPath;
}

std::filesystem::path HashcatRunner::toolPath()
{
    return g_toolPath;
}

int HashcatRunner::detectMode(const std::filesystem::path& hashFile)
{
    const auto ext = hashFile.extension().string();
    if (ext == ".hc22000")
        return 22000;
    if (ext == ".hccapx")
        return 2500;
    return 0;
}

bool HashcatRunner::isAvailable()
{
    return !g_toolPath.empty() && std::filesystem::exists(g_toolPath);
}

int HashcatRunner::runCrack(const HashcatConfig& config,
                            const std::filesystem::path& hashFile,
                            const std::filesystem::path& dictFile,
                            const std::filesystem::path& outFile,
                            HashcatLogCallback log,
                            std::atomic<bool>* cancelFlag,
                            std::atomic<bool>* pauseFlag,
                            std::atomic<bool>* finishFlag)
{
    if (g_toolPath.empty())
        return -1;

    int mode = config.mode;
    if (mode == 0)
        mode = detectMode(hashFile);

    QStringList args;
    args << QStringLiteral("-m") << QString::number(mode);
    args << QStringLiteral("-a") << QString::number(config.attackMode);
    args << QStringLiteral("-w") << QString::number(config.workload);
    args << QStringLiteral("-D") << QString::fromStdString(config.devices);
    if (!config.deviceIds.empty())
        args << QStringLiteral("-d") << QString::fromStdString(config.deviceIds);
    args << QStringLiteral("-c") << QString::number(config.blockSize);
    if (config.force)
        args << QStringLiteral("--force");
    if (config.status)
        args << QStringLiteral("--status");
    args << QStringLiteral("--status-timer") << QString::number(config.statusTimer);
    for (const auto& rule : config.rules)
        args << QStringLiteral("-r") << QString::fromStdString(rule);
    if (!config.session.empty())
        args << QStringLiteral("--session") << QString::fromStdString(config.session);
    if (config.restore)
        args << QStringLiteral("--restore");
    args << QStringLiteral("-o") << PathUtils::toQString(outFile);
    // 显式指定 potfile 输出路径，保证 UI 识别/导出读取与 hashcat 实际写入一致
    //（hashcat 默认把 potfile 写到自身工作目录，与配置的 AppConfig.potfilePath 不一致）
    if (!config.potfilePath.empty())
        args << QStringLiteral("--potfile-path")
             << PathUtils::toQString(config.potfilePath);
    if (!config.extraArgs.empty()) {
        // 附加参数按空白拆分（简单处理，支持引号）
        const auto extra = QString::fromStdString(config.extraArgs);
        args << extra.split(QRegularExpression(QStringLiteral("\\s+")),
                            Qt::SkipEmptyParts);
    }

    args << PathUtils::toQString(hashFile);
    if (config.attackMode == 3) {
        args << QString::fromStdString(config.mask);
    } else {
        args << PathUtils::toQString(dictFile);
    }

    QProcess proc;
    proc.setProgram(PathUtils::toQString(g_toolPath));
    proc.setArguments(args);
    // hashcat 按相对路径 ./OpenCL/ 等查找内核目录，必须以其安装目录为工作目录
    proc.setWorkingDirectory(PathUtils::toQString(g_toolPath.parent_path()));
    // 子进程 PATH 补上 CUDA Toolkit bin，避免 NVRTC 加载失败退回 OpenCL
    prepareChildEnvironment(proc);
    // 合并 stdout/stderr：hashcat 的启动横幅/警告走 stderr，状态块走 stdout，
    // 合并后逐行回调，保证所有输出都进入日志视图
    proc.setProcessChannelMode(QProcess::MergedChannels);

    proc.start();
    if (!proc.waitForStarted(10000))
        return -1;

    // 逐行读取输出（UTF-8 解码）
    bool wasPaused = false;
    bool finishSent = false;
#ifdef _WIN32
    const qint64 procId = proc.processId();
    QElapsedTimer finishTimer;
#endif
    while (proc.state() != QProcess::NotRunning) {
        if (cancelFlag && cancelFlag->load()) {
            proc.kill();
            proc.waitForFinished(5000);
            return 1;
        }
#ifdef _WIN32
        // 暂停/恢复：pauseFlag 值变化时挂起/恢复进程线程
        if (pauseFlag) {
            const bool paused = pauseFlag->load();
            if (paused != wasPaused) {
                setProcessSuspended(procId, paused);
                wasPaused = paused;
            }
        }
        // 正常结束（同 hashcat 的 f/Ctrl+C）：发一次 Ctrl+C，hashcat 保存 restore 后退出
        if (finishFlag && finishFlag->load() && !finishSent) {
            if (requestGracefulExit(procId)) {
                if (log)
                    log("已请求正常结束，等待 hashcat 保存进度...");
            } else {
                if (log)
                    log("无法向 hashcat 发送 Ctrl+C，将直接结束");
            }
            finishSent = true; // 只尝试一次，走超时兜底
            finishTimer.start();
        }
        if (finishSent && finishTimer.elapsed() > 20000) {
            // 优雅退出超时，强制结束
            proc.kill();
            proc.waitForFinished(5000);
            return 1;
        }
#endif
        proc.waitForReadyRead(200);
        while (proc.canReadLine()) {
            const QByteArray line = proc.readLine();
            if (log)
                log(EncodingUtils::decodeProcessBytes(line).toStdString());
        }
    }
    // 读取剩余输出
    while (proc.canReadLine()) {
        const QByteArray line = proc.readLine();
        if (log)
            log(EncodingUtils::decodeProcessBytes(line).toStdString());
    }
    return proc.exitCode();
}

std::vector<std::string> HashcatRunner::showCracked(const std::filesystem::path& hashFile,
                                                    int mode)
{
    std::vector<std::string> lines;
    if (g_toolPath.empty())
        return lines;
    if (mode == 0)
        mode = detectMode(hashFile);

    QProcess proc;
    proc.setProgram(PathUtils::toQString(g_toolPath));
    proc.setArguments({
        QStringLiteral("-m"), QString::number(mode),
        QStringLiteral("--show"),
        PathUtils::toQString(hashFile),
    });
    proc.setWorkingDirectory(PathUtils::toQString(g_toolPath.parent_path()));
    prepareChildEnvironment(proc);
    proc.start();
    if (!proc.waitForStarted(10000))
        return lines;
    if (!proc.waitForFinished(-1))
        return lines;

    const QByteArray out = proc.readAllStandardOutput();
    for (const auto& line : out.split('\n')) {
        if (!line.trimmed().isEmpty())
            lines.push_back(EncodingUtils::decodeProcessBytes(line).toStdString());
    }
    return lines;
}

std::vector<std::string> HashcatRunner::showLeft(const std::filesystem::path& hashFile,
                                                 int mode)
{
    std::vector<std::string> lines;
    if (g_toolPath.empty())
        return lines;
    if (mode == 0)
        mode = detectMode(hashFile);

    QProcess proc;
    proc.setProgram(PathUtils::toQString(g_toolPath));
    proc.setArguments({
        QStringLiteral("-m"), QString::number(mode),
        QStringLiteral("--left"),
        PathUtils::toQString(hashFile),
    });
    proc.setWorkingDirectory(PathUtils::toQString(g_toolPath.parent_path()));
    prepareChildEnvironment(proc);
    proc.start();
    if (!proc.waitForStarted(10000))
        return lines;
    if (!proc.waitForFinished(-1))
        return lines;

    const QByteArray out = proc.readAllStandardOutput();
    for (const auto& line : out.split('\n')) {
        if (!line.trimmed().isEmpty())
            lines.push_back(EncodingUtils::decodeProcessBytes(line).toStdString());
    }
    return lines;
}

} // namespace wifitools