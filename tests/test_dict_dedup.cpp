// 字典去重引擎测试（DedupEngine）
//
// 这里钉的是四条用户明确要求的不可违反的规则：
//   1. **行顺序永不改变**：每个结果文件必须是其源文件的子序列（只删不排）
//   2. **原文件默认不动**：输出到输出目录时源文件字节完全不变
//   3. **两种策略必须完全等价**：内存指纹索引与磁盘排序产出逐字节相同的文件
//   4. 归属规则（保留大文件/小文件）、参考去重语义、合并、覆盖原文件的行为

#include "../src/dict/DedupEngine.h"
#include "../src/dict/DictLineReader.h"
#include "../src/utils/PathUtils.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtTest/QtTest>

#include <algorithm>
#include <filesystem>
#include <initializer_list>
#include <numeric>
#include <set>
#include <string>
#include <vector>

using namespace wifitools;

namespace {

std::vector<std::string> utf8List(std::initializer_list<const char*> items)
{
    std::vector<std::string> v;
    for (const char* s : items)
        v.emplace_back(s);
    return v;
}

/// 测试夹具：临时目录 + 几个写/读文件的助手
class Fixture {
public:
    Fixture()
    {
        Q_ASSERT(dir.isValid());
    }
    std::filesystem::path root() const
    {
        return std::filesystem::path(dir.path().toStdWString());
    }
    QString qroot() const { return dir.path(); }

    /// 写文件（UTF-8 文本），自动建父目录，返回完整路径
    QString write(const QString& rel, const QString& content)
    {
        const QString full = qroot() + QLatin1Char('/') + rel;
        QDir().mkpath(QFileInfo(full).absolutePath());
        QFile f(full);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
            return {};
        f.write(content.toUtf8());
        f.close();
        return full;
    }
    QString writeRawBytes(const QString& rel, const QByteArray& bytes)
    {
        const QString full = qroot() + QLatin1Char('/') + rel;
        QDir().mkpath(QFileInfo(full).absolutePath());
        QFile f(full);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
            return {};
        f.write(bytes);
        f.close();
        return full;
    }
    QString writeLines(const QString& rel, const QStringList& lines)
    {
        QString content = lines.join(QLatin1Char('\n'));
        if (!lines.isEmpty())
            content += QLatin1Char('\n');
        return write(rel, content);
    }

    QByteArray readBytes(const QString& full) const
    {
        QFile f(full);
        if (!f.open(QIODevice::ReadOnly))
            return {};
        return f.readAll();
    }

    /// 读出所有行（去掉行尾分隔符）
    QStringList readLines(const QString& full) const
    {
        QStringList out;
        DictLineReader r(std::filesystem::path(full.toStdWString()));
        while (auto l = r.next())
            out << QString::fromUtf8(l->data(), static_cast<qsizetype>(l->size()));
        return out;
    }

    /// 目录下所有文件（含子目录），相对路径排序
    QStringList listing(const QString& sub = QString()) const
    {
        QDir d(qroot() + (sub.isEmpty() ? QString() : QLatin1Char('/') + sub));
        QStringList out;
        for (const auto& e : d.entryInfoList(QDir::Files | QDir::NoDotAndDotDot | QDir::Hidden))
            out << e.fileName();
        out.sort();
        return out;
    }

    bool exists(const QString& full) const { return QFileInfo::exists(full); }

private:
    QTemporaryDir dir;
};

DedupOptions baseOptions(const Fixture& fx, const QString& outSub = QStringLiteral("out"))
{
    DedupOptions o;
    o.outputDir = std::filesystem::path(fx.qroot().toStdWString()) / outSub.toStdWString();
    o.memoryBudgetBytes = 256u << 20;
    o.strategy = Strategy::Memory;
    return o;
}

std::vector<SourceFile> expandAll(const std::vector<std::string>& inputs, bool recursive = true,
                                  bool extFilter = true,
                                  std::vector<QString>* warnings = nullptr)
{
    return DedupEngine::expand(inputs, recursive, extFilter, warnings);
}

/// 结果文件必须是源文件的子序列（保序 + 只删不改）
bool isSubsequence(const QStringList& src, const QStringList& out)
{
    if (out.size() > src.size())
        return false;
    std::size_t i = 0;
    for (const auto& s : src) {
        if (i < out.size() && out[i] == s)
            ++i;
    }
    return i == out.size();
}

QString fileNameOf(const QString& p) { return QFileInfo(p).fileName(); }

} // namespace

class TestDictDedup : public QObject
{
    Q_OBJECT

private slots:
    // ── expand：目录展开 ────────────────────────────────────────────────
    void expand_directoryRecursionAndExtensionFilter();
    void expand_nonRecursiveStaysFlat();
    void expand_keepsInputOrderAcrossRoots();
    void expand_dropsDuplicatePaths();

    // ── 多文件去重 ──────────────────────────────────────────────────────
    void multiFile_preferLargerKeepsDuplicatesInLargestFile();
    void multiFile_preferSmallerMovesDuplicatesToSmallest();
    void multiFile_resultIsSubsequenceOfSource();
    void multiFile_sourceFilesUntouched();
    void multiFile_tiesKeepSelectionOrder();
    void multiFile_nameConflictGetsSuffix();
    void multiFile_directoryStructureIsPreserved();
    void multiFile_sameContentInAllFiles();

    // ── 两种策略等价 ────────────────────────────────────────────────────
    void strategies_produceByteIdenticalResults();
    void strategies_largeInputWithRealSpilling();

    // ── 参考去重 ────────────────────────────────────────────────────────
    void reference_removesHitsAndKeepsOrder();
    void reference_doesNotDedupeTargetsAgainstEachOther();
    void reference_requiresReferenceFiles();

    // ── 合并 ────────────────────────────────────────────────────────────
    void merge_singleFileInProcessingOrder();
    void merge_isDisabledForInPlace();

    // ── 覆盖原文件 ──────────────────────────────────────────────────────
    void inPlace_overwritesSourceAndLeavesNoPart();
    void inPlace_cancelLeavesSourceIntact();

    // ── 取消 / 失败 ─────────────────────────────────────────────────────
    void cancel_returnsCancelledAndLeavesNoPartFiles();

    // ── 规范化 ──────────────────────────────────────────────────────────
    void normalize_trimBlankCollapsesButKeepsOriginalBytes();
    void normalize_lowerCaseCollapsesButKeepsOriginalBytes();

    // ── 空行 ────────────────────────────────────────────────────────────
    void skipEmptyLines_dropsBlanksAndCountsThem();

    // ── 估算与选型 ──────────────────────────────────────────────────────
    void estimate_autoPicksMemoryWhenItFits();
    void estimate_autoPicksExternalWhenItDoesNotFit();
    void estimate_memoryBudgetIsSane();
    void estimate_samplesLineLength();

    // ── 参数校验 ────────────────────────────────────────────────────────
    void run_rejectsEmptyInputs();
    void run_rejectsUnsafeMergedFileName();

    // ── 自动转 UTF-8 ─────────────────────────────────────────────────────
    void autoToUtf8_mixedGbkAndUtf8FilesDeduplicated();

private:
    /// 同一组输入分别用两种策略跑一遍，逐字节比对所有输出
    void assertStrategiesMatch(Fixture& fx, const std::vector<SourceFile>& files,
                               const DedupOptions& templateOpt);
};

// ══════════════════════ expand ══════════════════════

void TestDictDedup::expand_directoryRecursionAndExtensionFilter()
{
    Fixture fx;
    fx.writeLines(QStringLiteral("d/a.txt"), {QStringLiteral("1")});
    fx.writeLines(QStringLiteral("d/sub/b.txt"), {QStringLiteral("2")});
    fx.writeLines(QStringLiteral("d/sub/c.dic"), {QStringLiteral("3")});
    fx.writeLines(QStringLiteral("d/skip.bin"), {QStringLiteral("4")});
    fx.writeLines(QStringLiteral("d/noext"), {QStringLiteral("5")});

    const auto all = expandAll(utf8List({(fx.qroot() + "/d").toUtf8().constData()}));
    QStringList rels;
    for (const auto& f : all) {
        QString r = PathUtils::toQString(f.rel);
        r.replace(QLatin1Char('\\'), QLatin1Char('/')); // Windows 原生分隔符归一化
        rels << r;
    }
    // 递归 + 只取 .txt/.dic/.lst/.list；目录内按路径字典序
    QCOMPARE(rels, QStringList({QStringLiteral("a.txt"), QStringLiteral("sub/b.txt"),
                                QStringLiteral("sub/c.dic")}));

    const auto noFilter =
        expandAll(utf8List({(fx.qroot() + "/d").toUtf8().constData()}), true, false);
    QCOMPARE(static_cast<int>(noFilter.size()), 5);
}

void TestDictDedup::expand_nonRecursiveStaysFlat()
{
    Fixture fx;
    fx.writeLines(QStringLiteral("d/a.txt"), {QStringLiteral("1")});
    fx.writeLines(QStringLiteral("d/sub/b.txt"), {QStringLiteral("2")});

    const auto flat = expandAll(utf8List({(fx.qroot() + "/d").toUtf8().constData()}), false, true);
    QCOMPARE(static_cast<int>(flat.size()), 1);
    QCOMPARE(PathUtils::toQString(flat[0].rel), QStringLiteral("a.txt"));
}

void TestDictDedup::expand_keepsInputOrderAcrossRoots()
{
    Fixture fx;
    fx.writeLines(QStringLiteral("z.txt"), {QStringLiteral("1")});
    fx.writeLines(QStringLiteral("a.txt"), {QStringLiteral("2")});
    // 不同根之间保持传入顺序（= UI 列表顺序）；大小相同时它决定优先级
    const auto files =
        expandAll(utf8List({(fx.qroot() + "/z.txt").toUtf8().constData(),
                            (fx.qroot() + "/a.txt").toUtf8().constData()}));
    QCOMPARE(static_cast<int>(files.size()), 2);
    QCOMPARE(fileNameOf(PathUtils::toQString(files[0].src)), QStringLiteral("z.txt"));
    QCOMPARE(fileNameOf(PathUtils::toQString(files[1].src)), QStringLiteral("a.txt"));
}

void TestDictDedup::expand_dropsDuplicatePaths()
{
    Fixture fx;
    const QString a = fx.writeLines(QStringLiteral("a.txt"), {QStringLiteral("1")});
    std::vector<QString> warnings;
    const auto files =
        expandAll(utf8List({a.toUtf8().constData(), a.toUtf8().constData()}), true, true,
                  &warnings);
    QCOMPARE(static_cast<int>(files.size()), 1);
    QCOMPARE(static_cast<int>(warnings.size()), 1);
    QVERIFY(warnings[0].contains(QStringLiteral("重复")));
}

// ══════════════════════ 多文件去重 ══════════════════════

void TestDictDedup::multiFile_preferLargerKeepsDuplicatesInLargestFile()
{
    Fixture fx;
    // a 更大（长行），b 更小；b 的 "shared" 在 a 里也有
    const QString a = fx.writeLines(QStringLiteral("a.txt"),
                                    {QStringLiteral("only-a-longer-line"),
                                     QStringLiteral("shared")});
    const QString b = fx.writeLines(QStringLiteral("b.txt"), {QStringLiteral("shared"),
                                                             QStringLiteral("only-b")});
    QVERIFY(QFileInfo(a).size() > QFileInfo(b).size());

    const auto files = expandAll(utf8List({a.toUtf8().constData(), b.toUtf8().constData()}));
    auto opt = baseOptions(fx);
    opt.policy = KeepPolicy::PreferLarger;

    const auto rep = DedupEngine::run(files, {}, opt);
    QVERIFY2(rep.ok, qPrintable(rep.error));
    QCOMPARE(rep.results.size(), std::size_t(2));

    const QString outA = fx.qroot() + QStringLiteral("/out/a.txt");
    const QString outB = fx.qroot() + QStringLiteral("/out/b.txt");
    QCOMPARE(fx.readLines(outA),
             QStringList({QStringLiteral("only-a-longer-line"), QStringLiteral("shared")}));
    QCOMPARE(fx.readLines(outB), QStringList({QStringLiteral("only-b")}));
    QCOMPARE(rep.keptLines, std::uint64_t(3));
    QCOMPARE(rep.removedLines, std::uint64_t(1));
}

void TestDictDedup::multiFile_preferSmallerMovesDuplicatesToSmallest()
{
    Fixture fx;
    // a 用长行保证更大，b 更小；PreferSmaller 下 b 先处理并保留 shared
    const QString a = fx.writeLines(QStringLiteral("a.txt"),
                                    {QStringLiteral("only-a-longer-line"),
                                     QStringLiteral("shared")});
    const QString b = fx.writeLines(QStringLiteral("b.txt"), {QStringLiteral("shared"),
                                                             QStringLiteral("only-b")});

    const auto files = expandAll(utf8List({a.toUtf8().constData(), b.toUtf8().constData()}));
    auto opt = baseOptions(fx);
    opt.policy = KeepPolicy::PreferSmaller;

    const auto rep = DedupEngine::run(files, {}, opt);
    QVERIFY2(rep.ok, qPrintable(rep.error));
    // 这次轮到 b 保留 shared，a 里那一行被删掉
    QCOMPARE(fx.readLines(fx.qroot() + QStringLiteral("/out/a.txt")),
             QStringList({QStringLiteral("only-a-longer-line")}));
    QCOMPARE(fx.readLines(fx.qroot() + QStringLiteral("/out/b.txt")),
             QStringList({QStringLiteral("shared"), QStringLiteral("only-b")}));
    QCOMPARE(rep.keptLines, std::uint64_t(3));
}

void TestDictDedup::multiFile_resultIsSubsequenceOfSource()
{
    Fixture fx;
    // 每行都有重复，检查每个结果都严格是源的子序列
    const QString a = fx.writeLines(QStringLiteral("a.txt"),
                                    {QStringLiteral("1"), QStringLiteral("2"), QStringLiteral("1"),
                                     QStringLiteral("3"), QStringLiteral("2")});
    const QString b = fx.writeLines(QStringLiteral("b.txt"),
                                    {QStringLiteral("2"), QStringLiteral("3"), QStringLiteral("4"),
                                     QStringLiteral("4"), QStringLiteral("1")});

    const auto files = expandAll(utf8List({a.toUtf8().constData(), b.toUtf8().constData()}));
    for (Strategy s : {Strategy::Memory, Strategy::External}) {
        auto opt = baseOptions(fx, QStringLiteral("out_") + QString::number(int(s)));
        opt.strategy = s;
        const auto rep = DedupEngine::run(files, {}, opt);
        QVERIFY2(rep.ok, qPrintable(rep.error));
        for (int i = 0; i < rep.results.size(); ++i) {
            const QStringList src = fx.readLines(PathUtils::toQString(files[i].src));
            const QStringList out = fx.readLines(rep.results[i].outputPath);
            QVERIFY2(isSubsequence(src, out),
                     qPrintable(QStringLiteral("策略 %1：%2 不是 %3 的子序列")
                                    .arg(int(s))
                                    .arg(rep.results[i].outputPath,
                                         PathUtils::toQString(files[i].src))));
        }
    }
}

void TestDictDedup::multiFile_sourceFilesUntouched()
{
    Fixture fx;
    const QString a = fx.writeLines(QStringLiteral("a.txt"),
                                    {QStringLiteral("1"), QStringLiteral("2")});
    const QString b = fx.writeLines(QStringLiteral("b.txt"), {QStringLiteral("2")});
    const QByteArray beforeA = fx.readBytes(a);
    const QByteArray beforeB = fx.readBytes(b);

    const auto files = expandAll(utf8List({a.toUtf8().constData(), b.toUtf8().constData()}));
    const auto rep = DedupEngine::run(files, {}, baseOptions(fx));
    QVERIFY2(rep.ok, qPrintable(rep.error));

    QCOMPARE(fx.readBytes(a), beforeA);
    QCOMPARE(fx.readBytes(b), beforeB);
    // 结果也不能落在源目录里
    QCOMPARE(fx.listing(), QStringList({QStringLiteral("a.txt"), QStringLiteral("b.txt")}));
}

void TestDictDedup::multiFile_tiesKeepSelectionOrder()
{
    Fixture fx;
    // 两个文件大小完全相同（各 1 行），"x" 同时存在 → 应保留列表里第一个
    const QString first = fx.writeLines(QStringLiteral("first.txt"), {QStringLiteral("x")});
    const QString second = fx.writeLines(QStringLiteral("second.txt"), {QStringLiteral("x")});

    const auto files =
        expandAll(utf8List({first.toUtf8().constData(), second.toUtf8().constData()}));
    auto opt = baseOptions(fx);
    opt.policy = KeepPolicy::PreferLarger; // 大小相同 → 排序是稳定的
    const auto rep = DedupEngine::run(files, {}, opt);
    QVERIFY2(rep.ok, qPrintable(rep.error));
    QCOMPARE(fx.readLines(fx.qroot() + QStringLiteral("/out/first.txt")),
             QStringList({QStringLiteral("x")}));
    QCOMPARE(fx.readLines(fx.qroot() + QStringLiteral("/out/second.txt")), QStringList());
}

void TestDictDedup::multiFile_nameConflictGetsSuffix()
{
    Fixture fx;
    // 两个不同根下都有 a.txt → 结果同名，必须自动改名而不是互相覆盖
    const QString a = fx.writeLines(QStringLiteral("d1/a.txt"), {QStringLiteral("1")});
    const QString b = fx.writeLines(QStringLiteral("d2/a.txt"), {QStringLiteral("2")});

    const auto files = expandAll(utf8List({(fx.qroot() + "/d1").toUtf8().constData(),
                                           (fx.qroot() + "/d2").toUtf8().constData()}));
    const auto rep = DedupEngine::run(files, {}, baseOptions(fx));
    QVERIFY2(rep.ok, qPrintable(rep.error));
    QCOMPARE(static_cast<int>(rep.warnings.size()), 1);

    const QStringList outNames = fx.listing(QStringLiteral("out"));
    QCOMPARE(outNames.size(), 2);
    QVERIFY(outNames.contains(QStringLiteral("a.txt")));
    QVERIFY(outNames.contains(QStringLiteral("a (2).txt")));
    // 两个内容都保住了
    QCOMPARE(fx.readLines(fx.qroot() + QStringLiteral("/out/a.txt")),
             QStringList({QStringLiteral("1")}));
    QCOMPARE(fx.readLines(fx.qroot() + QStringLiteral("/out/a (2).txt")),
             QStringList({QStringLiteral("2")}));
}

void TestDictDedup::multiFile_directoryStructureIsPreserved()
{
    Fixture fx;
    fx.writeLines(QStringLiteral("d/top.txt"), {QStringLiteral("a")});
    fx.writeLines(QStringLiteral("d/sub/deep.txt"), {QStringLiteral("b")});

    const auto files = expandAll(utf8List({(fx.qroot() + "/d").toUtf8().constData()}));
    const auto rep = DedupEngine::run(files, {}, baseOptions(fx));
    QVERIFY2(rep.ok, qPrintable(rep.error));
    QCOMPARE(fx.listing(QStringLiteral("out")), QStringList({QStringLiteral("top.txt")}));
    QCOMPARE(fx.listing(QStringLiteral("out/sub")), QStringList({QStringLiteral("deep.txt")}));
}

void TestDictDedup::multiFile_sameContentInAllFiles()
{
    Fixture fx;
    const QString a = fx.writeLines(QStringLiteral("a.txt"),
                                    {QStringLiteral("1"), QStringLiteral("2")});
    const QString b = fx.writeLines(QStringLiteral("b.txt"),
                                    {QStringLiteral("1"), QStringLiteral("2")});
    const auto files = expandAll(utf8List({a.toUtf8().constData(), b.toUtf8().constData()}));
    const auto rep = DedupEngine::run(files, {}, baseOptions(fx));
    QVERIFY2(rep.ok, qPrintable(rep.error));
    QCOMPARE(rep.keptLines, std::uint64_t(2));
    QCOMPARE(rep.removedLines, std::uint64_t(2));
    QCOMPARE(fx.readLines(fx.qroot() + QStringLiteral("/out/a.txt")),
             QStringList({QStringLiteral("1"), QStringLiteral("2")}));
    QCOMPARE(fx.readLines(fx.qroot() + QStringLiteral("/out/b.txt")), QStringList());
}

// ══════════════════════ 两策略等价 ══════════════════════

void TestDictDedup::assertStrategiesMatch(Fixture& fx, const std::vector<SourceFile>& files,
                                          const DedupOptions& templateOpt)
{
    DedupOptions mem = templateOpt;
    mem.strategy = Strategy::Memory;
    mem.outputDir = templateOpt.outputDir / "mem";
    const auto repMem = DedupEngine::run(files, {}, mem);
    QVERIFY2(repMem.ok, qPrintable(repMem.error));

    DedupOptions ext = templateOpt;
    ext.strategy = Strategy::External;
    ext.outputDir = templateOpt.outputDir / "ext";
    const auto repExt = DedupEngine::run(files, {}, ext);
    QVERIFY2(repExt.ok, qPrintable(repExt.error));

    QCOMPARE(repMem.results.size(), repExt.results.size());
    QCOMPARE(repMem.keptLines, repExt.keptLines);
    QCOMPARE(repMem.removedLines, repExt.removedLines);
    for (std::size_t i = 0; i < repMem.results.size(); ++i) {
        QCOMPARE(fileNameOf(repMem.results[i].outputPath), fileNameOf(repExt.results[i].outputPath));
        QCOMPARE(repMem.results[i].kept, repExt.results[i].kept);
        // 逐字节比对，而不是比行数（行数对但内容不同是最难发现的 bug）
        QCOMPARE(fx.readBytes(repMem.results[i].outputPath),
                 fx.readBytes(repExt.results[i].outputPath));
    }
    // 临时目录必须清干净
    QVERIFY2(!QFileInfo::exists(PathUtils::toQString(ext.outputDir / ".dicttool_tmp")),
             "磁盘排序的临时目录没有被清理");
}

void TestDictDedup::strategies_produceByteIdenticalResults()
{
    Fixture fx;
    const QString a = fx.writeLines(QStringLiteral("a.txt"),
                                    {QStringLiteral("1"), QStringLiteral("2"),
                                     QStringLiteral("3"), QStringLiteral("2"),
                                     QStringLiteral("1")});
    const QString b = fx.writeLines(QStringLiteral("b.txt"),
                                    {QStringLiteral("3"), QStringLiteral("4"),
                                     QStringLiteral("1"), QStringLiteral("4")});
    const QString c = fx.writeLines(QStringLiteral("c.txt"),
                                    {QStringLiteral("5"), QStringLiteral("3")});

    const auto files = expandAll(utf8List({a.toUtf8().constData(), b.toUtf8().constData(),
                                           c.toUtf8().constData()}));
    auto opt = baseOptions(fx);
    opt.memoryBudgetBytes = 256u << 20;
    for (KeepPolicy p : {KeepPolicy::PreferLarger, KeepPolicy::PreferSmaller})
        assertStrategiesMatch(fx, files, [&] { auto o = opt; o.policy = p; return o; }());
}

void TestDictDedup::strategies_largeInputWithRealSpilling()
{
    Fixture fx;
    // 20000+ 行，超过 ExternalSorter 的 4096 条/块下限 → 真正溢写多个 run 再归并
    QStringList bigA, bigB;
    for (int i = 0; i < 20000; ++i) {
        const QString p = QStringLiteral("pw-%1").arg(i);
        bigA << p;
        bigB << p << QStringLiteral("extra-%1").arg(i);
    }
    const QString a = fx.writeLines(QStringLiteral("a.txt"), bigA);
    const QString b = fx.writeLines(QStringLiteral("b.txt"), bigB);

    const auto files = expandAll(utf8List({a.toUtf8().constData(), b.toUtf8().constData()}));
    auto opt = baseOptions(fx);
    opt.memoryBudgetBytes = 256u << 20;
    assertStrategiesMatch(fx, files, opt);

    // 独立复核一遍计数：a 全部保留（20000），b 全被削掉
    auto memOpt = opt;
    memOpt.outputDir = opt.outputDir / "check";
    const auto rep = DedupEngine::run(files, {}, memOpt);
    QVERIFY2(rep.ok, qPrintable(rep.error));
    QCOMPARE(rep.totalLines, std::uint64_t(60000));
    QCOMPARE(rep.keptLines, std::uint64_t(40000));
}

// ══════════════════════ 参考去重 ══════════════════════

void TestDictDedup::reference_removesHitsAndKeepsOrder()
{
    Fixture fx;
    const QString ref = fx.writeLines(QStringLiteral("ref.txt"),
                                      {QStringLiteral("c"), QStringLiteral("a")});
    const QString t1 = fx.writeLines(QStringLiteral("t1.txt"),
                                     {QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")});
    const QString t2 = fx.writeLines(QStringLiteral("t2.txt"), {QStringLiteral("d")});

    const auto files =
        expandAll(utf8List({t1.toUtf8().constData(), t2.toUtf8().constData()}));
    const auto refs = expandAll(utf8List({ref.toUtf8().constData()}));
    auto opt = baseOptions(fx);
    opt.mode = DedupMode::Reference;

    const auto rep = DedupEngine::run(files, refs, opt);
    QVERIFY2(rep.ok, qPrintable(rep.error));
    QCOMPARE(fx.readLines(fx.qroot() + QStringLiteral("/out/t1.txt")),
             QStringList({QStringLiteral("b")}));
    QCOMPARE(fx.readLines(fx.qroot() + QStringLiteral("/out/t2.txt")),
             QStringList({QStringLiteral("d")}));
}

void TestDictDedup::reference_doesNotDedupeTargetsAgainstEachOther()
{
    Fixture fx;
    // 参考去重的语义是「剔除参考命中的行」，目标之间**不**互相去重：
    // 两个目标都有的 "z" 会各留一份。这是刻意的，不是漏判。
    const QString ref = fx.writeLines(QStringLiteral("ref.txt"), {QStringLiteral("hit")});
    const QString t1 = fx.writeLines(QStringLiteral("t1.txt"),
                                     {QStringLiteral("z"), QStringLiteral("hit")});
    const QString t2 = fx.writeLines(QStringLiteral("t2.txt"),
                                     {QStringLiteral("z"), QStringLiteral("other")});

    const auto files = expandAll(utf8List({t1.toUtf8().constData(), t2.toUtf8().constData()}));
    const auto refs = expandAll(utf8List({ref.toUtf8().constData()}));
    auto opt = baseOptions(fx);
    opt.mode = DedupMode::Reference;

    const auto rep = DedupEngine::run(files, refs, opt);
    QVERIFY2(rep.ok, qPrintable(rep.error));
    QCOMPARE(fx.readLines(fx.qroot() + QStringLiteral("/out/t1.txt")),
             QStringList({QStringLiteral("z")}));
    QCOMPARE(fx.readLines(fx.qroot() + QStringLiteral("/out/t2.txt")),
             QStringList({QStringLiteral("z"), QStringLiteral("other")}));
    QCOMPARE(rep.keptLines, std::uint64_t(3));
}

void TestDictDedup::reference_requiresReferenceFiles()
{
    Fixture fx;
    const QString t = fx.writeLines(QStringLiteral("t.txt"), {QStringLiteral("1")});
    const auto files = expandAll(utf8List({t.toUtf8().constData()}));
    auto opt = baseOptions(fx);
    opt.mode = DedupMode::Reference;
    const auto rep = DedupEngine::run(files, {}, opt);
    QVERIFY(!rep.ok);
    QVERIFY(rep.error.contains(QStringLiteral("参考")));
}

// ══════════════════════ 合并 ══════════════════════

void TestDictDedup::merge_singleFileInProcessingOrder()
{
    Fixture fx;
    const QString a = fx.writeLines(QStringLiteral("a.txt"),
                                    {QStringLiteral("only-a"), QStringLiteral("shared")});
    const QString b = fx.writeLines(QStringLiteral("b.txt"), {QStringLiteral("shared"),
                                                             QStringLiteral("only-b")});
    const auto files = expandAll(utf8List({a.toUtf8().constData(), b.toUtf8().constData()}));
    auto opt = baseOptions(fx);
    opt.mergeToSingle = true;

    const auto rep = DedupEngine::run(files, {}, opt);
    QVERIFY2(rep.ok, qPrintable(rep.error));
    QVERIFY(!rep.mergedOutput.empty());
    QCOMPARE(fileNameOf(PathUtils::toQString(rep.mergedOutput)), QStringLiteral("合并去重.txt"));
    // 内容 = 按处理顺序拼接（a 大 → a 先）
    QCOMPARE(fx.readLines(fx.qroot() + QStringLiteral("/out/合并去重.txt")),
             QStringList({QStringLiteral("only-a"), QStringLiteral("shared"),
                          QStringLiteral("only-b")}));
    // 勾了合并就不再产出逐文件结果
    QCOMPARE(fx.listing(QStringLiteral("out")).size(), 1);
}

void TestDictDedup::merge_isDisabledForInPlace()
{
    Fixture fx;
    const QString a = fx.writeLines(QStringLiteral("a.txt"), {QStringLiteral("1")});
    const auto files = expandAll(utf8List({a.toUtf8().constData()}));
    auto opt = baseOptions(fx);
    opt.writeTarget = WriteTarget::InPlace;
    opt.mergeToSingle = true; // 非法组合：引擎要兜底关掉

    const auto rep = DedupEngine::run(files, {}, opt);
    QVERIFY2(rep.ok, qPrintable(rep.error));
    QVERIFY(rep.mergedOutput.empty());
    QVERIFY2(!QFileInfo::exists(fx.qroot() + QStringLiteral("/out/合并去重.txt")),
             "覆盖原文件模式下不应产出合并文件");
}

// ══════════════════════ 覆盖原文件 ══════════════════════

void TestDictDedup::inPlace_overwritesSourceAndLeavesNoPart()
{
    Fixture fx;
    const QString a = fx.writeLines(QStringLiteral("a.txt"),
                                    {QStringLiteral("1"), QStringLiteral("2"),
                                     QStringLiteral("1")});
    const QString b = fx.writeLines(QStringLiteral("b.txt"),
                                    {QStringLiteral("1"), QStringLiteral("3")});
    const auto files = expandAll(utf8List({a.toUtf8().constData(), b.toUtf8().constData()}));
    auto opt = baseOptions(fx);
    opt.writeTarget = WriteTarget::InPlace;

    const auto rep = DedupEngine::run(files, {}, opt);
    QVERIFY2(rep.ok, qPrintable(rep.error));
    // a 更大 → 归 a；b 保留 3
    QCOMPARE(fx.readLines(a), QStringList({QStringLiteral("1"), QStringLiteral("2")}));
    QCOMPARE(fx.readLines(b), QStringList({QStringLiteral("3")}));
    // 没有任何 .part 残留
    const QStringList left = fx.listing();
    for (const auto& n : left)
        QVERIFY2(!n.endsWith(QStringLiteral(".part")), qPrintable(n));
    // 也不会顺带建输出目录
    QVERIFY(!QFileInfo::exists(fx.qroot() + QStringLiteral("/out")));
}

void TestDictDedup::inPlace_cancelLeavesSourceIntact()
{
    Fixture fx;
    const QString a = fx.writeLines(QStringLiteral("a.txt"),
                                    {QStringLiteral("1"), QStringLiteral("2"),
                                     QStringLiteral("1")});
    const QByteArray before = fx.readBytes(a);
    const auto files = expandAll(utf8List({a.toUtf8().constData()}));
    auto opt = baseOptions(fx);
    opt.writeTarget = WriteTarget::InPlace;

    const auto rep = DedupEngine::run(files, {}, opt, {}, []() { return true; });
    QVERIFY(rep.cancelled);

    // 真正的不变量不是"源文件一定没变"（第一个文件可能已经完整落盘了），
    // 而是"源文件绝不可能是被截断的半成品"：要么原样，要么是一个完整合法结果。
    const QByteArray after = fx.readBytes(a);
    const QByteArray validResult("1\n2\n");
    QVERIFY2(after == before || after == validResult,
             qPrintable(QStringLiteral("覆盖原文件被取消时出现了截断：%1").arg(QString(after))));
    // 无论如何都不留 .part
    for (const auto& n : fx.listing())
        QVERIFY(!n.endsWith(QStringLiteral(".part")));
}

// ══════════════════════ 取消 ══════════════════════

void TestDictDedup::cancel_returnsCancelledAndLeavesNoPartFiles()
{
    Fixture fx;
    const QString a = fx.writeLines(QStringLiteral("a.txt"),
                                    {QStringLiteral("1"), QStringLiteral("2")});
    const QString b = fx.writeLines(QStringLiteral("b.txt"), {QStringLiteral("3")});
    const auto files = expandAll(utf8List({a.toUtf8().constData(), b.toUtf8().constData()}));
    const QByteArray beforeA = fx.readBytes(a);

    for (Strategy s : {Strategy::Memory, Strategy::External}) {
        auto opt = baseOptions(fx, QStringLiteral("cancel_") + QString::number(int(s)));
        opt.strategy = s;
        const auto rep = DedupEngine::run(files, {}, opt, {}, []() { return true; });
        QVERIFY(rep.cancelled);
        QVERIFY(!rep.ok);
        // 源文件不动，且不留半成品
        QCOMPARE(fx.readBytes(a), beforeA);
        const QStringList left = fx.listing(QStringLiteral("cancel_") + QString::number(int(s)));
        for (const auto& n : left)
            QVERIFY2(!n.endsWith(QStringLiteral(".part")), qPrintable(n));
    }
}

// ══════════════════════ 规范化 ══════════════════════

void TestDictDedup::normalize_trimBlankCollapsesButKeepsOriginalBytes()
{
    Fixture fx;
    const QString a = fx.writeLines(QStringLiteral("a.txt"),
                                    {QStringLiteral("  pw  "), QStringLiteral("pw")});
    auto opt = baseOptions(fx);
    opt.normalize = Normalize::TrimBlank;

    const auto rep = DedupEngine::run(expandAll(utf8List({a.toUtf8().constData()})), {}, opt);
    QVERIFY2(rep.ok, qPrintable(rep.error));
    // 判重时去掉了首尾空白 → 只留第一行；写出的仍是原始字节（带空格）
    QCOMPARE(fx.readLines(fx.qroot() + QStringLiteral("/out/a.txt")),
             QStringList({QStringLiteral("  pw  ")}));
}

void TestDictDedup::normalize_lowerCaseCollapsesButKeepsOriginalBytes()
{
    Fixture fx;
    const QString a = fx.writeLines(QStringLiteral("a.txt"),
                                    {QStringLiteral("ABC"), QStringLiteral("abc"),
                                     QStringLiteral("AbC")});
    auto opt = baseOptions(fx);
    opt.normalize = Normalize::LowerCase;

    const auto rep = DedupEngine::run(expandAll(utf8List({a.toUtf8().constData()})), {}, opt);
    QVERIFY2(rep.ok, qPrintable(rep.error));
    QCOMPARE(fx.readLines(fx.qroot() + QStringLiteral("/out/a.txt")),
             QStringList({QStringLiteral("ABC")}));
}

// ══════════════════════ 空行 ══════════════════════

void TestDictDedup::skipEmptyLines_dropsBlanksAndCountsThem()
{
    Fixture fx;
    const QString a = fx.writeLines(QStringLiteral("a.txt"),
                                    {QStringLiteral("1"), QString(), QStringLiteral("2")});
    auto opt = baseOptions(fx);
    opt.skipEmptyLines = true;

    const auto rep = DedupEngine::run(expandAll(utf8List({a.toUtf8().constData()})), {}, opt);
    QVERIFY2(rep.ok, qPrintable(rep.error));
    QCOMPARE(fx.readLines(fx.qroot() + QStringLiteral("/out/a.txt")).size(), 2);
    QCOMPARE(rep.totalLines, std::uint64_t(3));    // 含空行
    QCOMPARE(rep.keptLines, std::uint64_t(2));
    QCOMPARE(rep.removedLines, std::uint64_t(1)); // 空行算作被剔除
}

// ══════════════════════ 估算与选型 ══════════════════════

void TestDictDedup::estimate_autoPicksMemoryWhenItFits()
{
    Fixture fx;
    const QString a = fx.writeLines(QStringLiteral("a.txt"), {QStringLiteral("1")});
    const auto files = expandAll(utf8List({a.toUtf8().constData()}));
    auto opt = baseOptions(fx);
    opt.strategy = Strategy::Auto;
    const Estimate est = DedupEngine::estimate(files, opt, 256u << 20);
    QCOMPARE(int(est.strategy), int(Strategy::Memory));
    QVERIFY(est.estimatedLines > 0);
    QVERIFY(est.memoryBytes > 0);
}

void TestDictDedup::estimate_autoPicksExternalWhenItDoesNotFit()
{
    Fixture fx;
    const QString a = fx.writeLines(QStringLiteral("a.txt"), {QStringLiteral("1")});
    const auto files = expandAll(utf8List({a.toUtf8().constData()}));
    auto opt = baseOptions(fx);
    opt.strategy = Strategy::Auto;
    // 预算只给 1 MiB：1 行的数据根本装得下，所以要先确认预算下限不是 0，
    // 再用一个装不下的大数据验证选型
    const Estimate small = DedupEngine::estimate(files, opt, 1u << 20);
    QCOMPARE(int(small.strategy), int(Strategy::Memory));

    Estimate fake;
    fake.memoryPathBytes = 10ull << 30; // 10 GiB
    fake.budgetBytes = 1ull << 30;      // 1 GiB
    QCOMPARE(int(DedupEngine::resolveStrategy(Strategy::Auto, fake)),
             int(Strategy::External));
    // 显式指定时不做自动切换
    QCOMPARE(int(DedupEngine::resolveStrategy(Strategy::Memory, fake)), int(Strategy::Memory));
    QCOMPARE(int(DedupEngine::resolveStrategy(Strategy::External, fake)),
             int(Strategy::External));
}

void TestDictDedup::estimate_memoryBudgetIsSane()
{
    const std::size_t b = DedupEngine::defaultMemoryBudget();
    QVERIFY(b >= (256ull << 20)); // 不低于 256 MiB
    QVERIFY(b <= (8ull << 30));   // 不高于 8 GiB
}

void TestDictDedup::estimate_samplesLineLength()
{
    Fixture fx;
    // 每行 4 字节 "abcd\n"：平均行长应接近 5（含分隔符）
    QStringList lines;
    for (int i = 0; i < 100; ++i)
        lines << QStringLiteral("abcd");
    const QString a = fx.writeLines(QStringLiteral("a.txt"), lines);
    const auto files = expandAll(utf8List({a.toUtf8().constData()}));
    const Estimate est = DedupEngine::estimate(files, baseOptions(fx), 256u << 20);
    QVERIFY2(est.avgLineBytes > 4.5 && est.avgLineBytes < 5.5,
             qPrintable(QStringLiteral("平均行长 = %1").arg(est.avgLineBytes)));
    QCOMPARE(est.estimatedLines, std::uint64_t(100));
}

// ══════════════════════ 参数校验 ══════════════════════

void TestDictDedup::run_rejectsEmptyInputs()
{
    Fixture fx;
    auto opt = baseOptions(fx);
    QVERIFY(!DedupEngine::run({}, {}, opt).ok);

    const QString a = fx.writeLines(QStringLiteral("a.txt"), {QStringLiteral("1")});
    const auto files = expandAll(utf8List({a.toUtf8().constData()}));

    DedupOptions noDir = opt;
    noDir.outputDir.clear();
    const auto rep = DedupEngine::run(files, {}, noDir);
    QVERIFY(!rep.ok);
    QVERIFY(rep.error.contains(QStringLiteral("输出目录")));
}

// ══════════════════════ 合并文件名净化（S-1） ══════════════════════

void TestDictDedup::run_rejectsUnsafeMergedFileName()
{
    Fixture fx;
    const QString a = fx.writeLines(QStringLiteral("a.txt"),
                                    {QStringLiteral("1"), QStringLiteral("2")});
    const auto files = expandAll(utf8List({a.toUtf8().constData()}));

    // 非法名：目录穿越 / 子目录 / 盘符 / 空名 → 引擎入口直接拒绝
    for (const QString& bad :
         {QStringLiteral("../evil.txt"), QStringLiteral("sub/x.txt"),
          QStringLiteral("C:/evil.txt"), QStringLiteral(".."),
          QStringLiteral("a..b.txt")}) {
        auto opt = baseOptions(fx);
        opt.mergeToSingle = true;
        opt.mergedFileName = std::filesystem::path(bad.toStdWString());
        const auto rep = DedupEngine::run(files, {}, opt);
        QVERIFY2(!rep.ok, qPrintable(bad));
        QVERIFY2(rep.error.contains(QStringLiteral("合并文件名")),
                 qPrintable(bad + QStringLiteral(": ") + rep.error));
    }

    // 合法名照常通过（含中文默认名与带空格圆点名）
    for (const QString& good :
         {QStringLiteral("合并去重.txt"), QStringLiteral("m.txt"),
          QStringLiteral("out (2).txt")}) {
        auto opt = baseOptions(fx);
        opt.mergeToSingle = true;
        opt.mergedFileName = std::filesystem::path(good.toStdWString());
        const auto rep = DedupEngine::run(files, {}, opt);
        QVERIFY2(rep.ok, qPrintable(good + QStringLiteral(": ") + rep.error));
        QVERIFY2(QFileInfo::exists(fx.qroot() + QStringLiteral("/out/") + good),
                 qPrintable(good));
    }
}

void TestDictDedup::autoToUtf8_mixedGbkAndUtf8FilesDeduplicated()
{
    Fixture fx;
    // 文件 1：GBK 编码，含 "湖123"（\xBA\xFE123）与长行（使其成为大文件）
    const QByteArray gbkContent = "\xBA\xFE" "123\nfirst_only_long_text\n";
    fx.writeRawBytes(QStringLiteral("f1.txt"), gbkContent);

    // 文件 2：UTF-8 编码，含 "湖123"（\xE6\xB9\x96123）与 "second"
    const QByteArray utf8Content = "\xE6\xB9\x96" "123\nsecond\n";
    fx.writeRawBytes(QStringLiteral("f2.txt"), utf8Content);

    const auto files = DedupEngine::expand({fx.qroot().toStdString()}, false, true);
    QCOMPARE(files.size(), std::size_t(2));

    // 1. autoToUtf8 = true（默认开启）：两文件中的 "湖123" 被正确识别去重
    {
        auto opt = baseOptions(fx);
        opt.autoToUtf8 = true;
        opt.strategy = Strategy::Memory;
        const auto rep = DedupEngine::run(files, {}, opt);
        QVERIFY2(rep.ok, qPrintable(rep.error));
        QCOMPARE(rep.totalLines, std::uint64_t(4));
        QCOMPARE(rep.keptLines, std::uint64_t(3));
        QCOMPARE(rep.removedLines, std::uint64_t(1));

        // 验证输出文件内容已全部转为 UTF-8
        const QString out1 = fx.qroot() + QStringLiteral("/out/f1.txt");
        const QByteArray b1 = fx.readBytes(out1);
        QVERIFY(b1.contains("\xE6\xB9\x96" "123")); // 原 GBK 的 "湖" 已转为 UTF-8
        QVERIFY(!b1.contains("\xBA\xFE"));

        // 验证小文件中的重复项被剔除
        const QString out2 = fx.qroot() + QStringLiteral("/out/f2.txt");
        const QByteArray b2 = fx.readBytes(out2);
        QVERIFY(!b2.contains("\xE6\xB9\x96" "123"));
        QVERIFY(b2.contains("second"));
    }

    // 2. autoToUtf8 = false：按原始字节流比对，GBK 与 UTF-8 字节不一致，无法去重
    {
        auto opt = baseOptions(fx);
        opt.autoToUtf8 = false;
        opt.strategy = Strategy::Memory;
        const auto rep = DedupEngine::run(files, {}, opt);
        QVERIFY2(rep.ok, qPrintable(rep.error));
        QCOMPARE(rep.totalLines, std::uint64_t(4));
        QCOMPARE(rep.keptLines, std::uint64_t(4));
        QCOMPARE(rep.removedLines, std::uint64_t(0));
    }

    // 3. 磁盘模式（Strategy::External）与内存模式结果一致
    {
        auto opt = baseOptions(fx);
        opt.autoToUtf8 = true;
        opt.strategy = Strategy::External;
        const auto rep = DedupEngine::run(files, {}, opt);
        QVERIFY2(rep.ok, qPrintable(rep.error));
        QCOMPARE(rep.totalLines, std::uint64_t(4));
        QCOMPARE(rep.keptLines, std::uint64_t(3));
        QCOMPARE(rep.removedLines, std::uint64_t(1));
    }
}

QTEST_MAIN(TestDictDedup)
#include "test_dict_dedup.moc"