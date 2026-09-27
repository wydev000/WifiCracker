#include "HashcatRunner.h"

#include "HashcatConfigKeys.h"
#include "../utils/Encoding.h"
#include "../utils/PathUtils.h"

#include <QProcess>
#include <QProcessEnvironment>
#include <QElapsedTimer>
#include <QDir>
#include <QFileInfo>
#include <QString>
#include <QStringList>

#include <filesystem>
#include <thread>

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

/// 定位随包分发的便携 PoCL CPU 后端（hashcat 同级 tools/pocl/bin/pocl.dll）。
/// PoCL 是唯一可再分发的 CPU OpenCL 实现（MIT 开源，随软件整目录打包，免安装）；
/// hashcat 5.0 起移除了原生 CPU 后端，CPU 必须经 OpenCL CPU 运行时提供。
/// 目录布局保持官方安装器的 bin/share 结构（pocl.dll 按自身位置解析 ../share/pocl），
/// 缺 include/ 头文件时 PoCL JIT 编译 hashcat 内核会报 "file not found"。
std::filesystem::path bundledPoclDll()
{
    if (g_toolPath.empty())
        return {};
    return g_toolPath.parent_path().parent_path()
        / QStringLiteral("pocl").toStdWString()
        / QStringLiteral("bin").toStdWString()
        / QStringLiteral("pocl.dll").toStdWString();
}

/// 为子进程准备环境：
///   1. CUDA Toolkit bin 前置到 PATH，使 hashcat 能加载 NVRTC（行为与原始控制台脚本一致）
///   2. 注入内置 PoCL —— 仅当 OCL_ICD_FILENAMES 已配好才 setProcessEnvironment
///      （否则 env 为空时 QProcess 会用默认环境，行为不变）
///   3. 按参数面板的「CPU 负载」注入 POCL_CPU_MAX_CU_COUNT
///
/// ICD 注册方式：Khronos ICD loader 的 README 明文规定，**Windows 上 OCL_ICD_VENDORS
/// 与 OPENCL_VENDOR_PATH 只对 Linux/Android 生效**（改环境变量目录扫描那套在 Windows 上
/// 不读），唯一跨平台有效的变量是 OCL_ICD_FILENAMES。它的语义是"**追加**的 ICD 列表、枚举
/// 排在最前、不替换默认机制"，因此系统已装驱动（NVIDIA/AMD 注册表项）照常枚举，只是 PoCL
/// 排第一。实测：仅设 OCL_ICD_FILENAMES，hashcat -I 同时看到 PoCL CPU 与 NVIDIA GPU。
/// 既然是"追加"语义，父进程已有的 ICD 项必须**保留**（用 ';' 拼接），
/// 直接 insert 覆盖会让用户自己配的第三方 ICD（如 Intel 核显）凭空消失。
void prepareChildEnvironment(QProcess& proc, const HashcatConfig& config)
{
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    bool changed = false;

    const QString cudaBin = findCudaBinDir();
    if (!cudaBin.isEmpty()) {
        QStringList path = env.value(QStringLiteral("Path"))
                               .split(QLatin1Char(';'), Qt::SkipEmptyParts);
        if (!path.contains(cudaBin, Qt::CaseInsensitive)) {
            path.prepend(cudaBin);
            env.insert(QStringLiteral("Path"), path.join(QLatin1Char(';')));
            changed = true;
        }
    }

    const auto poclDll = bundledPoclDll();
    if (!poclDll.empty() && std::filesystem::exists(poclDll)) {
        const QString pocl = PathUtils::toQString(poclDll);
        const QString key = QStringLiteral("OCL_ICD_FILENAMES");
        const QString prev = env.value(key);
        if (prev.isEmpty()) {
            env.insert(key, pocl);
            changed = true;
        } else if (!prev.split(QLatin1Char(';'), Qt::SkipEmptyParts)
                        .contains(pocl, Qt::CaseInsensitive)) {
            // 排最前：PoCL 平台在 hashcat -I 里排在 NVIDIA 之前
            env.insert(key, pocl + QLatin1Char(';') + prev);
            changed = true;
        }
        // 父进程已指向同一个 DLL 时什么都不改（不白算一次 changed）
    }

    // PoCL 计算单元数（0 = 自动全部逻辑核心；仅设备类型含 CPU 时才非 0）
    const int cu = HashcatRunner::resolvePoclCpuMaxCu(config);
    if (cu > 0) {
        env.insert(QStringLiteral("POCL_CPU_MAX_CU_COUNT"), QString::number(cu));
        changed = true;
    }

    if (changed)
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

QStringList HashcatRunner::splitExtraArgs(const QString& text)
{
    QStringList out;
    QString cur;
    bool inQuotes = false;
    bool has = false;
    // 直接走 QString 底层的 char16_t 码元，不用 QChar 包一层：QChar 只是个
    // char16_t 的薄壳（它的 operator char16_t 是 explicit，循环变量拿不到），
    // 而这里只需要比大小/判空白。
    // 反斜杠**不**参与解析：Windows 路径里的 \ 一律原样保留（故不支持 \" 这种转义）。
    for (qsizetype i = 0; i < text.size(); ++i) {
        const char16_t c = text.at(i).unicode();
        if (c == u'"') {
            inQuotes = !inQuotes;
            has = true; // 空引号 "" 也算一个显式空参数
        } else if (!inQuotes && QChar::isSpace(c)) {
            if (has) {
                out << cur;
                cur.clear();
                has = false;
            }
        } else {
            cur += QChar(c);
            has = true;
        }
    }
    if (has)
        out << cur;
    return out;
}

QString HashcatRunner::joinCommand(const QStringList& args)
{
    // 引号规则照 Windows 的反解析规则（CommandLineToArgvW）写，不是"看着像就加引号"：
    //   * 含空白/引号或为空的参数 → 整体加引号；
    //   * 参数内的 "            → 写成 \"；
    //   * 参数末尾的 \          → 翻倍（否则末尾的 \ 会把收尾引号吃掉，变成转义）；
    //   * 其它参数原样输出。
    // 这样预览里的命令行复制到 cmd/PowerShell 就是 hashcat 真正收到的那一条。
    QStringList quoted;
    quoted.reserve(args.size());
    for (const QString& a : args) {
        const bool needQuote = a.isEmpty()
                               || a.contains(QLatin1Char(' '))
                               || a.contains(QLatin1Char('\t'))
                               || a.contains(QLatin1Char('"'));
        if (!needQuote) {
            quoted << a;
            continue;
        }
        QString out;
        out.reserve(a.size() + 2);
        out += QLatin1Char('"');
        for (qsizetype i = 0; i < a.size(); ++i) {
            const QChar c = a.at(i);
            if (c == QLatin1Char('\\')) {
                // 整段连续反斜杠一起处理：反解析规则是「2n 个 \ + " → n 个 \ + 一个
                // "」，而参数末尾的 \ 后面紧跟的是我们补上的收尾引号，也得成对写出
                // （少写一个，收尾引号就被吃掉当转义，整条命令的引号全部错位）
                qsizetype j = i;
                while (j < a.size() && a.at(j) == QLatin1Char('\\'))
                    ++j;
                const qsizetype run = j - i;
                const bool beforeQuote =
                    (j < a.size() && a.at(j) == QLatin1Char('"')) || j == a.size();
                out += QString(beforeQuote ? run * 2 : run, QLatin1Char('\\'));
                i = j - 1; // 循环自增后落到 j
                continue;
            }
            if (c == QLatin1Char('"'))
                out += QLatin1Char('\\');
            out += c;
        }
        out += QLatin1Char('"');
        quoted << out;
    }
    return quoted.join(QLatin1Char(' '));
}

QStringList HashcatRunner::buildArgs(const HashcatConfig& config,
                                     const std::filesystem::path& hashFile,
                                     const std::filesystem::path& dictFile,
                                     const std::filesystem::path& outFile)
{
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
    // outFile 为空就**整个 -o 都不传**：传 `-o ""` 会让 hashcat 把破解结果写进一个
    // 空文件名（Windows 上直接创建失败），"只破解不导出"的用法根本没法用。
    // potfile 同理（空值连参数名一起去掉，半个参数更糟）
    if (!outFile.empty())
        args << QStringLiteral("-o") << PathUtils::toQString(outFile);
    // 显式指定 potfile 输出路径，保证 UI 识别/导出读取与 hashcat 实际写入一致
    //（hashcat 默认把 potfile 写到自身工作目录，与配置的 AppConfig.potfilePath 不一致）
    if (!config.potfilePath.empty())
        args << QStringLiteral("--potfile-path")
             << PathUtils::toQString(config.potfilePath);
    args << splitExtraArgs(QString::fromStdString(config.extraArgs));

    args << PathUtils::toQString(hashFile);
    if (config.attackMode == 3)
        args << QString::fromStdString(config.mask); // 掩码攻击：第三位置参数是掩码
    else
        // 原生反斜杠：命中 hashcat 既有字典索引的关键，详见 PathUtils::toNativeSeparators
        args << PathUtils::toNativeSeparators(PathUtils::toQString(dictFile));
    return args;
}

int HashcatRunner::resolvePoclCpuMaxCu(const HashcatConfig& config)
{
    // 设备类型不含 CPU（-D 2 纯 GPU）时 PoCL 根本不会被 ICD loader 加载，
    // 注入环境变量没有任何作用，反而让行为难以推断。
    if (config.devices.find('1') == std::string::npos)
        return 0;
    // 正值 = 固定 CU 数（面板手动输入，任意正值原样透传，不设上限）
    if (config.poclCpuMaxCu > 0)
        return config.poclCpuMaxCu;
    // <= 0（含 0 与历史遗留的 -1）= 自动：取本机逻辑核心数。实测逻辑核比物理核更快
    // （6C/12T：6 CU = 18.6 kH/s，12 CU = 23.5 kH/s），超线程对 PBKDF2 这类
    // 整数流水线计算仍能填满执行单元。hardware_concurrency 返回 0 时不注入，
    // 宁可沿用 PoCL 默认，也不要注入非法的 0。
    const unsigned n = std::thread::hardware_concurrency();
    return n > 0 ? static_cast<int>(n) : 0;
}

HashcatConfig HashcatRunner::configFromMap(const QVariantMap& map,
                                           const std::filesystem::path& potfilePath)
{
    HashcatConfig cfg;
    // 直接拷贝 path，不能 .string()：Windows 上 path 以 wchar_t 存储，
    // .string() 会按 ANSI 代码页做有损窄化，中文路径在此被破坏
    cfg.potfilePath = potfilePath;

    if (map.contains(keys::kMode))
        cfg.mode = map.value(keys::kMode).toInt();
    if (map.contains(keys::kAttackMode))
        cfg.attackMode = map.value(keys::kAttackMode).toInt();
    if (map.contains(keys::kWorkload))
        cfg.workload = map.value(keys::kWorkload).toInt();
    if (map.contains(keys::kDevices))
        cfg.devices = map.value(keys::kDevices).toString().toStdString();
    if (map.contains(keys::kDeviceIds))
        cfg.deviceIds = map.value(keys::kDeviceIds).toString().toStdString();
    if (map.contains(keys::kBlockSize))
        cfg.blockSize = map.value(keys::kBlockSize).toInt();
    if (map.contains(keys::kPoclCpuMaxCu))
        cfg.poclCpuMaxCu = map.value(keys::kPoclCpuMaxCu).toInt();
    if (map.contains(keys::kForce))
        cfg.force = map.value(keys::kForce).toBool();
    if (map.contains(keys::kStatus))
        cfg.status = map.value(keys::kStatus).toBool();
    if (map.contains(keys::kStatusTimer))
        cfg.statusTimer = map.value(keys::kStatusTimer).toInt();
    if (map.contains(keys::kRules)) {
        cfg.rules.clear();
        for (const QVariant& v : map.value(keys::kRules).toList())
            cfg.rules.push_back(v.toString().toStdString());
    }
    if (map.contains(keys::kMask))
        cfg.mask = map.value(keys::kMask).toString().toStdString();
    if (map.contains(keys::kSession))
        cfg.session = map.value(keys::kSession).toString().toStdString();
    if (map.contains(keys::kRestore))
        cfg.restore = map.value(keys::kRestore).toBool();
    if (map.contains(keys::kExtraArgs))
        cfg.extraArgs = map.value(keys::kExtraArgs).toString().toStdString();
    return cfg;
}

int HashcatRunner::runCrack(const HashcatConfig& config,
                            const std::filesystem::path& hashFile,
                            const std::filesystem::path& dictFile,
                            const std::filesystem::path& outFile,
                            HashcatLogCallback log,
                            std::atomic<bool>* cancelFlag,
                            std::atomic<bool>* pauseFlag,
                            std::atomic<bool>* finishFlag,
                            std::string* startError)
{
    if (g_toolPath.empty()) {
        if (startError)
            *startError = "未设置 hashcat 可执行文件路径";
        if (log)
            log("[错误] hashcat 启动失败: 未设置 hashcat 可执行文件路径\n");
        return kHashcatNotStarted;
    }

    const QStringList args = buildArgs(config, hashFile, dictFile, outFile);

    // 真实命令行回显：与参数面板「命令行预览」同源（都是 buildArgs 的输出），
    // 排查参数是否真的生效看这一行即可。
    // 必须以 \n 收尾：本回调交付的是"块"，这一条是我们自己造的记录，
    // 不自带换行就会被下游 OutputFramer 的当前行缓冲一直扣着，末尾还可能
    // 和子进程的第一行输出粘成一行。
    if (log) {
        QStringList full = {PathUtils::toQString(g_toolPath)};
        full += args;
        const QString cmdline =
            QStringLiteral("[信息] hashcat 命令行: ") + joinCommand(full)
            + QLatin1Char('\n');
        log(cmdline.toStdString());
    }

    QProcess proc;
    proc.setProgram(PathUtils::toQString(g_toolPath));
    proc.setArguments(args);
    // hashcat 按相对路径 ./OpenCL/ 等查找内核目录，必须以其安装目录为工作目录
    proc.setWorkingDirectory(PathUtils::toQString(g_toolPath.parent_path()));
    // 子进程 PATH 补上 CUDA Toolkit bin，避免 NVRTC 加载失败退回 OpenCL
    prepareChildEnvironment(proc, config);
    // 合并 stdout/stderr：hashcat 的启动横幅/警告走 stderr，状态块走 stdout，
    // 合并后逐块回调，保证所有输出都进入日志视图
    proc.setProcessChannelMode(QProcess::MergedChannels);

    // 下面三个 lambda 刻意定义在 start() 之前：启动失败也是一条出口，
    // 同样要走"读干净 + flush"的收尾（虽然此时管道里必然是空的），
    // 这样"出口必须排空解码器"这件事只有一处实现，改一处就够。
    bool wasPaused = false;
    bool finishSent = false;
    EncodingUtils::StreamDecoder decoder;
    // 唯一的日志出口：空块不回调，免得上层 append 一个空行
    auto emitText = [&log](const std::string& text) {
        if (log && !text.empty())
            log(text);
    };
    // 唯一的收尾出口：**先 decode 再 flush**。只 decode 不 flush 的话，管道里最后
    // 那半条记录（尤其末尾还挂着半个多字节字符的）永远交不出去，日志尾部静默截断；
    // flush 漏掉的字节就卡在解码器里，谁也看不见。四个出口（正常/取消/超时/启动
    // 失败）都走它，别各写一份。
    auto drain = [&proc, &decoder, &emitText]() {
        if (const QByteArray rest = proc.readAll(); !rest.isEmpty())
            emitText(decoder.decode(rest).toStdString());
        emitText(decoder.flush().toStdString());
    };
    auto feed = [&decoder, &emitText](const QByteArray& chunk) {
        if (!chunk.isEmpty())
            emitText(decoder.decode(chunk).toStdString());
    };

    proc.start();
    if (!proc.waitForStarted(10000)) {
        // 启动失败与"退出码 -1"必须能分开：调用方要靠它提示"路径/权限有问题"，
        // 而不是报"hashcat 崩溃"
        drain();
        const QString reason = proc.errorString();
        if (startError)
            *startError = reason.toStdString();
        if (log)
            log(("[错误] hashcat 启动失败: " + reason + QLatin1Char('\n')).toStdString());
        return kHashcatNotStarted;
    }

#ifdef _WIN32
    const qint64 procId = proc.processId();
    QElapsedTimer finishTimer;
#endif
    while (proc.state() != QProcess::NotRunning) {
        if (cancelFlag && cancelFlag->load()) {
            proc.kill();
            proc.waitForFinished(5000);
            drain(); // 被 kill 掉也有残留输出（崩溃栈、最后一段状态块）
            emitText("[信息] 已取消运行\n");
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
            if (requestGracefulExit(procId))
                emitText("已请求正常结束，等待 hashcat 保存进度...\n");
            else
                emitText("无法向 hashcat 发送 Ctrl+C，将直接结束\n");
            finishSent = true; // 只尝试一次，走超时兜底
            finishTimer.start();
        }
        if (finishSent && finishTimer.elapsed() > 20000) {
            // 优雅退出超时，强制结束
            proc.kill();
            proc.waitForFinished(5000);
            drain();
            emitText("[警告] 正常结束超时，已强制结束 hashcat\n");
            return 1;
        }
#endif
        proc.waitForReadyRead(200);
        // 按字节排空，**不**用 canReadLine()/readLine() 按换行分帧：
        // hashcat 构建字典缓存的进度点之间既没有 \r 也没有 \n（实测整段读盘期的
        // 进度全部粘成一条，只在阶段末尾跟一个 <CR><LF>）。QIODevice 的
        // canReadLine() 在缓冲区没有 \n 时返回 false 且不消费任何字节，于是整段
        // 读盘期一个字节都读不出来——日志与状态全程静默，直到该阶段结束才一次性
        // 吐出一条超长文本（十几秒~数分钟，看起来像卡死）。分行交给上层做。
        feed(proc.readAll());
    }
    // 正常退出：把管道里剩下的输出读干净并 flush（不 flush 的话最后一条记录会丢）
    drain();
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
        QString::fromStdWString(hashFile.wstring()),
    });
    proc.setWorkingDirectory(PathUtils::toQString(g_toolPath.parent_path()));
    // --show / --left 不编译内核，PoCL 负载设置对结果无影响；
    // 这里传默认配置只为让 ICD 注册（OCL_ICD_FILENAMES）照旧生效
    prepareChildEnvironment(proc, HashcatConfig{});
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
        QString::fromStdWString(hashFile.wstring()),
    });
    proc.setWorkingDirectory(PathUtils::toQString(g_toolPath.parent_path()));
    // 同 --show：不编译内核，传默认配置只为保留 ICD 注册
    prepareChildEnvironment(proc, HashcatConfig{});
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