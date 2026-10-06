// 字典合并引擎测试（DictMergeEngine）— PLAN §8.2（15 项）
//
// 钉死三条语义：
//   1. 原样拼接：输出 == 各源按处理顺序逐行拼接（逐字节断言）；
//   2. 不去重不重排：跨文件重复行全保留，文件内顺序不变；
//   3. 保留空行：源里的空行出现在输出中（与去重页「跳过空行」不同，此处固定保留）。

#include "../src/dict/DictMerge.h"
#include "../src/dict/DictIo.h"
#include "../src/dict/DictLineReader.h"
#include "../src/utils/PathUtils.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtTest/QtTest>

#include <filesystem>
#include <string>
#include <vector>

using namespace wifitools;
namespace fs = std::filesystem;

namespace {

std::vector<std::string> utf8Inputs(std::initializer_list<QString> items)
{
    std::vector<std::string> v;
    for (const auto& s : items)
        v.push_back(s.toUtf8().toStdString());
    return v;
}

class Fixture {
public:
    Fixture() { Q_ASSERT(dir.isValid()); }
    QString qroot() const { return dir.path(); }
    fs::path root() const { return PathUtils::toPath(dir.path()); }

    QString write(const QString& rel, const QByteArray& content)
    {
        const QString full = qroot() + QLatin1Char('/') + rel;
        QDir().mkpath(QFileInfo(full).absolutePath());
        QFile f(full);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
            return {};
        f.write(content);
        f.close();
        return full;
    }
    QString writeText(const QString& rel, const QString& content)
    {
        return write(rel, content.toUtf8());
    }
    QByteArray readBytes(const QString& full) const
    {
        QFile f(full);
        if (!f.open(QIODevice::ReadOnly))
            return {};
        return f.readAll();
    }
    bool exists(const QString& full) const { return QFileInfo::exists(full); }
    QString outFile(const QString& outSub, const QString& name) const
    {
        return qroot() + QLatin1Char('/') + outSub + QLatin1Char('/') + name;
    }

private:
    QTemporaryDir dir;
};

MergeOptions baseOptions(const Fixture& fx, const QString& outSub = QStringLiteral("out"))
{
    MergeOptions o;
    o.outputDir = PathUtils::toPath(fx.qroot() + QLatin1Char('/') + outSub);
    return o;
}

std::vector<SourceFile> expandAll(const std::vector<std::string>& inputs,
                                  bool recursive = true, bool extFilter = true)
{
    return dictio::expand(inputs, recursive, extFilter, nullptr);
}

} // namespace

class TestDictMerge : public QObject
{
    Q_OBJECT

private slots:
    // ── 1/2/3 拼接语义 ─────────────────────────────────────────────
    void concat_isByteExact();
    void noDedupNoReorder_keepsDuplicates();
    void keepsEmptyLines();

    // ── 4/5 顺序 ───────────────────────────────────────────────────
    void order_followsSelectionOrder();
    void order_directorySortedByRelativePath();

    // ── 6/7 文件名 ─────────────────────────────────────────────────
    void singleFile_equalsCopy();
    void fileName_defaultAndCustom();

    // ── 8/9 校验 ───────────────────────────────────────────────────
    void validate_illegalFileNameRejected();
    void validate_emptyOutputDirRejected();

    // ── 10/11 源与覆盖 ─────────────────────────────────────────────
    void sources_stayByteIdentical();
    void existingResult_isOverwritten();

    // ── 12 取消 ────────────────────────────────────────────────────
    void cancel_removesPartAndLeavesNothing();

    // ── 13/14/15 内容 ──────────────────────────────────────────────
    void newlines_crlfToLfWithSingleTrailing();
    void nulAndLongLine_preserved();
    void emptyFile_producesZeroByteOutput();
};

// ── 1/2/3 ────────────────────────────────────────────────────────────────

void TestDictMerge::concat_isByteExact()
{
    Fixture fx;
    const QString a = fx.write(QStringLiteral("a.txt"), QByteArray("a1\na2\n"));
    const QString b = fx.write(QStringLiteral("b.txt"), QByteArray("b1\n"));
    auto opt = baseOptions(fx);
    const auto rep = DictMergeEngine::run(expandAll(utf8Inputs({a, b})), opt);
    QVERIFY(rep.ok);
    QCOMPARE(fx.readBytes(fx.outFile(QStringLiteral("out"),
        QStringLiteral("合并字典.txt"))),
        QByteArray("a1\na2\nb1\n"));
    QCOMPARE(rep.totalLines, std::uint64_t(3));
    QCOMPARE(rep.items.size(), std::size_t(2));
}

void TestDictMerge::noDedupNoReorder_keepsDuplicates()
{
    Fixture fx;
    const QString a = fx.writeText(QStringLiteral("a.txt"), QStringLiteral("x\ny\nx\n"));
    const QString b = fx.writeText(QStringLiteral("b.txt"), QStringLiteral("x\nz\n"));
    auto opt = baseOptions(fx);
    const auto rep = DictMergeEngine::run(expandAll(utf8Inputs({a, b})), opt);
    QVERIFY(rep.ok);
    // 跨文件重复行全保留（x 出现 3 次），文件内顺序不变
    QCOMPARE(fx.readBytes(fx.outFile(QStringLiteral("out"),
        QStringLiteral("合并字典.txt"))),
        QByteArray("x\ny\nx\nx\nz\n"));
    QCOMPARE(rep.totalLines, std::uint64_t(5));
}

void TestDictMerge::keepsEmptyLines()
{
    Fixture fx;
    const QByteArray raw("a\n\nb\n\n");
    const QString a = fx.write(QStringLiteral("a.txt"), raw);
    auto opt = baseOptions(fx);
    const auto rep = DictMergeEngine::run(expandAll(utf8Inputs({a})), opt);
    QVERIFY(rep.ok);
    // 空行原样出现在输出中（与去重页「跳过空行」行为不同）
    QCOMPARE(fx.readBytes(fx.outFile(QStringLiteral("out"),
        QStringLiteral("合并字典.txt"))),
        raw);
}

// ── 4/5 ──────────────────────────────────────────────────────────────────

void TestDictMerge::order_followsSelectionOrder()
{
    Fixture fx;
    const QString a = fx.write(QStringLiteral("a.txt"), QByteArray("A1\n"));
    const QString b = fx.write(QStringLiteral("b.txt"), QByteArray("B1\nB2\n"));
    const QString outName = QStringLiteral("m.txt");

    auto opt1 = baseOptions(fx, QStringLiteral("out1"));
    opt1.mergedFileName = PathUtils::toPath(outName);
    QVERIFY(DictMergeEngine::run(expandAll(utf8Inputs({a, b})), opt1).ok);

    auto opt2 = baseOptions(fx, QStringLiteral("out2"));
    opt2.mergedFileName = PathUtils::toPath(outName);
    // 反向勾选 → 输出顺序随之反转
    QVERIFY(DictMergeEngine::run(expandAll(utf8Inputs({b, a})), opt2).ok);

    QCOMPARE(fx.readBytes(fx.outFile(QStringLiteral("out1"), outName)),
        QByteArray("A1\nB1\nB2\n"));
    QCOMPARE(fx.readBytes(fx.outFile(QStringLiteral("out2"), outName)),
        QByteArray("B1\nB2\nA1\n"));
}

void TestDictMerge::order_directorySortedByRelativePath()
{
    Fixture fx;
    fx.write(QStringLiteral("in/b.txt"), QByteArray("B1\nB2\n"));
    fx.write(QStringLiteral("in/a.txt"), QByteArray("A1\n"));
    fx.write(QStringLiteral("in/sub/c.txt"), QByteArray("C1\n"));
    auto opt = baseOptions(fx);
    const auto rep = DictMergeEngine::run(
        expandAll(utf8Inputs({fx.qroot() + QStringLiteral("/in")})), opt);
    QVERIFY(rep.ok);
    // 目录内按相对路径字典序：a.txt < b.txt < sub/c.txt
    QCOMPARE(fx.readBytes(fx.outFile(QStringLiteral("out"),
        QStringLiteral("合并字典.txt"))),
        QByteArray("A1\nB1\nB2\nC1\n"));
}

// ── 6/7 ──────────────────────────────────────────────────────────────────

void TestDictMerge::singleFile_equalsCopy()
{
    Fixture fx;
    const QByteArray raw("one\ntwo\nthree\n");
    const QString a = fx.write(QStringLiteral("a.txt"), raw);
    auto opt = baseOptions(fx);
    const auto rep = DictMergeEngine::run(expandAll(utf8Inputs({a})), opt);
    QVERIFY(rep.ok);
    QCOMPARE(fx.readBytes(fx.outFile(QStringLiteral("out"),
        QStringLiteral("合并字典.txt"))),
        raw);
}

void TestDictMerge::fileName_defaultAndCustom()
{
    Fixture fx;
    const QString a = fx.write(QStringLiteral("a.txt"), QByteArray("x\n"));

    // 默认名：不设 mergedFileName → 合并字典.txt
    auto optDef = baseOptions(fx, QStringLiteral("outDef"));
    const auto repDef = DictMergeEngine::run(expandAll(utf8Inputs({a})), optDef);
    QVERIFY(repDef.ok);
    QCOMPARE(PathUtils::toQString(repDef.output.filename()),
        QStringLiteral("合并字典.txt"));
    QVERIFY(fx.exists(fx.outFile(QStringLiteral("outDef"),
        QStringLiteral("合并字典.txt"))));

    // 改名生效
    auto optCustom = baseOptions(fx, QStringLiteral("outCustom"));
    optCustom.mergedFileName = PathUtils::toPath(QStringLiteral("mine.txt"));
    const auto repCustom = DictMergeEngine::run(expandAll(utf8Inputs({a})), optCustom);
    QVERIFY(repCustom.ok);
    QVERIFY(fx.exists(fx.outFile(QStringLiteral("outCustom"),
        QStringLiteral("mine.txt"))));
    QCOMPARE(fx.readBytes(fx.outFile(QStringLiteral("outCustom"),
        QStringLiteral("mine.txt"))),
        QByteArray("x\n"));
}

// ── 8/9 ──────────────────────────────────────────────────────────────────

void TestDictMerge::validate_illegalFileNameRejected()
{
    Fixture fx;
    const QString a = fx.writeText(QStringLiteral("a.txt"), QStringLiteral("x\n"));
    const auto files = expandAll(utf8Inputs({a}));
    for (const QString& bad :
         {QStringLiteral("a/b.txt"), QStringLiteral(".."),
          QStringLiteral("C:x"), QStringLiteral("sub\\x.txt")}) {
        MergeOptions opt = baseOptions(fx);
        opt.mergedFileName = PathUtils::toPath(bad);
        QVERIFY2(!DictMergeEngine::validate(opt).isEmpty(), qPrintable(bad));
        const auto rep = DictMergeEngine::run(files, opt);
        QVERIFY2(!rep.ok, qPrintable(bad));
    }
}

void TestDictMerge::validate_emptyOutputDirRejected()
{
    Fixture fx;
    const QString a = fx.writeText(QStringLiteral("a.txt"), QStringLiteral("x\n"));
    MergeOptions opt; // outputDir 为空
    QVERIFY(!DictMergeEngine::validate(opt).isEmpty());
    const auto rep = DictMergeEngine::run(expandAll(utf8Inputs({a})), opt);
    QVERIFY(!rep.ok);
}

// ── 10/11 ────────────────────────────────────────────────────────────────

void TestDictMerge::sources_stayByteIdentical()
{
    Fixture fx;
    const QByteArray rawA("keepA1\nkeepA2\n");
    const QByteArray rawB("keepB1\n");
    const QString a = fx.write(QStringLiteral("a.txt"), rawA);
    const QString b = fx.write(QStringLiteral("b.txt"), rawB);
    auto opt = baseOptions(fx);
    QVERIFY(DictMergeEngine::run(expandAll(utf8Inputs({a, b})), opt).ok);
    // 全部源字节级不变
    QCOMPARE(fx.readBytes(a), rawA);
    QCOMPARE(fx.readBytes(b), rawB);
}

void TestDictMerge::existingResult_isOverwritten()
{
    Fixture fx;
    const QString a = fx.write(QStringLiteral("a.txt"), QByteArray("NEW\n"));
    auto opt = baseOptions(fx);
    opt.mergedFileName = PathUtils::toPath(QStringLiteral("m.txt"));
    // 预置旧结果
    fx.write(QStringLiteral("out/m.txt"), QByteArray("OLD-OLD-OLD\n"));
    QVERIFY(DictMergeEngine::run(expandAll(utf8Inputs({a})), opt).ok);
    // 直接覆盖，字节级等于新内容
    QCOMPARE(fx.readBytes(fx.outFile(QStringLiteral("out"),
        QStringLiteral("m.txt"))),
        QByteArray("NEW\n"));
}

// ── 12 ───────────────────────────────────────────────────────────────────

void TestDictMerge::cancel_removesPartAndLeavesNothing()
{
    Fixture fx;
    QString content;
    content.reserve(20000 * 8);
    for (int i = 0; i < 20000; ++i)
        content += QStringLiteral("line%1\n").arg(i);
    const QString a = fx.writeText(QStringLiteral("a.txt"), content);
    auto opt = baseOptions(fx);
    opt.mergedFileName = PathUtils::toPath(QStringLiteral("m.txt"));
    const auto rep = DictMergeEngine::run(expandAll(utf8Inputs({a})), opt, {},
        []() { return true; });
    QVERIFY(rep.cancelled);
    QVERIFY(!rep.ok);
    // 无残留：既无结果文件，也无 .part
    QVERIFY(!fx.exists(fx.outFile(QStringLiteral("out"), QStringLiteral("m.txt"))));
    QVERIFY(!fx.exists(fx.outFile(QStringLiteral("out"), QStringLiteral("m.txt.part"))));
    // 源文件不变
    QCOMPARE(fx.readBytes(a), content.toUtf8());
}

// ── 13/14/15 ─────────────────────────────────────────────────────────────

void TestDictMerge::newlines_crlfToLfWithSingleTrailing()
{
    Fixture fx;
    // 首行 CRLF、无尾换行的末行 → 输出统一 LF，末尾恰好一个 \n
    const QString a = fx.write(QStringLiteral("a.txt"), QByteArray("a\r\nb"));
    auto opt = baseOptions(fx);
    QVERIFY(DictMergeEngine::run(expandAll(utf8Inputs({a})), opt).ok);
    const QByteArray out = fx.readBytes(fx.outFile(QStringLiteral("out"),
        QStringLiteral("合并字典.txt")));
    QCOMPARE(out, QByteArray("a\nb\n"));
    QVERIFY(!out.endsWith("\n\n"));
}

void TestDictMerge::nulAndLongLine_preserved()
{
    Fixture fx;
    QByteArray raw;
    raw.append("head\n");
    raw.append("ab");
    raw.append('\0');
    raw.append("cd\n");
    // 超长行（跨 DictLineReader 1 MiB 分块）原样保留
    const std::string big((1u << 20) + 123, 'X');
    raw.append(big.data(), static_cast<qsizetype>(big.size()));
    raw.append("\ntail\n");
    const QString a = fx.write(QStringLiteral("a.txt"), raw);
    auto opt = baseOptions(fx);
    const auto rep = DictMergeEngine::run(expandAll(utf8Inputs({a})), opt);
    QVERIFY(rep.ok);
    QCOMPARE(fx.readBytes(fx.outFile(QStringLiteral("out"),
        QStringLiteral("合并字典.txt"))),
        raw);
    QCOMPARE(rep.totalLines, std::uint64_t(4));
}

void TestDictMerge::emptyFile_producesZeroByteOutput()
{
    Fixture fx;
    const QString a = fx.write(QStringLiteral("empty.txt"), QByteArray());
    auto opt = baseOptions(fx);
    const auto rep = DictMergeEngine::run(expandAll(utf8Inputs({a})), opt);
    QVERIFY(rep.ok);
    QCOMPARE(rep.totalLines, std::uint64_t(0));
    const QString out = fx.outFile(QStringLiteral("out"),
        QStringLiteral("合并字典.txt"));
    QVERIFY(fx.exists(out));
    QCOMPARE(fx.readBytes(out).size(), 0);
}

QTEST_MAIN(TestDictMerge)
#include "test_dict_merge.moc"
