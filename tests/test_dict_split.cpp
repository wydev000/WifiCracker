// 字典拆分引擎测试（DictSplitEngine）— PLAN §8.2/§8.3（17 项）
//
// 钉死四条语义：
//   1. 行序不变：各片拼回 == 源（仅换行规范化差异）；
//   2. 按份数语义 perPart=ceil(total/partCount)，实际片数=ceil(total/perPart)
//      —— 9 行拆 4 份得 3 片（3/3/3）不是 4 片，保证每片等长；
//   3. 按大小语义：行边界断开，超长行独占一片 + 警告；
//   4. 空文件生成 1 个 0 字节分片；只写输出目录。

#include "../src/dict/DictSplit.h"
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
    QStringList readLines(const QString& full) const
    {
        QStringList out;
        DictLineReader r(PathUtils::toPath(full));
        while (auto l = r.next())
            out << QString::fromUtf8(l->data(), static_cast<qsizetype>(l->size()));
        return out;
    }
    bool exists(const QString& full) const { return QFileInfo::exists(full); }
    QString outPath(const QString& rel) const
    {
        return qroot() + QLatin1Char('/') + QStringLiteral("out/") + rel;
    }

private:
    QTemporaryDir dir;
};

SplitOptions byCountOptions(const Fixture& fx, int partCount)
{
    SplitOptions o;
    o.mode = SplitMode::ByCount;
    o.partCount = partCount;
    o.outputDir = PathUtils::toPath(fx.qroot() + QStringLiteral("/out"));
    return o;
}

SplitOptions bySizeOptions(const Fixture& fx, std::uint64_t bytes)
{
    SplitOptions o;
    o.mode = SplitMode::BySize;
    o.partSizeBytes = bytes;
    o.outputDir = PathUtils::toPath(fx.qroot() + QStringLiteral("/out"));
    return o;
}

std::vector<SourceFile> expandAll(const std::vector<std::string>& inputs,
                                  bool recursive = true, bool extFilter = true)
{
    return dictio::expand(inputs, recursive, extFilter, nullptr);
}

QString makeNumberedLines(int n)
{
    QString s;
    for (int i = 0; i < n; ++i)
        s += QStringLiteral("line%1\n").arg(i, 4, 10, QLatin1Char('0'));
    return s;
}

QByteArray concatParts(const Fixture& fx, const std::vector<SplitPart>& parts)
{
    QByteArray out;
    for (const auto& sp : parts)
        out += fx.readBytes(PathUtils::toQString(sp.path));
    return out;
}

} // namespace

class TestDictSplit : public QObject
{
    Q_OBJECT

private slots:
    // ── 1/2/2b 按份数 ───────────────────────────────────────────────
    void byCount_exactDivides();
    void byCount_notDivisible();
    void byCount_fewerPartsThanRequested();
    // ── 3/9 顺序 ────────────────────────────────────────────────────
    void byCount_sliceIsByteExact();
    void order_concatEqualsSource();
    // ── 4 空文件 ────────────────────────────────────────────────────
    void byCount_emptyFileOneZeroBytePart();
    // ── 5/8 校验 ────────────────────────────────────────────────────
    void validate_partCountOutOfRange();
    void validate_partSizeZeroRejects();
    void byCount_singlePartEqualsCopy();
    // ── 6/7 按大小 ──────────────────────────────────────────────────
    void bySize_boundaryBreaksAtLineEdge();
    void bySize_oversizeLineAloneWithWarning();
    // ── 10 片名 ─────────────────────────────────────────────────────
    void partNames_widthExpandsAtThousand();
    // ── 11/12 目录与多文件 ───────────────────────────────────────────
    void relParent_preservedUnderOutputDir();
    void multiFile_independentParts();
    // ── 13 覆盖 ─────────────────────────────────────────────────────
    void existingPart_isOverwritten();
    // ── 14 护栏 ─────────────────────────────────────────────────────
    void guardrail_warnsOverTenThousandStillRuns();
    void guardrail_rejectsOverFiftyThousand();
    // ── 15 取消 ─────────────────────────────────────────────────────
    void cancel_keepsLandedRemovesPart();
    // ── 16 内容 ─────────────────────────────────────────────────────
    void nulAndCrlf_normalizedToLf();
};

// ── 1/2/2b ───────────────────────────────────────────────────────────────

void TestDictSplit::byCount_exactDivides()
{
    Fixture fx;
    const QString a = fx.writeText(QStringLiteral("a.txt"), makeNumberedLines(8));
    auto opt = byCountOptions(fx, 4);
    const auto rep = DictSplitEngine::run(expandAll(utf8Inputs({a})), opt);
    QVERIFY(rep.ok);
    QCOMPARE(rep.results.size(), std::size_t(1));
    const auto& fr = rep.results[0];
    QCOMPARE(fr.parts.size(), std::size_t(4));
    QCOMPARE(fr.totalLines, std::uint64_t(8));
    // 每份 2 行；片名 a_part001.txt … a_part004.txt
    for (int i = 0; i < 4; ++i) {
        const QString name = PathUtils::toQString(fr.parts[std::size_t(i)].path.filename());
        QCOMPARE(name, QStringLiteral("a_part00%1.txt").arg(i + 1));
        QCOMPARE(fr.parts[std::size_t(i)].lines, std::uint64_t(2));
    }
}

void TestDictSplit::byCount_notDivisible()
{
    Fixture fx;
    const QString a = fx.writeText(QStringLiteral("a.txt"), makeNumberedLines(10));
    auto opt = byCountOptions(fx, 4);
    const auto rep = DictSplitEngine::run(expandAll(utf8Inputs({a})), opt);
    QVERIFY(rep.ok);
    const auto& fr = rep.results[0];
    // perPart=ceil(10/4)=3 → 实际片数 ceil(10/3)=4（3/3/3/1）
    QCOMPARE(fr.parts.size(), std::size_t(4));
    QCOMPARE(fr.parts[0].lines, std::uint64_t(3));
    QCOMPARE(fr.parts[1].lines, std::uint64_t(3));
    QCOMPARE(fr.parts[2].lines, std::uint64_t(3));
    QCOMPARE(fr.parts[3].lines, std::uint64_t(1));
    std::uint64_t sum = 0;
    for (const auto& sp : fr.parts)
        sum += sp.lines;
    QCOMPARE(sum, std::uint64_t(10));
}

void TestDictSplit::byCount_fewerPartsThanRequested()
{
    Fixture fx;
    const QString a = fx.writeText(QStringLiteral("a.txt"), makeNumberedLines(9));
    auto opt = byCountOptions(fx, 4);
    const auto rep = DictSplitEngine::run(expandAll(utf8Inputs({a})), opt);
    QVERIFY(rep.ok);
    const auto& fr = rep.results[0];
    // perPart=ceil(9/4)=3 → ceil(9/3)=3 片（3/3/3），不是 4 片：保每片等长
    QCOMPARE(fr.parts.size(), std::size_t(3));
    for (const auto& sp : fr.parts)
        QCOMPARE(sp.lines, std::uint64_t(3));
}

// ── 3/9 ──────────────────────────────────────────────────────────────────

void TestDictSplit::byCount_sliceIsByteExact()
{
    Fixture fx;
    const QString src = makeNumberedLines(10);
    const QString a = fx.writeText(QStringLiteral("a.txt"), src);
    auto opt = byCountOptions(fx, 4);
    const auto rep = DictSplitEngine::run(expandAll(utf8Inputs({a})), opt);
    QVERIFY(rep.ok);
    const auto& parts = rep.results[0].parts;
    // 各片 = 源对应连续段的原样切片（逐字节）
    const QStringList srcLines = src.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    int cursor = 0;
    for (const auto& sp : parts) {
        const QStringList got = fx.readLines(PathUtils::toQString(sp.path));
        for (const auto& line : got) {
            QCOMPARE(line, srcLines.at(cursor));
            ++cursor;
        }
    }
    QCOMPARE(cursor, srcLines.size());
}

void TestDictSplit::order_concatEqualsSource()
{
    Fixture fx;
    const QString a = fx.write(QStringLiteral("a.txt"), QByteArray("x1\nx2\nx3\nx4\nx5\n"));
    auto opt = byCountOptions(fx, 2);
    const auto rep = DictSplitEngine::run(expandAll(utf8Inputs({a})), opt);
    QVERIFY(rep.ok);
    // 所有片拼回 == 源（LF 规范化后逐字节相等）
    QCOMPARE(concatParts(fx, rep.results[0].parts), QByteArray("x1\nx2\nx3\nx4\nx5\n"));
}

// ── 4 ────────────────────────────────────────────────────────────────────

void TestDictSplit::byCount_emptyFileOneZeroBytePart()
{
    Fixture fx;
    const QString a = fx.write(QStringLiteral("empty.txt"), QByteArray());
    auto opt = byCountOptions(fx, 4);
    const auto rep = DictSplitEngine::run(expandAll(utf8Inputs({a})), opt);
    QVERIFY(rep.ok);
    QCOMPARE(rep.results.size(), std::size_t(1));
    QCOMPARE(rep.results[0].parts.size(), std::size_t(1));
    QCOMPARE(rep.results[0].parts[0].lines, std::uint64_t(0));
    const QString p = PathUtils::toQString(rep.results[0].parts[0].path);
    QVERIFY(fx.exists(p));
    QCOMPARE(fx.readBytes(p).size(), 0);
}

// ── 5/8 ──────────────────────────────────────────────────────────────────

void TestDictSplit::validate_partCountOutOfRange()
{
    Fixture fx;
    const QString a = fx.writeText(QStringLiteral("a.txt"), QStringLiteral("x\n"));
    const auto files = expandAll(utf8Inputs({a}));
    for (int bad : {0, -1, 10001}) {
        SplitOptions opt = byCountOptions(fx, bad);
        QVERIFY2(!DictSplitEngine::validate(opt).isEmpty(), qPrintable(QString::number(bad)));
        QVERIFY(!DictSplitEngine::run(files, opt).ok);
    }
}

void TestDictSplit::validate_partSizeZeroRejects()
{
    Fixture fx;
    const QString a = fx.writeText(QStringLiteral("a.txt"), QStringLiteral("x\n"));
    SplitOptions opt = bySizeOptions(fx, 0);
    QVERIFY(!DictSplitEngine::validate(opt).isEmpty());
    QVERIFY(!DictSplitEngine::run(expandAll(utf8Inputs({a})), opt).ok);
}

void TestDictSplit::byCount_singlePartEqualsCopy()
{
    Fixture fx;
    const QByteArray raw("one\ntwo\nthree\n");
    const QString a = fx.write(QStringLiteral("a.txt"), raw);
    auto opt = byCountOptions(fx, 1);
    const auto rep = DictSplitEngine::run(expandAll(utf8Inputs({a})), opt);
    QVERIFY(rep.ok);
    QCOMPARE(rep.results[0].parts.size(), std::size_t(1));
    QCOMPARE(fx.readBytes(PathUtils::toQString(rep.results[0].parts[0].path)), raw);
}

// ── 6/7 ──────────────────────────────────────────────────────────────────

void TestDictSplit::bySize_boundaryBreaksAtLineEdge()
{
    Fixture fx;
    // 每行 10 ASCII + \n = 11 B；limit=100 → 每片 9 行（99 B），行边界断开
    QString src;
    for (int i = 0; i < 25; ++i)
        src += QStringLiteral("0123456789\n");
    const QString a = fx.writeText(QStringLiteral("a.txt"), src);
    auto opt = bySizeOptions(fx, 100);
    const auto rep = DictSplitEngine::run(expandAll(utf8Inputs({a})), opt);
    QVERIFY(rep.ok);
    const auto& parts = rep.results[0].parts;
    QVERIFY(parts.size() >= std::size_t(2));
    // 除末片外每片都不超限，且足够满（≥ limit − 最长行 = 100 − 11）
    for (std::size_t i = 0; i + 1 < parts.size(); ++i) {
        QVERIFY2(parts[i].bytes <= 100, qPrintable(QString::number(parts[i].bytes)));
        QVERIFY2(parts[i].bytes >= 100 - 11, qPrintable(QString::number(parts[i].bytes)));
    }
    QCOMPARE(concatParts(fx, parts), src.toUtf8());
}

void TestDictSplit::bySize_oversizeLineAloneWithWarning()
{
    Fixture fx;
    const QByteArray big(300, 'Y');
    QByteArray raw("short\n");
    raw += big + "\n";
    raw += "tail\n";
    const QString a = fx.write(QStringLiteral("a.txt"), raw);
    auto opt = bySizeOptions(fx, 100);
    const auto rep = DictSplitEngine::run(expandAll(utf8Inputs({a})), opt);
    QVERIFY(rep.ok);
    // 超长行独占一片 + 警告
    bool foundAlone = false;
    for (const auto& sp : rep.results[0].parts) {
        const QByteArray c = fx.readBytes(PathUtils::toQString(sp.path));
        if (c == big + "\n")
            foundAlone = true;
    }
    QVERIFY(foundAlone);
    bool warned = false;
    for (const auto& w : rep.warnings) {
        if (w.contains(QStringLiteral("独占")))
            warned = true;
    }
    QVERIFY(warned);
}

// ── 10 ───────────────────────────────────────────────────────────────────

void TestDictSplit::partNames_widthExpandsAtThousand()
{
    Fixture fx;
    SourceFile sf;
    sf.src = PathUtils::toPath(fx.qroot() + QStringLiteral("/a.txt"));
    sf.rel = fs::path("a.txt");
    SplitOptions opt = byCountOptions(fx, 4);

    // 4 片：3 位宽
    const auto small = DictSplitEngine::partNames(sf, opt, 4);
    QCOMPARE(small.size(), std::size_t(4));
    QCOMPARE(PathUtils::toQString(small[0].filename()), QStringLiteral("a_part001.txt"));

    // 1000 片：4 位宽，前面补齐
    const auto big = DictSplitEngine::partNames(sf, opt, 1000);
    QCOMPARE(big.size(), std::size_t(1000));
    QCOMPARE(PathUtils::toQString(big[0].filename()), QStringLiteral("a_part0001.txt"));
    QCOMPARE(PathUtils::toQString(big[999].filename()), QStringLiteral("a_part1000.txt"));
}

// ── 11/12 ────────────────────────────────────────────────────────────────

void TestDictSplit::relParent_preservedUnderOutputDir()
{
    Fixture fx;
    fx.writeText(QStringLiteral("in/sub/b.txt"), QStringLiteral("l1\nl2\nl3\nl4\n"));
    auto opt = byCountOptions(fx, 2);
    const auto rep = DictSplitEngine::run(
        expandAll(utf8Inputs({fx.qroot() + QStringLiteral("/in")})), opt);
    QVERIFY(rep.ok);
    QCOMPARE(rep.results.size(), std::size_t(1));
    for (const auto& sp : rep.results[0].parts) {
        QString p = PathUtils::toQString(sp.path);
        p.replace(QLatin1Char('\\'), QLatin1Char('/'));
        // 片落在 outputDir/<rel 父目录>/ 下
        QVERIFY2(p.contains(QStringLiteral("/out/sub/")), qPrintable(p));
    }
}

void TestDictSplit::multiFile_independentParts()
{
    Fixture fx;
    const QString a = fx.writeText(QStringLiteral("a.txt"), makeNumberedLines(8));
    const QString b = fx.writeText(QStringLiteral("b.txt"), makeNumberedLines(6));
    auto opt = byCountOptions(fx, 2);
    const auto rep = DictSplitEngine::run(expandAll(utf8Inputs({a, b})), opt);
    QVERIFY(rep.ok);
    QCOMPARE(rep.results.size(), std::size_t(2));
    // 每个文件独立成一套分片：8 行→2 片（4/4），6 行→2 片（3/3）
    QCOMPARE(rep.results[0].parts.size(), std::size_t(2));
    QCOMPARE(rep.results[1].parts.size(), std::size_t(2));
    QCOMPARE(concatParts(fx, rep.results[0].parts), makeNumberedLines(8).toUtf8());
    QCOMPARE(concatParts(fx, rep.results[1].parts), makeNumberedLines(6).toUtf8());
}

// ── 13 ───────────────────────────────────────────────────────────────────

void TestDictSplit::existingPart_isOverwritten()
{
    Fixture fx;
    const QString a = fx.writeText(QStringLiteral("a.txt"), QStringLiteral("N1\nN2\n"));
    auto opt = byCountOptions(fx, 2);
    // 预置旧分片
    fx.write(QStringLiteral("out/a_part001.txt"), QByteArray("OLD-OLD\n"));
    QVERIFY(DictSplitEngine::run(expandAll(utf8Inputs({a})), opt).ok);
    QCOMPARE(fx.readBytes(fx.outPath(QStringLiteral("a_part001.txt"))), QByteArray("N1\n"));
}

// ── 14 ───────────────────────────────────────────────────────────────────

void TestDictSplit::guardrail_warnsOverTenThousandStillRuns()
{
    Fixture fx;
    const QString a = fx.writeText(QStringLiteral("a.txt"), QStringLiteral("x\n"));
    const QString b = fx.writeText(QStringLiteral("b.txt"), QStringLiteral("y\n"));
    // 2 文件 × 6000 份 = 预计 12000 片（>10000）：警告仍执行
    auto opt = byCountOptions(fx, 6000);
    const auto files = expandAll(utf8Inputs({a, b}));
    const auto est = DictSplitEngine::estimate(files, opt);
    QCOMPARE(est.estimatedParts, std::uint64_t(12000));
    const auto rep = DictSplitEngine::run(files, opt);
    QVERIFY(rep.ok);
    QVERIFY(!rep.warnings.empty());
}

void TestDictSplit::guardrail_rejectsOverFiftyThousand()
{
    Fixture fx;
    QStringList paths;
    for (int i = 0; i < 6; ++i)
        paths << fx.writeText(QStringLiteral("f%1.txt").arg(i), QStringLiteral("x\n"));
    std::vector<std::string> inputs;
    for (const auto& p : paths)
        inputs.push_back(p.toUtf8().toStdString());
    // 6 文件 × 10000 份 = 预计 60000 片（>50000）：拒绝
    auto opt = byCountOptions(fx, 10000);
    const auto files = expandAll(inputs);
    const auto est = DictSplitEngine::estimate(files, opt);
    QVERIFY(est.estimatedParts > 50000);
    const auto rep = DictSplitEngine::run(files, opt);
    QVERIFY(!rep.ok);
}

// ── 15 ───────────────────────────────────────────────────────────────────

void TestDictSplit::cancel_keepsLandedRemovesPart()
{
    Fixture fx;
    const QString before = makeNumberedLines(20000);
    const QString a = fx.writeText(QStringLiteral("a.txt"), before);
    auto opt = byCountOptions(fx, 4); // perPart=5000
    int checks = 0;
    const auto rep = DictSplitEngine::run(
        expandAll(utf8Inputs({a})), opt, {},
        [&checks]() {
            ++checks;
            // 计数遍每 4096 行查一次（20000 行约 4 次检查）：放行前 4 次，
            // 让计数遍跑完进入写出遍；写出遍同样每 4096 行查一次，
            // written=0 时检查号已 >4 立即取消 → 第一片在写中被删，无已落盘片。
            // 本用例钉的是：取消后无 .part 残留、源文件不变、状态为已取消。
            return checks > 4;
        });
    QVERIFY(rep.cancelled);
    QVERIFY(!rep.ok);
    QVERIFY(!rep.results.empty());
    // 写出遍在第一片内取消：parts 为空（第一片在写中被删，未落盘）
    QVERIFY(rep.results[0].parts.empty());
    // 无 .part 残留
    QDir outDir(fx.qroot() + QStringLiteral("/out"));
    const QStringList leftovers = outDir.entryList(QStringList() << QStringLiteral("*.part"),
        QDir::Files, QDir::Name);
    QVERIFY(leftovers.isEmpty());
    // 源文件不变
    QCOMPARE(fx.readBytes(a), before.toUtf8());
}

// ── 16 ───────────────────────────────────────────────────────────────────

void TestDictSplit::nulAndCrlf_normalizedToLf()
{
    Fixture fx;
    QByteArray raw;
    raw.append("ab");
    raw.append('\0');
    raw.append("cd\r\n");
    raw.append("e\r\nf");
    const QString a = fx.write(QStringLiteral("a.txt"), raw);
    auto opt = byCountOptions(fx, 2);
    const auto rep = DictSplitEngine::run(expandAll(utf8Inputs({a})), opt);
    QVERIFY(rep.ok);
    // 切片内容按 LF 规范化后逐字节相等（含 \0 原样保留）
    QByteArray expect;
    expect.append("ab");
    expect.append('\0');
    expect.append("cd\n");
    expect.append("e\nf\n");
    QCOMPARE(concatParts(fx, rep.results[0].parts), expect);
}

QTEST_MAIN(TestDictSplit)
#include "test_dict_split.moc"
