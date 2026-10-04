// 字典工具执行器测试（DictToolRunner）
//
// 执行器负责：参数映射（QVariantMap ↔ DedupOptions）、后台线程执行、
// 进度/日志/结果回主线程、取消、以及启动前的校验。
// 真正去重算法在 test_dict_dedup.cpp，这里只验"编排"这一层。

#include "../src/dict/DictToolRunner.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest/QtTest>

using namespace wifitools;

namespace {

QString mkFile(const QTemporaryDir& dir, const QString& rel, const QString& content)
{
    const QString full = dir.path() + QLatin1Char('/') + rel;
    QDir().mkpath(QFileInfo(full).absolutePath());
    QFile f(full);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return {};
    f.write(content.toUtf8());
    f.close();
    return full;
}

QStringList readLines(const QString& full)
{
    QStringList out;
    QFile f(full);
    if (!f.open(QIODevice::ReadOnly))
        return out;
    const QList<QByteArray> raw = f.readAll().split('\n');
    for (const auto& r : raw) {
        if (r.isEmpty())
            continue;
        out << QString::fromUtf8(r);
    }
    return out;
}

} // namespace

class TestDictRunner : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanup();

    void request_mapsEveryFieldFromVariantMap();
    void request_toOptionsMatchesNumbers();
    void start_rejectsEmptyTargets();
    void start_rejectsEmptyOutputDir();
    void start_allowsInPlaceWithoutOutputDir();
    void start_rejectsUnsafeMergedFileName();
    void start_rejectsReferenceModeWithoutReference();
    void start_rejectsWhileRunning();
    void start_createsOutputDirectory();

    void run_multiFileProducesResultsAndLogs();
    void run_mergedOutputPathIsReported();
    void run_cancelStopsAndReportsCancelled();
    void run_inPlaceDisablesMergeSilently();

private:
    QString outDir() const { return m_dir.path() + QStringLiteral("/out"); }

    QTemporaryDir m_dir;
    QScopedPointer<DictToolRunner> m_runner;
};

// ══════════════════════ 参数映射 ══════════════════════

void TestDictRunner::initTestCase()
{
    QVERIFY(m_dir.isValid());
    mkFile(m_dir, QStringLiteral("in/a.txt"), QStringLiteral("1\n2\n"));
    mkFile(m_dir, QStringLiteral("in/b.txt"), QStringLiteral("2\n3\n"));
    m_runner.reset(new DictToolRunner());
}

void TestDictRunner::cleanup() {}

void TestDictRunner::request_mapsEveryFieldFromVariantMap()
{
    QVariantMap m;
    m[QStringLiteral("targetPaths")] = QStringList({QStringLiteral("a"), QStringLiteral("b")});
    m[QStringLiteral("referencePaths")] = QStringList({QStringLiteral("r")});
    m[QStringLiteral("outputDir")] = QStringLiteral("O");
    m[QStringLiteral("mergedFileName")] = QStringLiteral("m.txt");
    m[QStringLiteral("mode")] = 1;
    m[QStringLiteral("keepPolicy")] = 1;
    m[QStringLiteral("strategy")] = 2;
    m[QStringLiteral("writeTarget")] = 1;
    m[QStringLiteral("recursive")] = false;
    m[QStringLiteral("extensionFilter")] = false;
    m[QStringLiteral("skipEmptyLines")] = false;
    m[QStringLiteral("trimBlank")] = true;
    m[QStringLiteral("lowerCase")] = true;
    m[QStringLiteral("mergeToSingle")] = true;

    const auto r = DedupRequest::fromVariantMap(m);
    QCOMPARE(r.targetPaths, QStringList({QStringLiteral("a"), QStringLiteral("b")}));
    QCOMPARE(r.referencePaths, QStringList({QStringLiteral("r")}));
    QCOMPARE(r.outputDir, QStringLiteral("O"));
    QCOMPARE(r.mergedFileName, QStringLiteral("m.txt"));
    QCOMPARE(r.mode, 1);
    QCOMPARE(r.keepPolicy, 1);
    QCOMPARE(r.strategy, 2);
    QCOMPARE(r.writeTarget, 1);
    QVERIFY(!r.recursive);
    QVERIFY(!r.extensionFilter);
    QVERIFY(!r.skipEmptyLines);
    QVERIFY(r.trimBlank);
    QVERIFY(r.lowerCase);
    QVERIFY(r.mergeToSingle);
}

void TestDictRunner::request_toOptionsMatchesNumbers()
{
    DedupRequest r;
    r.mode = 1;
    r.keepPolicy = 1;
    r.strategy = 2;
    r.writeTarget = 1;
    r.trimBlank = true;
    r.lowerCase = true;
    r.recursive = false;
    r.extensionFilter = false;
    r.skipEmptyLines = false;
    r.outputDir = QStringLiteral("X:/out");

    const auto o = r.toOptions();
    QCOMPARE(int(o.mode), int(DedupMode::Reference));
    QCOMPARE(int(o.policy), int(KeepPolicy::PreferSmaller));
    QCOMPARE(int(o.strategy), int(Strategy::External));
    QCOMPARE(int(o.writeTarget), int(WriteTarget::InPlace));
    QCOMPARE(int(o.normalize),
             int(Normalize::TrimBlank) | int(Normalize::LowerCase));
    QVERIFY(!o.recursive);
    QVERIFY(!o.extensionFilter);
    QVERIFY(!o.skipEmptyLines);

    // 默认值方向
    DedupRequest d;
    const auto od = d.toOptions();
    QCOMPARE(int(od.mode), int(DedupMode::MultiFile));
    QCOMPARE(int(od.policy), int(KeepPolicy::PreferLarger));
    QCOMPARE(int(od.strategy), int(Strategy::Auto));
    QCOMPARE(int(od.writeTarget), int(WriteTarget::OutputDir));
    QCOMPARE(int(od.normalize), int(Normalize::None));
}

// ══════════════════════ 启动前校验 ══════════════════════

void TestDictRunner::start_rejectsEmptyTargets()
{
    DedupRequest r;
    r.outputDir = outDir();
    QVERIFY(!m_runner->startDedup(r).isEmpty());
    QVERIFY(!m_runner->running());
}

void TestDictRunner::start_rejectsEmptyOutputDir()
{
    DedupRequest r;
    r.targetPaths = QStringList({m_dir.path() + QStringLiteral("/in/a.txt")});
    r.outputDir.clear();
    QVERIFY(!m_runner->startDedup(r).isEmpty());
    QVERIFY(!m_runner->running());
}

void TestDictRunner::start_allowsInPlaceWithoutOutputDir()
{
    // C-D6：InPlace 直接覆盖源文件，不需要输出目录（与 DedupPanel.qml validate 对齐）
    DictToolRunner runner;
    QSignalSpy finishedSpy(&runner, &DictToolRunner::finished);
    DedupRequest r;
    r.targetPaths = QStringList({m_dir.path() + QStringLiteral("/in/a.txt")});
    r.outputDir.clear();
    r.writeTarget = 1;
    QVERIFY2(runner.startDedup(r).isEmpty(), "InPlace 无输出目录应放行");
    QVERIFY(runner.running());
    runner.cancel();
    // 等后台线程收尾，避免"任务正在运行"串扰后续用例
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 30000);
    QVERIFY(!runner.running());
}

void TestDictRunner::start_rejectsUnsafeMergedFileName()
{
    // S-1：合并文件名只允许纯文件名（禁 / \ : 与 ..）
    for (const QString& bad :
         {QStringLiteral("../evil.txt"), QStringLiteral("sub/x.txt"),
          QStringLiteral("C:/evil.txt")}) {
        DedupRequest r;
        r.targetPaths = QStringList({m_dir.path() + QStringLiteral("/in/a.txt")});
        r.outputDir = outDir();
        r.mergeToSingle = true;
        r.mergedFileName = bad;
        const QString err = m_runner->startDedup(r);
        QVERIFY2(!err.isEmpty(), qPrintable(bad));
        QVERIFY2(err.contains(QStringLiteral("合并文件名")),
                 qPrintable(bad + QStringLiteral(": ") + err));
        QVERIFY(!m_runner->running());
    }
}

void TestDictRunner::start_rejectsReferenceModeWithoutReference()
{
    DedupRequest r;
    r.targetPaths = QStringList({m_dir.path() + QStringLiteral("/in/a.txt")});
    r.outputDir = outDir();
    r.mode = 1;
    const QString err = m_runner->startDedup(r);
    QVERIFY(!err.isEmpty());
    QVERIFY(err.contains(QStringLiteral("参考")));
    QVERIFY(!m_runner->running());
}

void TestDictRunner::start_rejectsWhileRunning()
{
    // 造一个够大的输入，保证任务不会在第二次调用之前就结束
    QStringList lines;
    for (int i = 0; i < 200000; ++i)
        lines << QStringLiteral("pass-%1").arg(i);
    mkFile(m_dir, QStringLiteral("big/a.txt"), lines.join(QLatin1Char('\n')) + QLatin1Char('\n'));

    DictToolRunner runner;
    DedupRequest r;
    r.targetPaths = QStringList({m_dir.path() + QStringLiteral("/big/a.txt")});
    r.outputDir = m_dir.path() + QStringLiteral("/busy");
    QVERIFY(runner.startDedup(r).isEmpty());
    QVERIFY(runner.running());
    // 第二次启动必须被挡下
    QVERIFY(!runner.startDedup(r).isEmpty());
    runner.cancel();
}

void TestDictRunner::start_createsOutputDirectory()
{
    const QString dir = m_dir.path() + QStringLiteral("/made/up");
    QVERIFY(!QFileInfo::exists(dir));

    DictToolRunner runner;
    QSignalSpy finishedSpy(&runner, &DictToolRunner::finished);
    DedupRequest r;
    r.targetPaths = QStringList({m_dir.path() + QStringLiteral("/in/a.txt")});
    r.outputDir = dir;

    QVERIFY(runner.startDedup(r).isEmpty());
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 30000);
    QVERIFY(finishedSpy.at(0).at(0).toBool());
    QVERIFY2(QFileInfo::exists(dir), "输出目录没有被自动创建");
}

// ══════════════════════ 端到端 ══════════════════════

void TestDictRunner::run_multiFileProducesResultsAndLogs()
{
    const QString out = m_dir.path() + QStringLiteral("/e2e");
    DictToolRunner runner;
    QSignalSpy finishedSpy(&runner, &DictToolRunner::finished);
    QSignalSpy resultsSpy(&runner, &DictToolRunner::resultsReady);
    QSignalSpy logSpy(&runner, &DictToolRunner::logLine);
    QSignalSpy progressSpy(&runner, &DictToolRunner::progressChanged);

    DedupRequest r;
    r.targetPaths = QStringList({m_dir.path() + QStringLiteral("/in/a.txt"),
                                 m_dir.path() + QStringLiteral("/in/b.txt")});
    r.outputDir = out;
    r.strategy = 1; // 内存，保证测试快

    QVERIFY(runner.startDedup(r).isEmpty());
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 30000);
    QVERIFY(finishedSpy.at(0).at(0).toBool());
    QCOMPARE(resultsSpy.count(), 1);
    QCOMPARE(logSpy.count() > 0, true);
    QVERIFY(progressSpy.count() > 0);
    QCOMPARE(runner.percent(), 100);
    QCOMPARE(runner.statusText(), QStringLiteral("完成"));
    QVERIFY(!runner.running());

    const auto results = resultsSpy.at(0).at(0).toList();
    QCOMPARE(results.size(), 2);
    const auto first = results.at(0).toMap();
    QCOMPARE(first.value(QStringLiteral("total")).toULongLong(), 2ull);
    QCOMPARE(first.value(QStringLiteral("kept")).toULongLong(), 2ull);
    QCOMPARE(first.value(QStringLiteral("removed")).toULongLong(), 0ull);

    // 结果文件真的落盘了
    QCOMPARE(readLines(out + QStringLiteral("/a.txt")),
             QStringList({QStringLiteral("1"), QStringLiteral("2")}));
    QCOMPARE(readLines(out + QStringLiteral("/b.txt")),
             QStringList({QStringLiteral("3")}));
}

void TestDictRunner::run_mergedOutputPathIsReported()
{
    const QString out = m_dir.path() + QStringLiteral("/merged");
    DictToolRunner runner;
    QSignalSpy finishedSpy(&runner, &DictToolRunner::finished);
    QSignalSpy resultsSpy(&runner, &DictToolRunner::resultsReady);

    DedupRequest r;
    r.targetPaths = QStringList({m_dir.path() + QStringLiteral("/in/a.txt"),
                                 m_dir.path() + QStringLiteral("/in/b.txt")});
    r.outputDir = out;
    r.mergeToSingle = true;
    r.strategy = 1;

    QVERIFY(runner.startDedup(r).isEmpty());
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 30000);
    QVERIFY(finishedSpy.at(0).at(0).toBool());
    QCOMPARE(readLines(out + QStringLiteral("/合并去重.txt")),
             QStringList({QStringLiteral("1"), QStringLiteral("2"), QStringLiteral("3")}));
    QCOMPARE(QFileInfo(runner.lastMergedOutput()).fileName(), QStringLiteral("合并去重.txt"));
    QCOMPARE(runner.lastOutputDir(), out);
    // 合并模式下 results 仍然逐源文件汇报（面板要显示每份的剔除统计）
    QCOMPARE(resultsSpy.at(0).at(0).toList().size(), 2);
}

void TestDictRunner::run_cancelStopsAndReportsCancelled()
{
    QStringList lines;
    for (int i = 0; i < 200000; ++i)
        lines << QStringLiteral("cancel-%1").arg(i);
    mkFile(m_dir, QStringLiteral("cancelme/a.txt"), lines.join(QLatin1Char('\n')) + QLatin1Char('\n'));

    const QString out = m_dir.path() + QStringLiteral("/cancelled");
    DictToolRunner runner;
    QSignalSpy finishedSpy(&runner, &DictToolRunner::finished);
    QSignalSpy logSpy(&runner, &DictToolRunner::logLine);

    DedupRequest r;
    r.targetPaths = QStringList({m_dir.path() + QStringLiteral("/cancelme/a.txt")});
    r.outputDir = out;

    QVERIFY(runner.startDedup(r).isEmpty());
    runner.cancel();
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 60000);
    QVERIFY(!finishedSpy.at(0).at(0).toBool());
    QVERIFY(!runner.running());

    // 无论中断在哪个阶段，都不留半成品 .part
    if (QFileInfo::exists(out)) {
        for (const auto& e :
             QDir(out).entryInfoList(QDir::Files | QDir::NoDotAndDotDot)) {
            QVERIFY2(!e.fileName().endsWith(QStringLiteral(".part")),
                     qPrintable(e.fileName()));
        }
    }
}

void TestDictRunner::run_inPlaceDisablesMergeSilently()
{
    const QString src = mkFile(m_dir, QStringLiteral("inplace/a.txt"),
                               QStringLiteral("x\ny\nx\n"));
    const QByteArray before = [&] {
        QFile f(src);
        f.open(QIODevice::ReadOnly);
        return f.readAll();
    }();

    DictToolRunner runner;
    QSignalSpy finishedSpy(&runner, &DictToolRunner::finished);
    QSignalSpy logSpy(&runner, &DictToolRunner::logLine);

    DedupRequest r;
    r.targetPaths = QStringList({src});
    r.outputDir = m_dir.path() + QStringLiteral("/inplace_out");
    r.writeTarget = 1;
    r.mergeToSingle = true; // 非法组合，执行器应静默纠正

    QVERIFY(runner.startDedup(r).isEmpty());
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 30000);
    QVERIFY(finishedSpy.at(0).at(0).toBool());
    QCOMPARE(readLines(src), QStringList({QStringLiteral("x"), QStringLiteral("y")}));
    QVERIFY(!QFileInfo::exists(m_dir.path() + QStringLiteral("/inplace_out/合并去重.txt")));
    QVERIFY(runner.lastMergedOutput().isEmpty());
    Q_UNUSED(before);
}

QTEST_MAIN(TestDictRunner)
#include "test_dict_runner.moc"