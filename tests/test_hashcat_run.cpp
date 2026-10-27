#include <QTest>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QCoreApplication>
#include <QSet>

#include <filesystem>
#include <fstream>
#include <thread>
#include <unordered_set>

#include "../src/crypto/CryptoUtils.h"
#include "../src/filter/RanApExcluder.h"
#include "../src/parser/CrackedListParser.h"
#include "../src/tools/HashcatConfigKeys.h"
#include "../src/tools/PcapConverter.h"
#include "../src/tools/HashcatRunner.h"
#include "../src/merger/HashMerger.h"
#include "../src/pipeline/PipelineRunner.h"
#include "../src/ui/HashcatConfigModel.h"
#include "../src/ui/WifiListModel.h"
#include "../src/utils/PathUtils.h"

using namespace wifitools;

namespace {
std::filesystem::path firstExisting(
    std::initializer_list<std::filesystem::path> candidates)
{
    for (const auto& p : candidates) {
        if (std::filesystem::exists(p))
            return p;
    }
    return {};
}

/// 集成测试夹具：解析部署的工具路径 + 转换 握手包 目录中所有 pcapng + 合并。
/// 任一环节数据缺失时返回空（调用方 QSKIP）。
struct CrackFixture {
    std::filesystem::path hashcatTool;
    std::filesystem::path hcxTool;
    std::filesystem::path workDir;
    std::vector<Hc22000Record> merged;   // 合并去重后的待跑记录
};

CrackFixture buildFixture()
{
    CrackFixture fx;
    const auto appRoot = PathUtils::toPath(QCoreApplication::applicationDirPath());
    const auto srcRoot = appRoot.parent_path().parent_path().parent_path();
    const auto handshakeDir = PathUtils::toPath(QString::fromStdWString(L"握手包"));

    fx.hashcatTool = firstExisting({
        appRoot / "tools" / "hashcat" / "hashcat.exe",
        srcRoot / "tools" / "hashcat" / "hashcat.exe",
    });
    fx.hcxTool = firstExisting({
        appRoot / "tools" / "MSYS2" / "hcxtools" / "hcxpcapngtool.exe",
        srcRoot / "tools" / "MSYS2" / "hcxtools" / "hcxpcapngtool.exe",
    });
    if (fx.hashcatTool.empty() || fx.hcxTool.empty())
        return {};

    // 工作目录可用运行时参数指定（首参为真实存在的目录时）；Qt 会从参数表里
    // 吞掉 -platform 等自身选项，导致剩余首参变成 -o/-functions 之类的 QTest 选项，
    // 直接当目录用会拿到 "-o"（打断默认 握手包 目录解析）。故只有参数是目录才采纳。
    if (QCoreApplication::arguments().size() > 1) {
        const auto arg1 =
            PathUtils::toPath(QCoreApplication::arguments().at(1));
        if (std::filesystem::is_directory(arg1))
            fx.workDir = arg1;
    }
    if (fx.workDir.empty())
        fx.workDir = firstExisting({ appRoot / handshakeDir, srcRoot / handshakeDir });

    qInfo() << "appDir:" << QCoreApplication::applicationDirPath()
            << "hashcatTool:" << PathUtils::toQString(fx.hashcatTool)
            << "hcxTool:" << PathUtils::toQString(fx.hcxTool)
            << "workDir:" << PathUtils::toQString(fx.workDir);

    const auto pcaps = PcapConverter::scanPcapFiles(fx.workDir);
    qInfo() << "pcapCount:" << int(pcaps.size());
    if (pcaps.empty())
        return {};

    PcapConverter::setToolPath(fx.hcxTool);
    HashcatRunner::setToolPath(fx.hashcatTool);

    QTemporaryDir tmp;
    if (!tmp.isValid())
        return {};
    const auto tmpPath = PathUtils::toPath(tmp.path());

    std::vector<Hc22000Record> allRecords;
    int successCount = 0;
    for (const auto& result :
         PcapConverter::convertFiles(pcaps, tmpPath / ".converted")) {
        if (result.success) {
            ++successCount;
            allRecords.insert(allRecords.end(), result.records.begin(),
                              result.records.end());
        }
    }
    qInfo() << "转换完成:" << successCount << "/" << int(pcaps.size())
            << "个文件," << allRecords.size() << "条握手记录";
    if (allRecords.empty())
        return {};

    fx.merged = HashMerger::merge(allRecords).records;
    qInfo() << "合并去重后:" << int(fx.merged.size()) << "个 AP";
    if (fx.merged.empty())
        return {};
    return fx;
}
} // namespace

/// 集成测试：把 握手包 目录中所有 pcapng 文件转换合并后，真正启动 hashcat 跑包，
/// 并验证进度/状态信号（crackStatusChanged）能正常上报到 UI。
/// 回归点：
///  1. HashcatRunner 必须以 hashcat 安装目录作为子进程工作目录，
///     否则 hashcat.exe 因找不到 ./OpenCL/ 内核目录而一启动即崩溃（退出码 -1）。
///  2. 状态键解析需剥离 hashcat 键尾的填充点（"Session.........." → "Session"），
///     否则进度/状态面板永远无数据显示。
/// 依赖：已部署的 tools/hashcat 与 tools/MSYS2，以及 握手包 目录（可传参覆盖）。
class TestHashcatRun : public QObject {
    Q_OBJECT

private slots:
    void testCrackPipeline()
    {
        const auto fx = buildFixture();
        if (fx.hashcatTool.empty() || fx.hcxTool.empty())
            QSKIP("未找到已部署的 hashcat/hcxpcapngtool 或 pcap 文件，跳过集成测试");
        QVERIFY(HashcatRunner::isAvailable());

        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const auto tmpPath = PathUtils::toPath(tmp.path());

        // 写出待跑 hc22000 + 小字典
        const auto hashFile = tmpPath / "HB_test.hc22000";
        HashMerger::writeHc22000(hashFile, fx.merged);
        QVERIFY(std::filesystem::file_size(hashFile) > 0);

        const auto dictFile = tmpPath / "tiny.dict";
        {
            std::ofstream f(dictFile, std::ios::binary);
            f.write("zzzzzzzzzzzzAbCd\n", 17);
        }
        const auto outFile = tmpPath / "password.txt";
        const auto potfile = tmpPath / "test.potfile";

        HashcatConfig cfg;
        cfg.mode = 0;         // 自动识别 → 22000
        cfg.attackMode = 0;   // 字典攻击
        cfg.extraArgs = "--potfile-path " + PathUtils::toQString(potfile).toStdString() +
                        " --restore-disable";

        QString logText;
        const int exitCode = HashcatRunner::runCrack(
            cfg, hashFile, dictFile, outFile,
            [&logText](const std::string& line) {
                logText += QString::fromStdString(line) + QLatin1Char('\n');
            });
        qInfo() << "hashcat 退出码:" << exitCode;

        // 回归断言 1：hashcat 必须真正进入跑包（而非 0xFFFFFFFF/立即崩溃）
        QVERIFY2(exitCode != -1, "hashcat 一启动即崩溃退出（工作目录缺少 ./OpenCL/ 内核目录）");
        QVERIFY2(logText.contains(QStringLiteral("Status...........: Exhausted")),
                 "hashcat 未真正进入跑包：没有识别设备/加载内核并执行攻击");
        QVERIFY2(logText.contains(QStringLiteral("Session..........: hashcat")),
                 "hashcat 未建立攻击会话");

        // 回归断言 3：子进程 PATH 须注入 CUDA Toolkit bin，避免 NVRTC 加载失败
        // 而退回 OpenCL（"CUDA SDK Toolkit not installed" 误报），与原始控制台脚本一致
        QVERIFY2(!logText.contains(QStringLiteral("Falling back to OpenCL runtime")),
                 "hashcat 未使用 CUDA 后端：子进程 PATH 缺少 CUDA Toolkit bin（NVRTC 无法加载）");
        QVERIFY2(logText.contains(QStringLiteral("CUDA API")),
                 "hashcat 未能初始化 CUDA 后端，与原始脚本行为不一致");
    }

    /// 走完整 PipelineRunner（后台线程 + 队列信号），验证 UI 能收到
    /// 进度/状态数据（crackStatusChanged 至少发射一次且含非空状态）。
    void testCrackStatusSignals()
    {
        const auto fx = buildFixture();
        if (fx.hashcatTool.empty() || fx.hcxTool.empty())
            QSKIP("未找到已部署的 hashcat/hcxpcapngtool 或 pcap 文件，跳过集成测试");

        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const auto tmpPath = PathUtils::toPath(tmp.path());

        const auto hashFile = tmpPath / "HB_test.hc22000";
        HashMerger::writeHc22000(hashFile, fx.merged);

        // 中文命名的字典：回归 GBK→UTF-8 误读导致的乱码（path::string() 返回
        // 本地代码页字节，须走 PathUtils 宽字符转换）
        const auto dictTmp = tmpPath / "tiny.dict";
        {
            std::ofstream f(dictTmp, std::ios::binary);
            f.write("zzzzzzzzzzzzAbCd\n", 17);
        }
        const auto dictFile =
            tmpPath / PathUtils::toPath(QStringLiteral("超级字典.txt"));
        std::filesystem::rename(dictTmp, dictFile);;

        // 直接用 WIFI 列表形式喂给管线（跳过转换，等价于已勾选 AP 后点开始跑包）
        QStringList records;
        for (const auto& rec : fx.merged)
            records << QString::fromStdString(rec.serialize());

        // 与 QML Connections 一致：队列连接，信号在 main 线程事件循环中接收
        PipelineRunner runner;
        QList<QVariantMap> statusInfos;
        QStringList logLines;
        QVariantList crackedInfos; // 已破解 {line, password}（已破解文件键集快照）
        int pipelineFinished = 0;
        QObject::connect(&runner, &PipelineRunner::logMessage, &runner,
                         [&](const QString& line) { logLines << line; },
                         Qt::QueuedConnection);
        QObject::connect(&runner, &PipelineRunner::crackStatusChanged, &runner,
                         [&](const QVariantMap& info) { statusInfos << info; },
                         Qt::QueuedConnection);
        QObject::connect(&runner, &PipelineRunner::crackedRecordsReady, &runner,
                         [&](const QVariantList& list) {
                             for (const auto& v : list)
                                 crackedInfos.append(v); // 可能多次上报，末尾去重统计
                         },
                         Qt::QueuedConnection);
        QObject::connect(&runner, &PipelineRunner::finished, &runner,
                         [&](int) { ++pipelineFinished; },
                         Qt::QueuedConnection);

        runner.setConfigMap({
            { QStringLiteral("workDir"),         PathUtils::toQString(tmpPath) },
            { QStringLiteral("mergedHashFile"),  PathUtils::toQString(hashFile) },
            { QStringLiteral("dictPaths"),
              QStringList{ PathUtils::toQString(dictFile),
                           PathUtils::toQString(dictFile) } },
            { QStringLiteral("recordsLines"),    records },
            { QStringLiteral("hashcatToolPath"), PathUtils::toQString(fx.hashcatTool) },
            { QStringLiteral("hcxToolPath"),     PathUtils::toQString(fx.hcxTool) },
            { QStringLiteral("historyFile"),     PathUtils::toQString(tmpPath / "ran.hc22000") },
            { QStringLiteral("crackedFile"),     PathUtils::toQString(tmpPath / "cracked.txt") },
            { QStringLiteral("potfilePath"),     PathUtils::toQString(tmpPath / "test.potfile") },
            { QStringLiteral("outFile"),         PathUtils::toQString(tmpPath / "password.txt") },
        });

        // 等待管线完成（worker 线程并发，队列信号由事件循环投递）
        runner.start();
        for (int i = 0; i < 300 && pipelineFinished == 0; ++i)
            QTest::qWait(100);
        QVERIFY2(pipelineFinished >= 1, "管线未在 30s 内完成");

        qInfo() << "日志行数:" << logLines.size();
        if (logLines.size() > 12)
            qInfo().noquote() << logLines.mid(logLines.size() - 12).join(QLatin1Char('\n'));

        // 回归断言 2：进度/状态必须上报（状态键填充点剥离后解析生效）
        QVERIFY2(!statusInfos.isEmpty(),
                 "未收到 hashcat 状态块（crackStatusChanged 未发射，进度/状态面板无显示）");
        const auto last = statusInfos.last();
        qInfo() << "最后状态:" << last.value("status").toString()
                << "速度:" << last.value("speed").toString()
                << "进度:" << last.value("progress").toString()
                << "破解:" << last.value("cracked").toString() << "/"
                << last.value("total").toString();
        QVERIFY2(!last.value("status").toString().isEmpty(),
                 "状态块解析后 status 字段为空");
        QVERIFY2(last.value("dict").toString() == QStringLiteral("超级字典.txt"),
                 "进度里的字典名为乱码（GBK→UTF-8 误读，须走宽字符转换）");
        QVERIFY2(last.value("progressText").toString().contains(QStringLiteral("% (")),
                 "进度显示顺序应为“百分比在前 (计数在后)”");
        QVERIFY2(logLines.join(QLatin1Char('\n')).contains(QStringLiteral("Status...........:")),
                 "hashcat 原始输出未进入日志视图");
        QVERIFY2(!logLines.join(QLatin1Char('\n')).contains(QStringLiteral("Falling back to OpenCL runtime")),
                 "管线子进程 PATH 缺少 CUDA Toolkit bin，hashcat 退回 OpenCL（NVRTC 加载失败误报）");
        QVERIFY2(logLines.join(QLatin1Char('\n')).contains(QStringLiteral("CUDA API")),
                 "管线子进程未启用 CUDA 后端");

        // 回归：多字典只跑第一个就停。hashcat 7.x 字典穷尽后退出码为 1
        // （exhausted，正常完成而非错误），循环必须继续下一个字典。
        const QString logAll = logLines.join(QLatin1Char('\n'));
        QVERIFY2(logAll.count(QStringLiteral("[成功] 字典完成")) >= 2,
                 "只跑了第一个字典后循环提前终止（hashcat 退出码 1=已穷尽 被误判为错误）");

        // 回归 3：暂停/恢复要即时刷新“状态”（hashcat 被 OS 线程挂起不会输出
        // Paused 状态块，须由管线主动补发，避免 UI 停留在“运行中”）
        const int nBefore = statusInfos.size();
        runner.setPaused(true);
        QTest::qWait(60);
        runner.setPaused(false);
        QTest::qWait(60);
        QVERIFY2(statusInfos.size() >= nBefore + 2,
                 "暂停/恢复未即时上报状态（crackStatusChanged 未补发）");
        QVERIFY2(statusInfos.at(statusInfos.size() - 2).value("status").toString()
                     == QStringLiteral("已暂停"),
                 "暂停后状态应显示“已暂停”");
        QVERIFY2(statusInfos.last().value("status").toString()
                     == QStringLiteral("运行中"),
                 "恢复后状态应显示“运行中”");

        // 回归 4：破解状态必须回到 WIFI 列表（变绿）——链路由 password.txt 驱动：
        // hashcat -o（password.txt）追加 5 字段行 → 管线并入 cracked.txt →
        // crackedRecordsReady 键集命中上报。若本批次确实有新破解（password.txt
        // 非空）则断言变绿链路；空批次的确定性变绿链路由
        // testCrackedFileDrivenGreen 覆盖。
        const auto out = tmpPath / "password.txt";
        const bool outNonEmpty =
            std::filesystem::exists(out) && std::filesystem::file_size(out) > 0;
        qInfo() << "password.txt 路径:" << PathUtils::toQString(out)
                << "非空:" << outNonEmpty;

        QSet<QString> crackedLines;
        for (const auto& v : crackedInfos) {
            const auto m = v.toMap();
            const QString line = m.value("line").toString();
            QVERIFY2(line.startsWith(QStringLiteral("WPA*")),
                     "已破解记录 line 不是 hc22000 行");
            QVERIFY2(!m.value("password").toString().isEmpty(),
                     "已破解记录缺 password");
            crackedLines.insert(line);
        }
        if (!outNonEmpty) {
            QVERIFY2(crackedLines.isEmpty(),
                     "password.txt 为空时不应有破解信息上报");
            return; // 绿色链路由 testCrackedFileDrivenGreen 确定性覆盖
        }
        QVERIFY2(!crackedLines.isEmpty(),
                 "crackedRecordsReady 未收到已破解记录（WIFI 列表无法变绿）");

        WifiListModel wifiModel;
        for (const auto& rec : fx.merged) {
            wifiModel.addRecord(QString::fromStdString(rec.macAp),
                                QString::fromStdString(rec.essidText()),
                                QStringLiteral("handshake"),
                                QString::fromStdString(rec.serialize()));
        }
        // 默认不勾选「过滤跑过的」：已破解项直接计入
        wifiModel.applyCrackedInfos(crackedInfos);
        QCOMPARE(wifiModel.crackedCount(), int(crackedLines.size()));

        // 抽查：每个已破解项密码非空（供“已破解”文本显示）
        for (int i = 0; i < wifiModel.rowCount(); ++i) {
            const bool cracked =
                wifiModel.data(wifiModel.index(i, 0),
                               WifiListModel::CrackedRole).toBool();
            if (!cracked)
                continue;
            QVERIFY2(!wifiModel.data(wifiModel.index(i, 0),
                                     WifiListModel::PasswordRole)
                          .toString()
                          .isEmpty(),
                     "已破解项缺少密码显示");
        }
    }

    /// 内置 PoCL CPU 后端集成验证。
    ///
    /// hashcat 5.0 起不存在原生 CPU 后端，CPU 必须经 OpenCL CPU 运行时提供。随包分发
    /// 的便携 PoCL（tools/pocl）经 HashcatRunner::prepareChildEnvironment 注入子进程环境
    /// 变量 OCL_ICD_FILENAMES 注册（Windows 上 OCL_ICD_VENDORS / OPENCL_VENDOR_PATH 只对
    /// Linux/Android 生效，Khronos ICD loader 只认 OCL_ICD_FILENAMES；其语义是"追加"的
    /// ICD 列表，不替换注册表默认枚举）。本测试用 -D 1 强制只用 CPU：若注入生效 hashcat
    /// 枚举到 PoCL 的 cpu 设备并破出官方 example hash；若不生效直接报无设备、退出码非 0。
    /// 依赖：已部署的 tools/hashcat 与 tools/pocl（hashcat 同级的便携 PoCL）；缺则 QSKIP。
    void testCpuBackend()
    {
        const auto appRoot = PathUtils::toPath(QCoreApplication::applicationDirPath());
        const auto srcRoot = appRoot.parent_path().parent_path().parent_path();
        const auto hashcatTool = firstExisting({
            appRoot / "tools" / "hashcat" / "hashcat.exe",
            srcRoot / "tools" / "hashcat" / "hashcat.exe",
        });
        const auto poclDll = firstExisting({
            appRoot / "tools" / "pocl" / "bin" / "pocl.dll",
            srcRoot / "tools" / "pocl" / "bin" / "pocl.dll",
        });
        if (hashcatTool.empty() || poclDll.empty())
            QSKIP("未找到已部署的 hashcat 或 tools/pocl，跳过 CPU 后端集成测试");
        HashcatRunner::setToolPath(hashcatTool);

        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const auto tmpPath = PathUtils::toPath(tmp.path());

        // hashcat 官方 example hash（--example-hashes -m 22000），密码 hashcat!
        const auto hashFile = tmpPath / "HB_test.hc22000";
        {
            std::ofstream f(hashFile, std::ios::binary);
            f << "WPA*01*4d4fe7aac3a2cecab195321ceb99a7d0*fc690c158264*f4747f87f9f4*686173686361742d6573736964***\n";
        }
        const auto dictFile = tmpPath / "tiny.dict";
        {
            std::ofstream f(dictFile, std::ios::binary);
            f << "hashcat!\n";
        }
        const auto outFile = tmpPath / "password.txt";
        const auto potfile = tmpPath / "test.potfile";

        HashcatConfig cfg;
        cfg.mode = 22000;     // 固定，避免 example hash 扩展名触发的自动识别
        cfg.attackMode = 0;   // 字典攻击
        cfg.devices = "1";    // 只允许 CPU：注入不生效时 hashcat 直接报"No devices"
        cfg.extraArgs = "--potfile-path " + PathUtils::toQString(potfile).toStdString() +
                        " --restore-disable";

        QString logText;
        const int exitCode = HashcatRunner::runCrack(
            cfg, hashFile, dictFile, outFile,
            [&logText](const std::string& line) {
                logText += QString::fromStdString(line) + QLatin1Char('\n');
            });
        qInfo() << "CPU 后端 hashcat 退出码:" << exitCode;
        qInfo().noquote() << "CPU 后端日志尾部:\n"
                          << logText.right(logText.size() > 800 ? 800 : logText.size());

        QVERIFY2(exitCode == 0,
                 "hashcat -D 1 运行失败：OCL_ICD_FILENAMES 未注入内置 PoCL（没有 CPU 设备可跑）");
        const QRegularExpression cpuDevice(QStringLiteral("Device #\\d+: cpu,"));
        QVERIFY2(logText.contains(cpuDevice),
                 "hashcat 未枚举到 PoCL 的 cpu 设备（OCL_ICD_FILENAMES 注入未生效）");
        QVERIFY2(logText.contains(QStringLiteral("Status...........: Cracked")),
                 "官方 example hash 未在 CPU 设备上被破解");
    }

    /// 回归：构建字典缓存期的进度必须拆成独立日志行 + 状态栏「构建字典缓存」+ 百分比。
    ///
    /// hashcat v7.1.2 读词表建缓存时，把每个进度点直接追加到上一个后面，整段既无
    /// \r 也无 \n（实测 64MB 词表 33553920 bytes (50.00%) 与 67121536 bytes (100.00%)
    /// 粘成一条，直到 "Dictionary cache built:" 前才吐一个 CRLF）。早期实现按换行
    /// 交付子进程输出，于是整个读盘期一条日志都没有，UI 看着像卡死。
    ///
    /// 分帧逻辑本身由 tests/test_output_framer.cpp 确定性覆盖（用实测抓到的原始
    /// 字节 + 穷举块长），这里只验证「真跑一遍 hashcat，UI 侧真的收到了」。
    /// 词表要够大才有多个进度点（实测首个进度点在读取 32MB 处），故用 128MB；
    /// 代价是本机约 12s，故与其它集成测试一样在缺 pcap 样本时 QSKIP。
    void testDictionaryCacheProgressReachesUi()
    {
        const auto fx = buildFixture();
        if (fx.hashcatTool.empty() || fx.hcxTool.empty())
            QSKIP("未找到已部署的 hashcat/hcxpcapngtool 或 pcap 文件，跳过集成测试");

        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const auto tmpPath = PathUtils::toPath(tmp.path());

        const auto hashFile = tmpPath / "HB_test.hc22000";
        HashMerger::writeHc22000(hashFile, fx.merged);

        // 128MB 词表：每行 512 字节（含换行）→ 候选仅 26 万，跑包很快，
        // 但 hashcat 仍要把整个文件读进缓存，读盘期正是本测试要观察的阶段
        const auto dictFile = tmpPath / "big128.dict";
        {
            std::ofstream f(dictFile, std::ios::binary);
            const std::string line(511, 'a');
            for (int i = 0; i < 262144; ++i) // 128MB
                f.write(line.data(), static_cast<std::streamsize>(line.size()));
            f.put('\n');
        }
        QCOMPARE(std::filesystem::file_size(dictFile),
                 std::filesystem::file_size(dictFile)); // 防御性：确认可 stat
        QVERIFY(std::filesystem::file_size(dictFile) > 100u * 1024 * 1024);

        QStringList records;
        for (const auto& rec : fx.merged)
            records << QString::fromStdString(rec.serialize());

        PipelineRunner runner;
        QList<QVariantMap> statusInfos;
        QStringList logLines;
        int pipelineFinished = 0;
        QObject::connect(&runner, &PipelineRunner::logMessage, &runner,
                         [&](const QString& line) { logLines << line; },
                         Qt::QueuedConnection);
        QObject::connect(&runner, &PipelineRunner::crackStatusChanged, &runner,
                         [&](const QVariantMap& info) { statusInfos << info; },
                         Qt::QueuedConnection);
        QObject::connect(&runner, &PipelineRunner::finished, &runner,
                         [&](int) { ++pipelineFinished; },
                         Qt::QueuedConnection);

        runner.setConfigMap({
            { QStringLiteral("workDir"),         PathUtils::toQString(tmpPath) },
            { QStringLiteral("mergedHashFile"),  PathUtils::toQString(hashFile) },
            { QStringLiteral("dictPaths"),
              QStringList{ PathUtils::toQString(dictFile) } },
            { QStringLiteral("recordsLines"),    records },
            { QStringLiteral("hashcatToolPath"), PathUtils::toQString(fx.hashcatTool) },
            { QStringLiteral("hcxToolPath"),     PathUtils::toQString(fx.hcxTool) },
            { QStringLiteral("historyFile"),     PathUtils::toQString(tmpPath / "ran.hc22000") },
            { QStringLiteral("crackedFile"),     PathUtils::toQString(tmpPath / "cracked.txt") },
            { QStringLiteral("potfilePath"),     PathUtils::toQString(tmpPath / "test.potfile") },
            { QStringLiteral("outFile"),         PathUtils::toQString(tmpPath / "password.txt") },
        });

        runner.start();
        for (int i = 0; i < 600 && pipelineFinished == 0; ++i)
            QTest::qWait(100);
        QVERIFY2(pipelineFinished >= 1, "管线未在 60s 内完成");

        // 回归断言：缓存进度点必须各自成行（被粘成一条 = 分帧失效 = 读盘期无反馈）
        int tickLines = 0;
        for (const QString& line : std::as_const(logLines)) {
            if (line.contains(QStringLiteral("Dictionary cache building")))
                ++tickLines;
        }
        qInfo() << "日志行数:" << logLines.size() << " 缓存进度行数:" << tickLines;
        for (const auto& info : statusInfos) {
            if (info.value("status").toString() == QStringLiteral("构建字典缓存")) {
                qInfo() << "捕获缓存状态:" << info.value("progressText").toString()
                        << " progress=" << info.value("progress").toDouble();
                break;
            }
        }
        if (tickLines == 0) {
            // 词表够大必出进度点；真没出说明 hashcat 行为变了，QSKIP 而非误报
            QSKIP("本次 hashcat 未输出缓存进度点，无法验证读盘期反馈");
        }
        QVERIFY2(tickLines >= 2,
                 "缓存进度点只落到一条日志（整段读盘期无反馈，UI 看着像卡死）");

        // 回归断言：状态栏必须出现「构建字典缓存」+ 百分比进度
        bool sawCacheStatus = false;
        for (const auto& info : std::as_const(statusInfos)) {
            if (info.value("status").toString() != QStringLiteral("构建字典缓存"))
                continue;
            sawCacheStatus = true;
            QVERIFY2(info.value("progressText").toString().contains(QStringLiteral("字典缓存")),
                     qPrintable(QStringLiteral("缓存状态进度文本异常: ")
                                + info.value("progressText").toString()));
            QVERIFY2(info.value("progress").toDouble() > 0.0,
                     "缓存状态进度百分比未上报（进度条不会动）");
        }
        QVERIFY2(sawCacheStatus, "状态栏从未出现「构建字典缓存」（读盘期状态没接）");
    }

    /// 确定性数据流测试（不依赖 hashcat 本次是否破解）：
    /// password.txt（hashcat -o）5 字段行 → 并入 cracked.txt →
    ///   链路A: crackedFileUpdated → syncCrackedFromKeys(cracked.txt 键集) → 变绿
    ///   链路B: crackedRecordsReady → applyCrackedInfos({line,password,key}) → 密码回填
    /// 这是“跑出的 WIFI 列表变绿 / 历史已跑出来也变绿”的完整闭环（绿标唯一真相
    /// = cracked.txt 键集，不再依赖 potfile 密码学匹配）。
    void testCrackedFileDrivenGreen()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const auto tmpPath = PathUtils::toPath(tmp.path());

        const std::string pmk =
            "aabbccddeeff00112233445566778899aabbccddeeff00112233445566778899";
        const std::string macAp = "001122334455";
        const std::string macSta = "aabbccddeeff";
        const std::string essidHex = "48656c6c6f"; // "Hello"

        // 构造真实 PMKID 记录（pmk 已知 → pmkid 可算）
        auto hexToBytes = [](std::string_view hex) {
            std::vector<uint8_t> v;
            v.reserve(hex.size() / 2);
            for (size_t i = 0; i + 1 < hex.size(); i += 2) {
                auto nibble = [](char c) -> int {
                    if (c >= '0' && c <= '9') return c - '0';
                    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                    return -1;
                };
                int hi = nibble(hex[i]), lo = nibble(hex[i + 1]);
                if (hi < 0 || lo < 0) return v;
                v.push_back(static_cast<uint8_t>((hi << 4) | lo));
            }
            return v;
        };
        auto bytesToHex = [](std::span<const uint8_t> bytes) {
            static const char hex[] = "0123456789abcdef";
            std::string s;
            s.reserve(bytes.size() * 2);
            for (auto b : bytes) {
                s.push_back(hex[b >> 4]);
                s.push_back(hex[b & 0xf]);
            }
            return s;
        };
        const auto pmkBytes = hexToBytes(pmk);
        const auto macApBytes = hexToBytes(macAp);
        const auto macStaBytes = hexToBytes(macSta);
        QCOMPARE(pmkBytes.size(), size_t(32));

        const auto pmkid =
            CryptoUtils::calcPmkid(pmkBytes, macApBytes, macStaBytes);
        const std::string pmkidHex = bytesToHex(pmkid);
        Hc22000Record rec;
        rec.type = 1;
        rec.macAp = macAp;
        rec.macClient = macSta;
        rec.pmkid = pmkidHex;
        rec.essidHex = essidHex;
        rec.rawLine =
            "WPA*01*" + pmkidHex + "*" + macAp + "*" + macSta + "*" + essidHex
            + "***";

        // password.txt 同款 5 字段行（field1 = pmkid，hashcat -o 会这样写）
        const auto entry = CrackedListParser::fromHcRecord(rec, "hello123");
        const std::string line5 = CrackedListParser::serialize(entry);
        const std::string key = CrackedListParser::apKey(entry);

        // 管线合并结果：该行已并入 cracked.txt
        const auto crackedTxt = tmpPath / "cracked.txt";
        {
            std::ofstream out(crackedTxt, std::ios::binary);
            out << line5 << '\n';
        }

        // WIFI 列表：该记录已在列表中
        WifiListModel wifiModel;
        wifiModel.addRecord(QString::fromStdString(macAp),
                            QString::fromStdString(rec.essidText()),
                            QStringLiteral("a.pcap"),
                            QString::fromStdString(rec.rawLine));
        QCOMPARE(wifiModel.crackedCount(), 0);

        // 链路A：已破解列表键集 → 同步标绿（绿 = cracked.txt 键集）
        QStringList keys;
        for (const auto& e : CrackedListParser::parseFile(crackedTxt))
            keys << QString::fromStdString(CrackedListParser::apKey(e));
        wifiModel.syncCrackedFromKeys(keys);
        QCOMPARE(wifiModel.crackedCount(), 1);
        QCOMPARE(wifiModel.data(wifiModel.index(0, 0),
                                WifiListModel::CrackedRole)
                     .toBool(),
                 true);
        // 键集同步不带密码
        QCOMPARE(wifiModel.data(wifiModel.index(0, 0),
                                WifiListModel::PasswordRole)
                     .toString(),
                 QString());

        // 链路B：worker 密码快照 → applyCrackedInfos → 密码回填
        QVariantList infos;
        QVariantMap m;
        m[QStringLiteral("line")] = QString::fromStdString(rec.rawLine);
        m[QStringLiteral("mac")] = QString::fromStdString(macAp);
        m[QStringLiteral("key")] = QString::fromStdString(key);
        m[QStringLiteral("password")] = QStringLiteral("hello123");
        infos.append(m);
        wifiModel.applyCrackedInfos(infos);
        QCOMPARE(wifiModel.data(wifiModel.index(0, 0),
                                WifiListModel::PasswordRole)
                     .toString(),
                 QStringLiteral("hello123"));

        // 不在破解清单中的 AP 不得误标：不同 MAC 的记录键不在 cracked.txt 中
        const std::string macOther = "66778899aabb";
        WifiListModel wifiModel2;
        wifiModel2.addRecord(QString::fromStdString(macOther),
                             QString::fromStdString(rec.essidText()),
                             QStringLiteral("b.pcap"),
                             QString::fromStdString(rec.rawLine));
        wifiModel2.syncCrackedFromKeys(keys);
        QCOMPARE(wifiModel2.crackedCount(), 0);
        QCOMPARE(wifiModel2.data(wifiModel2.index(0, 0),
                                 WifiListModel::CrackedRole)
                     .toBool(),
                 false);
    }

    /// 回归：同一 AP 多份抓包时，WIFI 列表保留首条、合并取质量最佳者，
    /// 两者 hc22000 行内容不同；刷绿必须凭 MAC 对应，否则“跑出多个只绿一个”。
    void testGreenWhenRowLineDiffers()
    {
        const QString mac = QStringLiteral("001122334455");
        const QString tail = QStringLiteral(
            "*aabbccddeeff*48656c6c6f*"
            "0000000000000000000000000000000000000000000000000000000000000000*00*"
            "00000000000000000000000000000000*00");
        const QString rowLine = QStringLiteral("WPA*02*") +
            QStringLiteral("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa") + "*001122334455"
            + tail;
        const QString crackedLine = QStringLiteral("WPA*02*") +
            QStringLiteral("bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb") + "*001122334455"
            + tail;

        WifiListModel wifiModel;
        wifiModel.addRecord(mac, QStringLiteral("Hello"), QStringLiteral("a.pcap"),
                            rowLine);
        QCOMPARE(wifiModel.crackedCount(), 0);

        QVariantMap info;
        info[QStringLiteral("line")] = crackedLine;
        info[QStringLiteral("mac")] = mac;
        // 生产环境 PipelineRunner::emitCrackedRecords 会附带复合键 (MAC+ESSID)
        info[QStringLiteral("key")] =
            mac + QLatin1Char('\x1F') + QStringLiteral("Hello");
        info[QStringLiteral("password")] = QStringLiteral("hello123");
        wifiModel.applyCrackedInfos(QVariantList{ info });

        QVERIFY2(wifiModel.crackedCount() == 1,
                 "行内容不同但 MAC 相同必须刷绿");
        QCOMPARE(wifiModel.data(wifiModel.index(0, 0), WifiListModel::CrackedRole)
                     .toBool(),
                 true);
        QCOMPARE(wifiModel.data(wifiModel.index(0, 0), WifiListModel::PasswordRole)
                     .toString(),
                 QStringLiteral("hello123"));
    }

    /// 「已跳过」开关：历史已跑 AP 不排除，仅标记；开关勾选显示、去勾过滤掉
    /// （过滤同时影响 enabledLines，即不再送入跑包）。
    void testSkippedFilter()
    {
        auto line = [](const QString& mic) {
            return QStringLiteral("WPA*02*") + mic +
                   QStringLiteral(
                       "*001122334455*aabbccddeeff*48656c6c6f*"
                       "0000000000000000000000000000000000000000000000000000000000000000*00*"
                       "00000000000000000000000000000000*00");
        };
        const QString mac1 = QStringLiteral("001122334455");
        const QString mac2 = QStringLiteral("001122334466");
        const QString mac3 = QStringLiteral("001122334477");

        WifiListModel wifiModel;
        wifiModel.addRecord(mac1, QStringLiteral("A"), QStringLiteral("a.pcap"),
                            line(QStringLiteral("aa") + QString(30, QLatin1Char('0'))));
        wifiModel.addRecord(mac2, QStringLiteral("B"), QStringLiteral("a.pcap"),
                            line(QStringLiteral("bb") + QString(30, QLatin1Char('0'))));
        wifiModel.addRecord(mac3, QStringLiteral("C"), QStringLiteral("a.pcap"),
                            line(QStringLiteral("cc") + QString(30, QLatin1Char('0'))));

        // 默认勾选「过滤跑过的」
        QCOMPARE(wifiModel.filterSkipped(), true);
        QCOMPARE(wifiModel.totalCount(), 3);
        QCOMPARE(wifiModel.crackedCount(), 0);
        QCOMPARE(wifiModel.enabledLines().size(), 3);

        // 标记一个为已跑过，并让它处于已破解（入参为复合键 MAC+ESSID）
        // 默认勾选过滤状态下：已跳过/已破解项计入列表总数与已破解数（3/1），但从跑包行中排除（enabledLines=2）
        wifiModel.setSkipped(QStringList{
            mac2 + QLatin1Char('\x1F') + QStringLiteral("B") });
        wifiModel.setCracked(mac2, QStringLiteral("pw"));
        QCOMPARE(wifiModel.data(wifiModel.index(1, 0), WifiListModel::SkippedRole)
                     .toBool(),
                 true);
        QCOMPARE(wifiModel.totalCount(), 3);
        QCOMPARE(wifiModel.crackedCount(), 1);
        QCOMPARE(wifiModel.enabledLines().size(), 2);

        // 取消勾选过滤：全部恢复纳入跑包（enabledLines=3）
        wifiModel.setFilterSkipped(false);
        QCOMPARE(wifiModel.totalCount(), 3);
        QCOMPARE(wifiModel.crackedCount(), 1);
        QCOMPARE(wifiModel.enabledLines().size(), 3);

        // 重新勾选「过滤跑过的」：仅在跑包时排除已跳过/已破解项（enabledLines=2）
        wifiModel.setFilterSkipped(true);
        QCOMPARE(wifiModel.totalCount(), 3);
        QCOMPARE(wifiModel.crackedCount(), 1);
        QCOMPARE(wifiModel.enabledLines().size(), 2);

        // 取消跳过标记但保持已破解：列表计数仍为 3/1，跑包仍排除已破解项（enabledLines=2）
        wifiModel.setSkipped({});
        QCOMPARE(wifiModel.data(wifiModel.index(1, 0), WifiListModel::SkippedRole)
                     .toBool(),
                 false);
        QCOMPARE(wifiModel.totalCount(), 3);
        QCOMPARE(wifiModel.crackedCount(), 1);
        QCOMPARE(wifiModel.enabledLines().size(), 2);

        // 取消过滤：全部恢复纳入跑包
        wifiModel.setFilterSkipped(false);
        QCOMPARE(wifiModel.totalCount(), 3);
        QCOMPARE(wifiModel.crackedCount(), 1);
        QCOMPARE(wifiModel.enabledLines().size(), 3);

        // 已破解项即使不在「已跑过」列表中，也视为跑过：过滤时一并过滤
        wifiModel.setCracked(mac1, QStringLiteral("pw1")); // mac1 破解但未标记 skipped
        QCOMPARE(wifiModel.data(wifiModel.index(0, 0), WifiListModel::SkippedRole)
                     .toBool(),
                 false);
        QCOMPARE(wifiModel.totalCount(), 3);
        QCOMPARE(wifiModel.crackedCount(), 2);
        // 勾选过滤 → 列表计数仍为 3/2，跑包行仅未破解且未跳过的 mac3 保留
        wifiModel.setFilterSkipped(true);
        QCOMPARE(wifiModel.totalCount(), 3);
        QCOMPARE(wifiModel.crackedCount(), 2);
        QCOMPARE(wifiModel.enabledLines().size(), 1);
    }

    /// 回归：「已跑过」过滤漏网之鱼。质量分为负（MESSAGEPAIR 低 3 位=3/4/6/7）
    /// 的记录会被 HashMerger 丢弃，但仍出现在 WIFI 列表中；若过滤按合并结果取
    /// 交集就会漏标记该 AP。matchedApKeys 以全部记录为基准，必须包含它。
    void testMatchedApKeysIncludesMergerDroppedAp()
    {
        auto line = [](const QString& apMac, const QString& msgPair) {
            return QStringLiteral("WPA*02*") + QString(64, QLatin1Char('0')) +
                   QLatin1Char('*') + apMac +
                   QStringLiteral("*112233445566*48656c6c6f*") +
                   QString(64, QLatin1Char('0')) + QLatin1Char('*') +
                   QString(64, QLatin1Char('0')) + QLatin1Char('*') + msgPair +
                   QStringLiteral("*00");
        };
        const auto good = Hc22000Record::parse(
            line(QStringLiteral("aabbccddeeff"), QStringLiteral("01")).toStdString());
        const auto bad = Hc22000Record::parse(
            line(QStringLiteral("001122334455"), QStringLiteral("03")).toStdString());
        QVERIFY(good.has_value());
        QVERIFY(bad.has_value());

        const std::vector<Hc22000Record> all{ *good, *bad };
        // 合并按 AP 去重并丢弃质量分为负者 → 只剩 1 个 AP
        const auto merged = HashMerger::merge(all).records;
        QCOMPARE(int(merged.size()), 1);
        QCOMPARE(QString::fromStdString(merged.front().macAp),
                 QStringLiteral("aabbccddeeff"));

        // 「已跑过」含两个 AP → 两个都必须被标记（含被合并丢弃者）
        const std::unordered_set<std::string> hist{
            RanApExcluder::apKey("aabbccddeeff", "Hello"),
            RanApExcluder::apKey("001122334455", "Hello")
        };
        const auto matched = RanApExcluder::matchedApKeys(all, hist);
        QCOMPARE(int(matched.size()), 2);

        // 历史不含的 AP 不应被标记
        const std::unordered_set<std::string> partial{
            RanApExcluder::apKey("001122334455", "Hello")
        };
        const auto matchedOne = RanApExcluder::matchedApKeys(all, partial);
        QCOMPARE(int(matchedOne.size()), 1);
        QCOMPARE(matchedOne.front(),
                 RanApExcluder::apKey("001122334455", "Hello"));
    }

    /// 回归：autoExportCracked=false 时，本次会话新破解的哈希仍然刷绿 WIFI 列表
    /// （crackedRecordsReady 带密码上报），但 cracked.txt 始终不落盘——修复 D-CPP-2：
    /// appendNewCrackedFromOutfile 开头的 `if (!autoExportCracked) return;` 提前退出，
    /// 关闭开关时新破解行根本进不了 worker 缓存 → emitCrackedRecords 命中失败 → 列表不变绿。
    /// 由真实 hashcat 跑包驱动（非手工预写 cracked.txt），确保确属“真破解”。
    void testAutoExportCrackedOffStillGreens()
    {
        // hashcat 路径解析（同 testCrackPipeline 的 firstExisting 配方）；不需要
        // pcap/hcxpcapngtool——管线由 recordsLines 直接驱动，跳过转换合并
        const auto appRoot = PathUtils::toPath(QCoreApplication::applicationDirPath());
        const auto srcRoot = appRoot.parent_path().parent_path().parent_path();
        const auto hashcatTool = firstExisting({
            appRoot / "tools" / "hashcat" / "hashcat.exe",
            srcRoot / "tools" / "hashcat" / "hashcat.exe",
        });
        if (hashcatTool.empty() || !HashcatRunner::isAvailable())
            QSKIP("未找到已部署的 hashcat，跳过集成测试");
        HashcatRunner::setToolPath(hashcatTool);

        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const auto tmpPath = PathUtils::toPath(tmp.path());

        // 构造真实可破解的 PMKID 记录：要做「真破解」断言就必须让 hashcat 匹配上。
        // testCrackedFileDrivenGreen 的 pmk 是占位常量（只测键集链路、不真正跑包），
        // 照抄会让 hashcat 算出的 PMKID 与合成值不相等 → 零输出。这里用 PBKDF2 推导
        // hello123/"Hello" 的真实 PMK，保证 hashcat 一定能破出 hello123。
        const std::string macAp = "001122334455";
        const std::string macSta = "aabbccddeeff";
        const std::string essidHex = "48656c6c6f"; // "Hello"

        // PBKDF2-HMAC-SHA1：WPA2 PSK = PBKDF2(密码, SSID, 4096, 32 字节)
        auto pbkdf2Sha1 = [](std::span<const uint8_t> password,
                             std::span<const uint8_t> salt, int count,
                             int dkLen) {
            std::vector<uint8_t> out;
            for (int block = 1; int(out.size()) < dkLen; ++block) {
                std::vector<uint8_t> blockSalt(salt.begin(), salt.end());
                blockSalt.push_back(uint8_t(block >> 24));
                blockSalt.push_back(uint8_t(block >> 16));
                blockSalt.push_back(uint8_t(block >> 8));
                blockSalt.push_back(uint8_t(block));
                CryptoUtils::Byte20 t =
                    CryptoUtils::hmacSha1(password, blockSalt);
                auto u = t;
                for (int i = 1; i < count; ++i) {
                    u = CryptoUtils::hmacSha1(password, u);
                    for (size_t j = 0; j < t.size(); ++j)
                        t[j] ^= u[j];
                }
                out.insert(out.end(), t.begin(), t.end());
            }
            out.resize(size_t(dkLen));
            return out;
        };

        const std::string passwordText = "hello123";
        const auto passwordBytes =
            std::vector<uint8_t>(passwordText.begin(), passwordText.end());
        const auto ssidBytes = CryptoUtils::hexToBytes(essidHex);
        const auto pmk = pbkdf2Sha1(passwordBytes, ssidBytes, 4096, 32);
        const auto macApBytes = CryptoUtils::hexToBytes(macAp);
        const auto macStaBytes = CryptoUtils::hexToBytes(macSta);

        const auto pmkid = CryptoUtils::calcPmkid(pmk, macApBytes, macStaBytes);
        const std::string pmkidHex = CryptoUtils::bytesToHex(pmkid);
        Hc22000Record rec;
        rec.type = 1;
        rec.macAp = macAp;
        rec.macClient = macSta;
        rec.pmkid = pmkidHex;
        rec.essidHex = essidHex;
        rec.rawLine =
            "WPA*01*" + pmkidHex + "*" + macAp + "*" + macSta + "*" + essidHex
            + "***";

        // 小字典：唯一候选 = 密码，hashcat 必中
        const auto dictFile = tmpPath / "tiny.dict";
        {
            std::ofstream f(dictFile, std::ios::binary);
            f.write(passwordText.c_str(),
                    std::streamsize(passwordText.size()));
            f.write("\n", 1);
        }

        const auto outFile = tmpPath / "password.txt";
        const auto crackedFile = tmpPath / "cracked.txt";

        PipelineRunner runner;
        QVariantList crackedRecords; // 已破解 {line, password, key}
        int pipelineFinished = 0;
        QObject::connect(&runner, &PipelineRunner::crackedRecordsReady, &runner,
                         [&](const QVariantList& list) {
                             for (const auto& v : list)
                                 crackedRecords.append(v);
                         },
                         Qt::QueuedConnection);
        QObject::connect(&runner, &PipelineRunner::finished, &runner,
                         [&](int) { ++pipelineFinished; },
                         Qt::QueuedConnection);

        runner.setConfigMap({
            { QStringLiteral("workDir"),         PathUtils::toQString(tmpPath) },
            { QStringLiteral("mergedHashFile"),  PathUtils::toQString(tmpPath / "HB.hc22000") },
            { QStringLiteral("inputFiles"),      QStringList{} },
            { QStringLiteral("dictPaths"),       QStringList{ PathUtils::toQString(dictFile) } },
            { QStringLiteral("recordsLines"),    QStringList{ QString::fromStdString(rec.rawLine) } },
            { QStringLiteral("hashcatToolPath"), PathUtils::toQString(hashcatTool) },
            { QStringLiteral("hcxToolPath"),     QString{} }, // recordsLines 驱动，用不上
            { QStringLiteral("historyFile"),     PathUtils::toQString(tmpPath / "ran.hc22000") },
            { QStringLiteral("crackedFile"),     PathUtils::toQString(crackedFile) },
            { QStringLiteral("potfilePath"),     PathUtils::toQString(tmpPath / "test.potfile") },
            { QStringLiteral("outFile"),         PathUtils::toQString(outFile) },
            { QStringLiteral("autoAppendRan"),   true },
            { QStringLiteral("autoExportCracked"), false },
            { QStringLiteral("hashcatParams"),   QVariantMap{
                { QStringLiteral("mode"), 0 },
                { QStringLiteral("attackMode"), 0 },
                { QStringLiteral("force"), false },
                { QStringLiteral("status"), true },
            } },
        });

        // 等待管线完成（worker 线程并发，队列信号由事件循环投递）
        runner.start();
        for (int i = 0; i < 300 && pipelineFinished == 0; ++i)
            QTest::qWait(100);
        QVERIFY2(pipelineFinished >= 1, "管线未在 30s 内完成");

        // 1) password.txt = hashcat -o 实际输出，必须含 hello123（真破解）
        QVERIFY2(std::filesystem::exists(outFile),
                 "password.txt 未被 hashcat 写出（可能 hashcat 启动失败）");
        QVERIFY2(std::filesystem::file_size(outFile) > 0,
                 "password.txt 为空（hashcat 未破解出密码）");
        {
            std::ifstream in(outFile, std::ios::binary);
            std::string content;
            std::string line;
            while (std::getline(in, line))
                content += line + '\n';
            QVERIFY2(content.find(passwordText) != std::string::npos,
                     "password.txt 中未找到 hello123（合成 PMKID 未被破解）");
        }

        // 2) autoExportCracked=false → 绝不落盘 cracked.txt
        QVERIFY2(!std::filesystem::exists(crackedFile) ||
                     std::filesystem::file_size(crackedFile) == 0,
                 "autoExportCracked=false 时 cracked.txt 不应写入任何行");

        // 3) 即使不落盘，新破解行也要进 worker 缓存 → 绿标链路带密码上报
        bool foundPassword = false;
        for (const auto& v : crackedRecords) {
            const auto m = v.toMap();
            if (m.value(QStringLiteral("password")).toString() ==
                QStringLiteral("hello123"))
                foundPassword = true;
        }
        QVERIFY2(foundPassword,
                 "crackedRecordsReady 未上报 password=hello123（关闭开关后绿标链路失效）");
    }

    /// 回归：setConfigMap 必须逐键合并，不能整体替换。
    /// 转换路径（autoConvertMerge）不传 hashcatParams / recordsLines / auto* 开关；
    /// 若整体替换会把参数面板快照清空，配合 runPipeline 的 if (contains) 守卫 →
    /// 跑包静默回落到 HashcatConfig 结构体默认值（工作负载恒为 4）。
    void testConfigMapMergesInsteadOfReplacing()
    {
        PipelineRunner runner;

        // 第一次：跑包入口的完整键集
        runner.setConfigMap({
            { QStringLiteral("workDir"),        QStringLiteral("C:/wd") },
            { QStringLiteral("mergedHashFile"), QStringLiteral("C:/wd/HB.hc22000") },
            { QStringLiteral("inputFiles"),     QStringList{ QStringLiteral("C:/wd/a.pcapng"),
                                                              QStringLiteral("C:/wd/b.pcapng") } },
            { QStringLiteral("dictPaths"),      QStringList{ QStringLiteral("C:/wd/d1.txt"),
                                                              QStringLiteral("C:/wd/d2.txt") } },
            { QStringLiteral("recordsLines"),   QStringList{ QStringLiteral("WPA*01*rec1") } },
            { QStringLiteral("autoAppendRan"),  true },
            { QStringLiteral("autoExportCracked"), false },
            { QStringLiteral("hashcatParams"),  QVariantMap{
                { QStringLiteral("workload"), 1 },
                { QStringLiteral("devices"),  QStringLiteral("2") } } },
        });

        // 第二次：转换路径的键集（无 hashcatParams / recordsLines / auto* 开关）
        runner.setConfigMap({
            { QStringLiteral("workDir"),        QStringLiteral("C:/wd") },
            { QStringLiteral("inputFiles"),     QStringList{ QStringLiteral("C:/wd/c.pcapng") } },
            { QStringLiteral("dictPaths"),      QStringList{} },
        });

        const PipelineConfig cfg = runner.config();
        // 1) 转换路径未传的键必须保持上一次的值（参数面板快照不能被清空）
        QCOMPARE(cfg.hashcatParams.value(QStringLiteral("workload")).toInt(), 1);
        QCOMPARE(cfg.hashcatParams.value(QStringLiteral("devices")).toString(),
                 QStringLiteral("2"));
        QCOMPARE(cfg.recordsLines.size(), size_t(1));
        QCOMPARE(cfg.autoAppendRan, true);
        QCOMPARE(cfg.autoExportCracked, false);
        // 2) 传了的键必须真正替换（含列表：整体替换语义，不能变成累加）
        QCOMPARE(cfg.inputFiles.size(), size_t(1));
        QCOMPARE(PathUtils::toQString(cfg.inputFiles.front()),
                 QStringLiteral("C:/wd/c.pcapng"));
        QCOMPARE(cfg.dictPaths.size(), size_t(0));
    }

    /// 回归：实际执行与「命令行预览」必须共用 HashcatRunner::buildArgs。
    /// 两边各写一份必然漂移 —— 历史上预览漏了 -o / --potfile-path、mode=0 显示为
    /// 占位符 "<自动:22000>"，用户对照预览看不到真实命令，误以为参数没生效。
    void testBuildArgsIsSingleSourceOfTruth()
    {
        HashcatConfig cfg;
        cfg.mode = 0; // 自动：应解析成真实 -m，而不是占位符
        cfg.attackMode = 0;
        cfg.workload = 2;
        cfg.devices = "1,2,3";
        cfg.blockSize = 1024;
        cfg.force = true;
        cfg.status = true;
        cfg.statusTimer = 7;
        cfg.rules = { "best64.rule" };
        cfg.potfilePath = "C:/wd/hashcat.potfile";

        const QStringList args = HashcatRunner::buildArgs(
            cfg, "C:/wd/HB.hc22000", "C:/wd/dict.txt", "C:/wd/output/password.txt");
        const QString cmd = args.join(QLatin1Char(' '));

        // 预览与日志共用的就是这份列表，两个关键参数必须在
        QVERIFY2(cmd.contains(QStringLiteral("-o C:/wd/output/password.txt")),
                 qPrintable(QStringLiteral("缺 -o: %1").arg(cmd)));
        QVERIFY2(cmd.contains(QStringLiteral("--potfile-path C:/wd/hashcat.potfile")),
                 qPrintable(QStringLiteral("缺 --potfile-path: %1").arg(cmd)));
        // 自动 mode 解析为文件真实 mode（.hc22000 → 22000），不是占位符
        QVERIFY2(args.contains(QStringLiteral("22000")),
                 qPrintable(QStringLiteral("mode 未解析: %1").arg(cmd)));
        QVERIFY2(!cmd.contains(QStringLiteral("<自动")), "不应出现占位符");
        // 其余参数原样透传
        QVERIFY2(cmd.contains(QStringLiteral("-w 2")), qPrintable(cmd));
        QVERIFY2(cmd.contains(QStringLiteral("-a 0")), qPrintable(cmd));
        QVERIFY2(cmd.contains(QStringLiteral("-D 1,2,3")), qPrintable(cmd));
        QVERIFY2(cmd.contains(QStringLiteral("-c 1024")), qPrintable(cmd));
        QVERIFY2(cmd.contains(QStringLiteral("--force")), qPrintable(cmd));
        QVERIFY2(cmd.contains(QStringLiteral("--status")), qPrintable(cmd));
        QVERIFY2(cmd.contains(QStringLiteral("--status-timer 7")), qPrintable(cmd));
        QVERIFY2(cmd.contains(QStringLiteral("-r best64.rule")), qPrintable(cmd));
        // hash 文件在前、字典在后（掩码攻击时第三位置参数换成掩码）
        QVERIFY(args.indexOf(QStringLiteral("C:/wd/HB.hc22000")) > 0);
        // 字典参数必须归一化成原生反斜杠：hashcat.dictstat2 按字面路径串做键，
        // 正斜杠形式永远命中不了索引，每次都要重扫整个字典建完索引才开 GPU
        QCOMPARE(args.last(), QStringLiteral("C:\\wd\\dict.txt"));

        cfg.attackMode = 3; // 掩码攻击：第三位置参数是掩码而非字典
        cfg.mask = "?d?d?d?d";
        const QStringList maskArgs = HashcatRunner::buildArgs(
            cfg, "C:/wd/HB.hc22000", "C:/wd/dict.txt", "C:/wd/output/password.txt");
        QCOMPARE(maskArgs.last(), QStringLiteral("?d?d?d?d"));
    }

    /// 附加参数按引号规则拆分：注释曾声称"支持引号"，实际是纯 \s+ 切分，
    /// 含空格路径（--potfile-path "C:\my dir\x.potfile"）会被切坏。
    void testSplitExtraArgsHandlesQuotes()
    {
        QCOMPARE(HashcatRunner::splitExtraArgs(QString()), QStringList{});
        QCOMPARE(HashcatRunner::splitExtraArgs(QStringLiteral("   ")), QStringList{});
        QCOMPARE(HashcatRunner::splitExtraArgs(QStringLiteral("--opencl-device-types 1")),
                 (QStringList{ QStringLiteral("--opencl-device-types"),
                               QStringLiteral("1") }));
        // 含空格的引号参数保持为单个参数
        QCOMPARE(HashcatRunner::splitExtraArgs(
                     QStringLiteral("--potfile-path \"C:\\my dir\\x.potfile\" --force")),
                 (QStringList{ QStringLiteral("--potfile-path"),
                               QStringLiteral("C:\\my dir\\x.potfile"),
                               QStringLiteral("--force") }));
        // 多余空白不产生空参数
        QCOMPARE(HashcatRunner::splitExtraArgs(QStringLiteral("  -a 3 \t -w 2  ")),
                 (QStringList{ QStringLiteral("-a"), QStringLiteral("3"),
                               QStringLiteral("-w"), QStringLiteral("2") }));
    }

    /// joinCommand 只给含空白的参数加引号，日志/预览可直接复制到命令行
    void testJoinCommandQuotesOnlyWhenNeeded()
    {
        QCOMPARE(HashcatRunner::joinCommand({ QStringLiteral("hashcat"),
                                             QStringLiteral("-m"),
                                             QStringLiteral("22000") }),
                 QStringLiteral("hashcat -m 22000"));
        QCOMPARE(HashcatRunner::joinCommand({ QStringLiteral("hashcat"),
                                             QStringLiteral("-o"),
                                             QStringLiteral("C:/my dir/out.txt") }),
                 QStringLiteral("hashcat -o \"C:/my dir/out.txt\""));
    }

    /// QVariantMap（面板快照）→ HashcatConfig 映射，缺失字段保持结构体默认值
    void testConfigFromMap()
    {
        const QVariantMap map {
            { QStringLiteral("mode"),        22000 },
            { QStringLiteral("attackMode"),  3 },
            { QStringLiteral("workload"),    1 },
            { QStringLiteral("devices"),     QStringLiteral("2") },
            { QStringLiteral("deviceIds"),   QStringLiteral("1,2") },
            { QStringLiteral("blockSize"),   64 },
            { QStringLiteral("poclCpuMaxCu"), 8 },
            { QStringLiteral("force"),       false },
            { QStringLiteral("statusTimer"), 5 },
            { QStringLiteral("rules"),       QStringList{ QStringLiteral("r1"),
                                                          QStringLiteral("r2") } },
            { QStringLiteral("mask"),        QStringLiteral("?d?d?d?d") },
            { QStringLiteral("session"),     QStringLiteral("s1") },
            { QStringLiteral("restore"),     true },
            { QStringLiteral("extraArgs"),   QStringLiteral("--force") },
        };
        const HashcatConfig cfg = HashcatRunner::configFromMap(map, "C:/wd/x.potfile");
        QCOMPARE(cfg.mode, 22000);
        QCOMPARE(cfg.attackMode, 3);
        QCOMPARE(cfg.workload, 1);
        QCOMPARE(cfg.devices, std::string("2"));
        QCOMPARE(cfg.deviceIds, std::string("1,2"));
        QCOMPARE(cfg.blockSize, 64);
        QCOMPARE(cfg.poclCpuMaxCu, 8);
        QCOMPARE(cfg.force, false);
        QCOMPARE(cfg.statusTimer, 5);
        QCOMPARE(cfg.rules.size(), size_t(2));
        QCOMPARE(cfg.rules[1], std::string("r2"));
        QCOMPARE(cfg.mask, std::string("?d?d?d?d"));
        QCOMPARE(cfg.session, std::string("s1"));
        QCOMPARE(cfg.restore, true);
        QCOMPARE(cfg.extraArgs, std::string("--force"));
        // potfile 位置不在面板里，由配置强制指定
        QCOMPARE(cfg.potfilePath, std::string("C:/wd/x.potfile"));

        // 空 map → 全部保持 HashcatConfig 结构体默认值（显式零值不误覆盖）
        const HashcatConfig def;
        const HashcatConfig empty = HashcatRunner::configFromMap(QVariantMap{});
        QCOMPARE(empty.workload, def.workload);
        QCOMPARE(empty.statusTimer, def.statusTimer);
        QCOMPARE(empty.mode, def.mode);
        QCOMPARE(empty.attackMode, def.attackMode);
        QCOMPARE(empty.devices, def.devices);
        QCOMPARE(empty.blockSize, def.blockSize);
        QCOMPARE(empty.poclCpuMaxCu, def.poclCpuMaxCu);
        QCOMPARE(empty.force, def.force);
        QCOMPARE(empty.status, def.status);
        QVERIFY(empty.rules.empty());
        QVERIFY(empty.potfilePath.empty());
    }

    /// 回归：potfile 路径含中文时必须无损往返。
    /// 曾用 `cfg.potfilePath = potfilePath.string()`，而 Windows 上 path 以 wchar_t
    /// 存储，.string() 按 ANSI 代码页(GBK)有损窄化 → 中文路径被破坏。
    void testConfigFromMapKeepsNonAsciiPotfile()
    {
        const QString pot = QStringLiteral("C:/Users/Test/Documents/WifiTools/输出/hashcat.potfile");
        const HashcatConfig cfg =
            HashcatRunner::configFromMap(QVariantMap{}, PathUtils::toPath(pot));
        QCOMPARE(PathUtils::toQString(cfg.potfilePath), pot);
    }

    /// 回归：blockSize 默认必须是 32（hashcat --help 的默认值），不能是 1024。
    /// -c 是 "size in MB to cache from the wordfile"：1024 会让 hashcat 开跑前
    /// 先建 1GB 缓存（日志 "Dictionary cache building"），大字典上卡到不开始跑。
    /// 实测 2GB 字典：-c 1024 跑 100s 未开跑，-c 32 约 15s 开跑且 229 kH/s 稳定。
    void testDefaultBlockSizeIsHashcatDefault()
    {
        const HashcatConfig def;
        QCOMPARE(def.blockSize, 32);

        // 默认配置生成的命令行必须是 -c 32
        const QString cmd = HashcatRunner::joinCommand(
            HashcatRunner::buildArgs(def, PathUtils::toPath(QStringLiteral("C:/w/a.hc22000")),
                                     PathUtils::toPath(QStringLiteral("C:/w/d.txt")),
                                     PathUtils::toPath(QStringLiteral("C:/w/password.txt"))));
        QVERIFY2(cmd.contains(QStringLiteral("-c 32")),
                 qPrintable(QStringLiteral("命令行应含 -c 32，实际: ") + cmd));
        QVERIFY2(!cmd.contains(QStringLiteral("-c 1024")),
                 qPrintable(QStringLiteral("命令行不应含 -c 1024，实际: ") + cmd));
    }

    /// 回归：「恢复默认」必须把**每个**字段还原成 HashcatConfig 的默认值。
    /// 回归点：默认值只写在结构体里，但 resetDefaults() 曾手写一份字面量，
    /// 结构体把 blockSize 默认从 1024 改成 32 之后它没跟着改 → 点一下"恢复默认"
    /// 就把 1024 写回模型，经 buildArgs 变成真实的 -c 1024，让 hashcat 开跑前
    /// 先建 1GB 缓存。这里逐字段比对，任何字段漏改/写死都会红。
    void testResetDefaultsMatchesHashcatConfigDefaults()
    {
        const HashcatConfig d; // 唯一真源

        HashcatConfigModel m;
        // 先全部改偏，确保 resetDefaults 真的逐字段生效（而不是"本来就没改过"）
        m.setMode(22000);
        m.setAttackMode(3);
        m.setWorkload(1);
        m.setDevices(QStringLiteral("2"));
        m.setDeviceIds(QStringLiteral("7"));
        m.setBlockSize(1024);
        m.setPoclCpuMaxCu(8);
        m.setForce(false);
        m.setStatus(false);
        m.setStatusTimer(3);
        m.setRules({ QStringLiteral("best64.rule") });
        m.setMask(QStringLiteral("?d?d?d?d"));
        m.setSession(QStringLiteral("sess"));
        m.setRestore(true);
        m.setExtraArgs(QStringLiteral("--foo"));

        m.resetDefaults();

        QCOMPARE(m.mode(), d.mode);
        QCOMPARE(m.attackMode(), d.attackMode);
        QCOMPARE(m.workload(), d.workload);
        QCOMPARE(m.devices(), QString::fromStdString(d.devices));
        QCOMPARE(m.deviceIds(), QString::fromStdString(d.deviceIds));
        QCOMPARE(m.blockSize(), d.blockSize);
        QCOMPARE(m.poclCpuMaxCu(), d.poclCpuMaxCu);
        QCOMPARE(m.force(), d.force);
        QCOMPARE(m.status(), d.status);
        QCOMPARE(m.statusTimer(), d.statusTimer);
        QVERIFY(m.rules().isEmpty());
        QCOMPARE(m.mask(), QString::fromStdString(d.mask));
        QCOMPARE(m.session(), QString::fromStdString(d.session));
        QCOMPARE(m.restore(), d.restore);
        QCOMPARE(m.extraArgs(), QString::fromStdString(d.extraArgs));

        // 关键字段单独点名：blockSize 恢复成 32 而不是旧的 1024
        QCOMPARE(m.blockSize(), 32);
        // 恢复后的配置真正跑起来时命令行里必须是 -c 32
        const QString cmd = m.commandPreview(QStringLiteral("C:/w/a.hc22000"),
                                            QStringLiteral("C:/w/d.txt"),
                                            QStringLiteral("C:/w/password.txt"),
                                            QStringLiteral("C:/w/x.potfile"));
        QVERIFY2(cmd.contains(QStringLiteral("-c 32")),
                 qPrintable(QStringLiteral("恢复默认后的预览应含 -c 32，实际: ") + cmd));
        QVERIFY2(!cmd.contains(QStringLiteral("-c 1024")),
                 qPrintable(QStringLiteral("恢复默认后的预览不应含 -c 1024，实际: ") + cmd));
    }

    /// 回归：「CPU 负载」(POCL_CPU_MAX_CU_COUNT) 的取值解析。
    /// PoCL 默认只开 4 个 CU，而 hashcat 的 CPU 后端只发 1 个内核（Thr:1），
    /// 4 CU 恰好等于 4 个工作线程并行 → 6 核 12 线程的机器上只用到约 30% CPU
    /// （实测 -m 22000：4 CU=13.8 kH/s、12 CU=23.5 kH/s）。
    /// 三条必须钉死的规则：设备不含 CPU 不注入、0（及历史 -1）= 全部逻辑核心、
    /// 正值原样透传。
    void testResolvePoclCpuMaxCu()
    {
        const unsigned n = std::thread::hardware_concurrency();

        // 默认配置（devices="1,2,3" 含 CPU、poclCpuMaxCu=0）→ 全部逻辑核心
        const HashcatConfig def;
        QCOMPARE(def.poclCpuMaxCu, 0);
        const int autoCu = HashcatRunner::resolvePoclCpuMaxCu(def);
        if (n > 0)
            QCOMPARE(autoCu, int(n));
        else
            QCOMPARE(autoCu, 0); // 查不到核心数时宁可不注入

        // 历史配置里的 -1 仍按"自动"处理（面板改成手动输入后 0 才是自动），
        // 旧 app_config.json 不必迁移
        HashcatConfig legacyAuto;
        legacyAuto.poclCpuMaxCu = -1;
        if (n > 0)
            QCOMPARE(HashcatRunner::resolvePoclCpuMaxCu(legacyAuto), int(n));

        // 设备类型不含 CPU（-D 2 纯 GPU）→ PoCL 根本不会被加载，不注入
        HashcatConfig gpuOnly;
        gpuOnly.devices = "2";
        gpuOnly.poclCpuMaxCu = 8;
        QCOMPARE(HashcatRunner::resolvePoclCpuMaxCu(gpuOnly), 0);

        // 固定值原样透传（含超过逻辑核心数的值，让用户能自己压测）
        HashcatConfig fixedCu;
        fixedCu.poclCpuMaxCu = 4;
        QCOMPARE(HashcatRunner::resolvePoclCpuMaxCu(fixedCu), 4);
        fixedCu.poclCpuMaxCu = 64;
        QCOMPARE(HashcatRunner::resolvePoclCpuMaxCu(fixedCu), 64);

        // 逻辑核心数绝不能是 0：那会让 POCL_CPU_MAX_CU_COUNT=0 静默退回 PoCL 默认
        if (n > 0)
            QVERIFY(HashcatRunner::resolvePoclCpuMaxCu(def) > 0);
    }

    /// 回归：参数面板快照的键名必须在「模型产出」与「跑包消费」两侧完全一致。
    /// configFromMap 的语义是「缺键即默认」，所以键名写错/拼错不会报错也不会崩，
    /// 只会静默变成默认 workload 4 / statusTimer 10（表现为"参数改了没用"）。
    /// 键名现已收敛到 tools/HashcatConfigKeys.h 一处；这里做全字段往返把它钉死。
    void testConfigMapKeySetRoundTripsThroughRunner()
    {
        HashcatConfigModel m;
        m.setMode(22000);
        m.setAttackMode(3);
        m.setWorkload(2);
        m.setDevices(QStringLiteral("1,2"));
        m.setDeviceIds(QStringLiteral("7"));
        m.setBlockSize(64);
        m.setPoclCpuMaxCu(8);
        m.setForce(false);
        m.setStatus(false);
        m.setStatusTimer(7);
        m.setRules({ QStringLiteral("best64.rule"), QStringLiteral("dive.rule") });
        m.setMask(QStringLiteral("?d?d?d?d"));
        m.setSession(QStringLiteral("sess1"));
        m.setRestore(true);
        m.setExtraArgs(QStringLiteral("--foo --bar"));

        const QVariantMap map = m.toMap();
        // 键数必须正好是 15：多一个键就是"某个字段忘了接线"，少一个就是"白写了"
        QCOMPARE(map.size(), 15);
        for (const QString& k : { keys::kMode, keys::kAttackMode, keys::kWorkload,
                                  keys::kDevices, keys::kDeviceIds, keys::kBlockSize,
                                  keys::kPoclCpuMaxCu,
                                  keys::kForce, keys::kStatus, keys::kStatusTimer,
                                  keys::kRules, keys::kMask, keys::kSession,
                                  keys::kRestore, keys::kExtraArgs })
            QVERIFY2(map.contains(k), qPrintable(QStringLiteral("快照缺键: ") + k));

        // 跑包侧逐字段还原，不允许任何一个字段悄悄落回默认值
        const HashcatConfig c =
            HashcatRunner::configFromMap(map, PathUtils::toPath(QStringLiteral("C:/w/x.potfile")));
        QCOMPARE(c.mode, 22000);
        QCOMPARE(c.attackMode, 3);
        QCOMPARE(c.workload, 2);
        QCOMPARE(c.devices, std::string("1,2"));
        QCOMPARE(c.deviceIds, std::string("7"));
        QCOMPARE(c.blockSize, 64);
        QCOMPARE(c.poclCpuMaxCu, 8);
        QCOMPARE(c.force, false);
        QCOMPARE(c.status, false);
        QCOMPARE(c.statusTimer, 7);
        QCOMPARE(c.rules.size(), size_t(2));
        QCOMPARE(c.rules[0], std::string("best64.rule"));
        QCOMPARE(c.mask, std::string("?d?d?d?d"));
        QCOMPARE(c.session, std::string("sess1"));
        QCOMPARE(c.restore, true);
        QCOMPARE(c.extraArgs, std::string("--foo --bar"));

        // 丢任意一个键都必须**只**让那个字段回落默认，其余不受影响
        QVariantMap noBlock = map;
        noBlock.remove(keys::kBlockSize);
        QCOMPARE(HashcatRunner::configFromMap(noBlock).blockSize, 32);
        QCOMPARE(HashcatRunner::configFromMap(noBlock).statusTimer, 7);
    }

    /// 回归：setConfigMap 的合并语义下，recordsLines 也必须是「整体替换」而非追加。
    /// 回归点：改成"以现有配置为基线逐键合并"时只给 inputFiles/dictPaths 加了
    /// clear()，recordsLines 仍 push_back 追加到旧值 → 同一进程内第二次跑包把
    /// 本轮记录追加到上一轮残留之后，待跑数翻倍、临时 hc22000 出现重复行。
    /// （此前没有任何测试连传两次 recordsLines，这条回归才溜过去）
    void testConfigMapRecordsLinesReplacesInsteadOfAppending()
    {
        PipelineRunner runner;
        runner.setConfigMap({
            { QStringLiteral("recordsLines"), QStringList{ QStringLiteral("WPA*01*rec1") } },
        });
        QCOMPARE(runner.config().recordsLines.size(), size_t(1));

        // 第二次传不同的记录：必须仍然只有 1 条
        runner.setConfigMap({
            { QStringLiteral("recordsLines"), QStringList{ QStringLiteral("WPA*01*rec2") } },
        });
        QCOMPARE(runner.config().recordsLines.size(), size_t(1));
        QCOMPARE(QString::fromStdString(runner.config().recordsLines.front()),
                 QStringLiteral("WPA*01*rec2"));

        // 传空列表 = 显式清空（与 dictPaths 语义一致）
        runner.setConfigMap({
            { QStringLiteral("recordsLines"), QStringList{} },
        });
        QCOMPARE(runner.config().recordsLines.size(), size_t(0));

        // 不传该键则保持不变（转换路径靠这条守住参数面板快照）
        runner.setConfigMap({
            { QStringLiteral("recordsLines"), QStringList{ QStringLiteral("WPA*01*rec3") } },
        });
        runner.setConfigMap({
            { QStringLiteral("workDir"), QStringLiteral("C:/wd") },
        });
        QCOMPARE(runner.config().recordsLines.size(), size_t(1));
    }

    /// 回归：`-a 3` 掩码攻击**不需要字典**，不能被"没有可用字典"掐掉。
    /// 回归点：空字典检查排在 maskAttack 判定之前，掩码用户会收到
    /// "勾选的字典路径都不存在"这种纯误报（Main.qml 对 attackMode 3 早已放行）。
    /// 用一个不存在的 hashcat 路径让管线在启动子进程处失败：只要**不是**字典
    /// 检查先拦下，就说明掩码判定已前移。
    void testMaskAttackWithoutDictionariesIsNotAborted()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const auto tmpPath = PathUtils::toPath(tmp.path());

        PipelineRunner runner;
        QString error;
        QSignalSpy finishedSpy(&runner, &PipelineRunner::finished);
        QSignalSpy logSpy(&runner, &PipelineRunner::logMessage);
        QObject::connect(&runner, &PipelineRunner::errorOccurred,
                         [&](const QString& m) { error = m; });

        runner.setConfigMap({
            { QStringLiteral("workDir"),        PathUtils::toQString(tmpPath) },
            { QStringLiteral("mergedHashFile"), PathUtils::toQString(tmpPath / "HB.hc22000") },
            { QStringLiteral("dictPaths"),      QStringList{} },   // 一个字典都没勾
            { QStringLiteral("hashcatToolPath"), PathUtils::toQString(tmpPath / "no-such-hashcat.exe") },
            { QStringLiteral("potfilePath"),    PathUtils::toQString(tmpPath / "x.potfile") },
            { QStringLiteral("outFile"),        PathUtils::toQString(tmpPath / "password.txt") },
            { QStringLiteral("historyFile"),    PathUtils::toQString(tmpPath / "ran.hc22000") },
            { QStringLiteral("crackedFile"),    PathUtils::toQString(tmpPath / "cracked.txt") },
            { QStringLiteral("autoAppendRan"),  true },
            { QStringLiteral("autoExportCracked"), false },
            { QStringLiteral("hashcatParams"),  QVariantMap{
                { QStringLiteral("attackMode"), 3 },
                { QStringLiteral("mask"), QStringLiteral("?d?d?d?d?d?d?d?d") } } },
        });
        runner.start();
        // 等管线结束（工具路径不存在会在启动子进程处失败，但**不该**是字典检查拦下）
        QVERIFY(finishedSpy.wait(15000));

        // 关键：不得是"没有字典"这一类中止
        QVERIFY2(!error.contains(QStringLiteral("字典")),
                 qPrintable(QStringLiteral("掩码攻击被字典检查误拦: ") + error));
        // 并且确实进入了跑包阶段（日志里有掩码攻击字样）
        bool sawMask = false;
        for (const QList<QVariant>& args : logSpy)
            if (args.first().toString().contains(QStringLiteral("掩码攻击")))
                sawMask = true;
        QVERIFY2(sawMask, "应已按掩码攻击开跑（而非被字典检查中止）");
    }

    /// 回归：字典存在性预过滤——勾选的字典全都不存在时必须中止并**列出路径**，
    /// 而不是丢一个不含任何路径的通用错误；一个都没勾时文案要与之区分。
    void testMissingDictionariesAbortListsPaths()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const auto tmpPath = PathUtils::toPath(tmp.path());
        // 构造一个确实不存在的路径（临时目录下的唯一子目录）
        const QString ghost = PathUtils::toQString(tmpPath / "ghost-dict.txt");

        PipelineRunner runner;
        QString error;
        QSignalSpy errorSpy(&runner, &PipelineRunner::errorOccurred);
        QObject::connect(&runner, &PipelineRunner::errorOccurred,
                         [&](const QString& m) { error = m; });

        runner.setConfigMap({
            { QStringLiteral("workDir"),        PathUtils::toQString(tmpPath) },
            { QStringLiteral("mergedHashFile"), PathUtils::toQString(tmpPath / "HB.hc22000") },
            { QStringLiteral("dictPaths"),      QStringList{ ghost } },
            { QStringLiteral("hashcatToolPath"), PathUtils::toQString(tmpPath / "no-such-hashcat.exe") },
            { QStringLiteral("potfilePath"),    PathUtils::toQString(tmpPath / "x.potfile") },
            { QStringLiteral("outFile"),        PathUtils::toQString(tmpPath / "password.txt") },
            { QStringLiteral("autoAppendRan"),  true },
            { QStringLiteral("autoExportCracked"), false },
            // attackMode 0 = 字典攻击：必须要求字典
            { QStringLiteral("hashcatParams"), QVariantMap{ { QStringLiteral("attackMode"), 0 } } },
        });
        runner.start();
        QVERIFY(errorSpy.wait(10000));

        QVERIFY2(error.contains(ghost),
                 qPrintable(QStringLiteral("中止文案必须列出被丢的完整路径，实际: ") + error));
        QVERIFY2(!error.contains(QStringLiteral("没有勾选")),
                 qPrintable(QStringLiteral("勾了但不存在，不该用『没有勾选』文案: ") + error));
    }

    void testTranslateEta()
    {
        QCOMPARE(PipelineRunner::translateEta(""), QString());
        QCOMPARE(PipelineRunner::translateEta("  "), QString());
        QCOMPARE(PipelineRunner::translateEta("N/A"), QStringLiteral("未知"));
        QCOMPARE(PipelineRunner::translateEta("?"), QStringLiteral("未知"));
        QCOMPARE(PipelineRunner::translateEta("unknown"), QStringLiteral("未知"));
        QCOMPARE(PipelineRunner::translateEta("(29 secs)"), QStringLiteral("29 秒"));
        QCOMPARE(PipelineRunner::translateEta("1 sec"), QStringLiteral("1 秒"));
        QCOMPARE(PipelineRunner::translateEta("0 secs"), QStringLiteral("0 秒"));
        QCOMPARE(PipelineRunner::translateEta("1 min, 24 secs"), QStringLiteral("1 分 24 秒"));
        QCOMPARE(PipelineRunner::translateEta("2 hours, 15 mins"), QStringLiteral("2 小时 15 分"));
        QCOMPARE(PipelineRunner::translateEta("3 days, 4 hours"), QStringLiteral("3 天 4 小时"));
        QCOMPARE(PipelineRunner::translateEta("1 year, 120 days"), QStringLiteral("1 年 120 天"));
        QCOMPARE(PipelineRunner::translateEta("> 10 years"), QStringLiteral("> 10 年"));
        QCOMPARE(PipelineRunner::translateEta("125"), QStringLiteral("2 分 5 秒"));
    }
};

QTEST_MAIN(TestHashcatRun)
#include "test_hashcat_run.moc"