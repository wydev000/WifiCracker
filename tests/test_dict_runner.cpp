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

    // —— §8.4 过滤 / 合并 / 拆分三组入口（新增 9 项） ──────────────
    void filterRequest_mapsKeysFromVariantMap();
    void filter_run_reportsCorrectCounts();
    void filter_start_rejectsBadParamsWithoutFinished();
    void merge_run_rowsMatchSourcesAndContent();
    void merge_start_rejectsBadFileName();
    void splitRequest_mapsKeysAndConvertsMiB();
    void split_run_rowsEqualActualParts();
    void entries_rejectWhileRunning();
    void estimate_dispatchesByToolKey();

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
    m[QStringLiteral("autoToUtf8")] = false;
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
    QVERIFY(!r.autoToUtf8);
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
    r.autoToUtf8 = false;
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
    QVERIFY(!o.autoToUtf8);

    // 默认值方向
    DedupRequest d;
    const auto od = d.toOptions();
    QCOMPARE(int(od.mode), int(DedupMode::MultiFile));
    QCOMPARE(int(od.policy), int(KeepPolicy::PreferLarger));
    QCOMPARE(int(od.strategy), int(Strategy::Auto));
    QCOMPARE(int(od.writeTarget), int(WriteTarget::OutputDir));
    QCOMPARE(int(od.normalize), int(Normalize::None));
    QVERIFY(od.autoToUtf8);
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

// ══════════════════════ §8.4 过滤 / 合并 / 拆分 ══════════════════════

// §8.4-1：startFilterFromMap 键解析（含 writeTarget、cjkPolicy、长度边界）
void TestDictRunner::filterRequest_mapsKeysFromVariantMap()
{
    QVariantMap m;
    m[QStringLiteral("targetPaths")] = QStringList({QStringLiteral("a")});
    m[QStringLiteral("outputDir")] = QStringLiteral("O");
    m[QStringLiteral("writeTarget")] = 1;
    m[QStringLiteral("lengthFilter")] = true;
    m[QStringLiteral("minLength")] = 3;
    m[QStringLiteral("maxLength")] = 6;
    m[QStringLiteral("cjkPolicy")] = 1;
    m[QStringLiteral("containsText")] = QStringLiteral("密码");
    m[QStringLiteral("excludesText")] = QStringLiteral("123");
    m[QStringLiteral("recursive")] = false;
    m[QStringLiteral("extensionFilter")] = false;
    m[QStringLiteral("autoToUtf8")] = false;

    const auto r = FilterRequest::fromVariantMap(m);
    QCOMPARE(r.targetPaths, QStringList({QStringLiteral("a")}));
    QCOMPARE(r.outputDir, QStringLiteral("O"));
    QCOMPARE(r.writeTarget, 1);
    QVERIFY(r.lengthFilter);
    QCOMPARE(r.minLength, 3);
    QCOMPARE(r.maxLength, 6);
    QCOMPARE(r.cjkPolicy, 1);
    QCOMPARE(r.containsText, QStringLiteral("密码"));
    QCOMPARE(r.excludesText, QStringLiteral("123"));
    QVERIFY(!r.recursive);
    QVERIFY(!r.extensionFilter);
    QVERIFY(!r.autoToUtf8);

    const auto o = r.toOptions();
    QCOMPARE(int(o.writeTarget), int(WriteTarget::InPlace));
    QCOMPARE(int(o.cjkPolicy), int(CjkPolicy::OnlyCjk));
    QCOMPARE(o.minLength, 3);
    QCOMPARE(o.maxLength, 6);
    QVERIFY(!o.autoToUtf8);
    QVERIFY(FilterRequest{}.toOptions().autoToUtf8);

    // cjkPolicy 越界回落到 Any
    FilterRequest r2;
    r2.cjkPolicy = 99;
    QCOMPARE(int(r2.toOptions().cjkPolicy), int(CjkPolicy::Any));
}

// §8.4-2：startFilterFromMap → finished(true) + total/kept/removed 正确
void TestDictRunner::filter_run_reportsCorrectCounts()
{
    const QString src = mkFile(m_dir, QStringLiteral("f84/filter.txt"),
        QStringLiteral("keepme\nxx\nkeepyou\n"));
    const QString out = m_dir.path() + QStringLiteral("/f84_out");
    DictToolRunner runner;
    QSignalSpy finishedSpy(&runner, &DictToolRunner::finished);
    QSignalSpy resultsSpy(&runner, &DictToolRunner::resultsReady);

    QVariantMap m;
    m[QStringLiteral("targetPaths")] = QStringList({src});
    m[QStringLiteral("outputDir")] = out;
    m[QStringLiteral("writeTarget")] = 0;
    m[QStringLiteral("lengthFilter")] = true;
    m[QStringLiteral("minLength")] = 6;
    m[QStringLiteral("maxLength")] = 20;

    QVERIFY2(runner.startFilterFromMap(m).isEmpty(), "过滤启动被拒");
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 30000);
    QVERIFY(finishedSpy.at(0).at(0).toBool());
    QCOMPARE(resultsSpy.count(), 1);
    const auto rows = resultsSpy.at(0).at(0).toList();
    QCOMPARE(rows.size(), 1);
    const auto row = rows.at(0).toMap();
    QCOMPARE(row.value(QStringLiteral("total")).toULongLong(), 3ull);
    QCOMPARE(row.value(QStringLiteral("kept")).toULongLong(), 2ull);
    QCOMPARE(row.value(QStringLiteral("removed")).toULongLong(), 1ull);
    QCOMPARE(readLines(out + QStringLiteral("/filter.txt")),
        QStringList({QStringLiteral("keepme"), QStringLiteral("keepyou")}));
}

// §8.4-3：非法参数（无输入 / 输出目录空 / min>max）→ 拒绝串且不发 finished(true)
void TestDictRunner::filter_start_rejectsBadParamsWithoutFinished()
{
    // 无输入
    {
        DictToolRunner runner;
        QSignalSpy finishedSpy(&runner, &DictToolRunner::finished);
        QVariantMap m;
        m[QStringLiteral("outputDir")] = outDir();
        const QString err = runner.startFilterFromMap(m);
        QVERIFY(!err.isEmpty());
        QVERIFY(!runner.running());
        QCOMPARE(finishedSpy.count(), 0);
    }
    // 输出目录空（OutputDir 模式）
    {
        DictToolRunner runner;
        QSignalSpy finishedSpy(&runner, &DictToolRunner::finished);
        QVariantMap m;
        m[QStringLiteral("targetPaths")] =
            QStringList({m_dir.path() + QStringLiteral("/in/a.txt")});
        m[QStringLiteral("writeTarget")] = 0;
        const QString err = runner.startFilterFromMap(m);
        QVERIFY(!err.isEmpty());
        QVERIFY(err.contains(QStringLiteral("输出目录")));
        QVERIFY(!runner.running());
        QCOMPARE(finishedSpy.count(), 0);
    }
    // min > max
    {
        DictToolRunner runner;
        QSignalSpy finishedSpy(&runner, &DictToolRunner::finished);
        QVariantMap m;
        m[QStringLiteral("targetPaths")] =
            QStringList({m_dir.path() + QStringLiteral("/in/a.txt")});
        m[QStringLiteral("outputDir")] = outDir();
        m[QStringLiteral("lengthFilter")] = true;
        m[QStringLiteral("minLength")] = 9;
        m[QStringLiteral("maxLength")] = 3;
        const QString err = runner.startFilterFromMap(m);
        QVERIFY(!err.isEmpty());
        QVERIFY(!runner.running());
        QCOMPARE(finishedSpy.count(), 0);
    }
}

// §8.4-4：startMergeFromMap 键解析 + 成功路径 + resultsReady 行数 == 源数
void TestDictRunner::merge_run_rowsMatchSourcesAndContent()
{
    const QString a = mkFile(m_dir, QStringLiteral("f84m/a.txt"),
        QStringLiteral("A1\nA2\n"));
    const QString b = mkFile(m_dir, QStringLiteral("f84m/b.txt"),
        QStringLiteral("B1\n"));
    const QString out = m_dir.path() + QStringLiteral("/f84m_out");
    DictToolRunner runner;
    QSignalSpy finishedSpy(&runner, &DictToolRunner::finished);
    QSignalSpy resultsSpy(&runner, &DictToolRunner::resultsReady);

    QVariantMap m;
    m[QStringLiteral("sourcePaths")] = QStringList({a, b});
    m[QStringLiteral("outputDir")] = out;
    m[QStringLiteral("mergedFileName")] = QStringLiteral("m84.txt");

    QVERIFY2(runner.startMergeFromMap(m).isEmpty(), "合并启动被拒");
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 30000);
    QVERIFY(finishedSpy.at(0).at(0).toBool());
    QCOMPARE(resultsSpy.count(), 1);
    const auto rows = resultsSpy.at(0).at(0).toList();
    // resultsReady 行数 == 源数（2）
    QCOMPARE(rows.size(), 2);
    QCOMPARE(rows.at(0).toMap().value(QStringLiteral("total")).toULongLong(), 2ull);
    QCOMPARE(rows.at(1).toMap().value(QStringLiteral("total")).toULongLong(), 1ull);
    // 输出内容为原样拼接
    QFile f(out + QStringLiteral("/m84.txt"));
    QVERIFY(f.open(QIODevice::ReadOnly));
    QCOMPARE(f.readAll(), QByteArray("A1\nA2\nB1\n"));
    QCOMPARE(QFileInfo(runner.lastMergedOutput()).fileName(), QStringLiteral("m84.txt"));
}

// §8.4-5：startMergeFromMap 文件名非法 → 拒绝串
void TestDictRunner::merge_start_rejectsBadFileName()
{
    for (const QString& bad :
         {QStringLiteral("../evil.txt"), QStringLiteral("sub/x.txt"),
          QStringLiteral("C:/evil.txt")}) {
        DictToolRunner runner;
        QSignalSpy finishedSpy(&runner, &DictToolRunner::finished);
        QVariantMap m;
        m[QStringLiteral("sourcePaths")] =
            QStringList({m_dir.path() + QStringLiteral("/in/a.txt")});
        m[QStringLiteral("outputDir")] = outDir();
        m[QStringLiteral("mergedFileName")] = bad;
        const QString err = runner.startMergeFromMap(m);
        QVERIFY2(!err.isEmpty(), qPrintable(bad));
        QVERIFY(!runner.running());
        QCOMPARE(finishedSpy.count(), 0);
    }
    // 输出目录空同样拒绝
    {
        DictToolRunner runner;
        QVariantMap m;
        m[QStringLiteral("sourcePaths")] =
            QStringList({m_dir.path() + QStringLiteral("/in/a.txt")});
        QVERIFY(!runner.startMergeFromMap(m).isEmpty());
    }
}

// §8.4-6：startSplitFromMap 键解析（mode / partCount / partSizeMiB→字节）
void TestDictRunner::splitRequest_mapsKeysAndConvertsMiB()
{
    QVariantMap m;
    m[QStringLiteral("sourcePaths")] = QStringList({QStringLiteral("s")});
    m[QStringLiteral("outputDir")] = QStringLiteral("O");
    m[QStringLiteral("mode")] = 1;
    m[QStringLiteral("partCount")] = 7;
    m[QStringLiteral("partSizeMiB")] = 200;
    m[QStringLiteral("autoToUtf8")] = false;
    const auto r = SplitRequest::fromVariantMap(m);
    QCOMPARE(r.sourcePaths, QStringList({QStringLiteral("s")}));
    QCOMPARE(r.mode, 1);
    QCOMPARE(r.partCount, 7);
    QCOMPARE(r.partSizeMiB, 200ll);
    QVERIFY(!r.autoToUtf8);
    const auto o = r.toOptions();
    QCOMPARE(int(o.mode), int(SplitMode::BySize));
    // 200 MB → 209715200 字节（§8.5-10 同值，QML/Runner 换算一致）
    QCOMPARE(o.partSizeBytes, std::uint64_t(200) << 20);
    QCOMPARE(o.partCount, 7);
    QVERIFY(!o.autoToUtf8);
    QVERIFY(SplitRequest{}.toOptions().autoToUtf8);

    // targetPaths 别名同样接受（QML 传 sourcePaths，旧调用传 targetPaths）
    QVariantMap m2;
    m2[QStringLiteral("targetPaths")] = QStringList({QStringLiteral("t")});
    QCOMPARE(SplitRequest::fromVariantMap(m2).sourcePaths,
        QStringList({QStringLiteral("t")}));

    // mode=0 → ByCount
    SplitRequest r3;
    r3.mode = 0;
    QCOMPARE(int(r3.toOptions().mode), int(SplitMode::ByCount));
}

// §8.4-7：startSplitFromMap → resultsReady 行数 == 实际片数
void TestDictRunner::split_run_rowsEqualActualParts()
{
    QString content;
    for (int i = 0; i < 10; ++i)
        content += QStringLiteral("line%1\n").arg(i);
    const QString src = mkFile(m_dir, QStringLiteral("f84s/a.txt"), content);
    const QString out = m_dir.path() + QStringLiteral("/f84s_out");
    DictToolRunner runner;
    QSignalSpy finishedSpy(&runner, &DictToolRunner::finished);
    QSignalSpy resultsSpy(&runner, &DictToolRunner::resultsReady);

    QVariantMap m;
    m[QStringLiteral("sourcePaths")] = QStringList({src});
    m[QStringLiteral("outputDir")] = out;
    m[QStringLiteral("mode")] = 0;
    m[QStringLiteral("partCount")] = 4;

    QVERIFY2(runner.startSplitFromMap(m).isEmpty(), "拆分启动被拒");
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 30000);
    QVERIFY(finishedSpy.at(0).at(0).toBool());
    QCOMPARE(resultsSpy.count(), 1);
    const auto rows = resultsSpy.at(0).at(0).toList();
    // 10 行 / 4 份 → perPart=3 → 实际 4 片（3/3/3/1）
    QCOMPARE(rows.size(), 4);
    std::uint64_t sum = 0;
    for (const auto& v : rows)
        sum += v.toMap().value(QStringLiteral("total")).toULongLong();
    QCOMPARE(sum, 10ull);
}

// §8.4-8：三个入口互斥：任务运行中再调任一入口 → 「任务正在运行中」
void TestDictRunner::entries_rejectWhileRunning()
{
    QStringList lines;
    for (int i = 0; i < 200000; ++i)
        lines << QStringLiteral("busy-%1").arg(i);
    mkFile(m_dir, QStringLiteral("f84busy/a.txt"),
        lines.join(QLatin1Char('\n')) + QLatin1Char('\n'));

    DictToolRunner runner;
    QSignalSpy finishedSpy(&runner, &DictToolRunner::finished);
    DedupRequest r;
    r.targetPaths = QStringList({m_dir.path() + QStringLiteral("/f84busy/a.txt")});
    r.outputDir = m_dir.path() + QStringLiteral("/f84busy_out");
    QVERIFY(runner.startDedup(r).isEmpty());
    QVERIFY(runner.running());

    // 三个新入口在运行中一律被挡下
    FilterRequest fr;
    fr.targetPaths = QStringList({m_dir.path() + QStringLiteral("/in/a.txt")});
    fr.outputDir = outDir();
    QVERIFY(runner.startFilter(fr).contains(QStringLiteral("任务正在运行中")));

    MergeRequest mr;
    mr.sourcePaths = QStringList({m_dir.path() + QStringLiteral("/in/a.txt")});
    mr.outputDir = outDir();
    QVERIFY(runner.startMerge(mr).contains(QStringLiteral("任务正在运行中")));

    SplitRequest sr;
    sr.sourcePaths = QStringList({m_dir.path() + QStringLiteral("/in/a.txt")});
    sr.outputDir = outDir();
    QVERIFY(runner.startSplit(sr).contains(QStringLiteral("任务正在运行中")));

    // FromMap 同样互斥
    QVariantMap fm;
    fm[QStringLiteral("targetPaths")] =
        QStringList({m_dir.path() + QStringLiteral("/in/a.txt")});
    fm[QStringLiteral("outputDir")] = outDir();
    QVERIFY(runner.startFilterFromMap(fm).contains(QStringLiteral("任务正在运行中")));

    runner.cancel();
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 60000);
}

// §8.4-9：requestEstimate 带 tool 键分派正确（filter/merge/split 文案各自非空且语义对）
void TestDictRunner::estimate_dispatchesByToolKey()
{
    const QString src = m_dir.path() + QStringLiteral("/in/a.txt");

    // filter：抽样通过率 + 预计保留
    {
        DictToolRunner runner;
        QSignalSpy spy(&runner, &DictToolRunner::estimateReady);
        QVariantMap m;
        m[QStringLiteral("tool")] = QStringLiteral("filter");
        m[QStringLiteral("targetPaths")] = QStringList({src});
        runner.requestEstimate(m);
        QCOMPARE(spy.count(), 1);
        const QString text = spy.at(0).at(0).toString();
        QVERIFY2(!text.isEmpty(), "filter 预估空");
        QVERIFY2(text.contains(QStringLiteral("抽样通过率")), qPrintable(text));
        QVERIFY2(text.contains(QStringLiteral("预计保留")), qPrintable(text));
    }
    // merge：输出名 + 共 N 个文件
    {
        DictToolRunner runner;
        QSignalSpy spy(&runner, &DictToolRunner::estimateReady);
        QVariantMap m;
        m[QStringLiteral("tool")] = QStringLiteral("merge");
        m[QStringLiteral("sourcePaths")] = QStringList({src});
        m[QStringLiteral("mergedFileName")] = QStringLiteral("m84.txt");
        runner.requestEstimate(m);
        QCOMPARE(spy.count(), 1);
        const QString text = spy.at(0).at(0).toString();
        QVERIFY2(text.contains(QStringLiteral("m84.txt")), qPrintable(text));
        QVERIFY2(text.contains(QStringLiteral("共")), qPrintable(text));
    }
    // split 按份数：预计片数 + 需先统计行数后缀
    {
        DictToolRunner runner;
        QSignalSpy spy(&runner, &DictToolRunner::estimateReady);
        QVariantMap m;
        m[QStringLiteral("tool")] = QStringLiteral("split");
        m[QStringLiteral("sourcePaths")] = QStringList({src});
        m[QStringLiteral("mode")] = 0;
        m[QStringLiteral("partCount")] = 4;
        runner.requestEstimate(m);
        QCOMPARE(spy.count(), 1);
        const QString text = spy.at(0).at(0).toString();
        QVERIFY2(text.contains(QStringLiteral("预计")), qPrintable(text));
        QVERIFY2(text.contains(QStringLiteral("片")), qPrintable(text));
        QVERIFY2(text.contains(QStringLiteral("按份数需先统计行数")), qPrintable(text));
    }
    // split 按大小：无两遍后缀
    {
        DictToolRunner runner;
        QSignalSpy spy(&runner, &DictToolRunner::estimateReady);
        QVariantMap m;
        m[QStringLiteral("tool")] = QStringLiteral("split");
        m[QStringLiteral("sourcePaths")] = QStringList({src});
        m[QStringLiteral("mode")] = 1;
        m[QStringLiteral("partSizeMiB")] = 200;
        runner.requestEstimate(m);
        QCOMPARE(spy.count(), 1);
        const QString text = spy.at(0).at(0).toString();
        QVERIFY2(!text.contains(QStringLiteral("按份数需先统计行数")), qPrintable(text));
    }
    // 空输入：默认提示（保证预估行永远有内容）
    {
        DictToolRunner runner;
        QSignalSpy spy(&runner, &DictToolRunner::estimateReady);
        QVariantMap m;
        m[QStringLiteral("tool")] = QStringLiteral("filter");
        runner.requestEstimate(m);
        QCOMPARE(spy.count(), 1);
        QVERIFY(!spy.at(0).at(0).toString().isEmpty());
    }
}

QTEST_MAIN(TestDictRunner)
#include "test_dict_runner.moc"