// 字典过滤引擎测试（DictFilterEngine）— PLAN §8.1（22 项：原 21 + 负长度 1）
//
// 钉死四条语义：
//   1. 行序不变：结果是源的子序列（只删不排）；
//   2. 不去重：全通过时重复行原样保留；
//   3. 长度按 UTF-8 字符数（含端点），非法序列按 1 字节=1 字符兜底；
//   4. 空行语义表（§3.4）：全关保留 / minLength>=1 剔除计 removed /
//      OnlyCjk 剔除 / NoCjk 保留 / 含包含文本时剔除。

#include "../src/dict/DictFilter.h"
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
    QStringList readLines(const QString& full) const
    {
        QStringList out;
        DictLineReader r(PathUtils::toPath(full));
        while (auto l = r.next())
            out << QString::fromUtf8(l->data(), static_cast<qsizetype>(l->size()));
        return out;
    }
    bool exists(const QString& full) const { return QFileInfo::exists(full); }

private:
    QTemporaryDir dir;
};

FilterOptions baseOptions(const Fixture& fx, const QString& outSub = QStringLiteral("out"))
{
    FilterOptions o;
    o.outputDir = PathUtils::toPath(fx.qroot() + QLatin1Char('/') + outSub);
    return o;
}

std::vector<SourceFile> expandAll(const std::vector<std::string>& inputs,
                                  bool recursive = true, bool extFilter = true)
{
    return dictio::expand(inputs, recursive, extFilter, nullptr);
}

bool isSubsequence(const QStringList& src, const QStringList& out)
{
    if (out.size() > src.size())
        return false;
    std::size_t i = 0;
    for (const auto& s : src) {
        if (i < static_cast<std::size_t>(out.size())
            && static_cast<int>(i) < out.size() && out.at(static_cast<int>(i)) == s)
            ++i;
    }
    return i == static_cast<std::size_t>(out.size());
}

} // namespace

class TestDictFilter : public QObject
{
    Q_OBJECT

private slots:
    // ── 1/2 行序与不去重 ──────────────────────────────────────────────
    void order_isSubsequence();
    void noDedup_keepsDuplicates();

    // ── 3/4/5 长度 ───────────────────────────────────────────────────
    void length_disabledEqualsCopy();
    void length_closedInterval();
    void length_countsCharactersNotBytes();

    // ── 6/7/8 汉字 ───────────────────────────────────────────────────
    void cjk_onlyKeepsCjk();
    void cjk_excludeDropsCjk();
    void cjk_extensionAreasAndIdeographicZero();

    // ── 9 非法 UTF-8 ─────────────────────────────────────────────────
    void invalidUtf8_neverDropsLine();

    // ── 10/11 包含与排除 ────────────────────────────────────────────
    void contains_matchZhAndEn_emptyDisables();
    void excludes_winsOverContains();

    // ── 12 全关 ──────────────────────────────────────────────────────
    void allOff_equalsCopy();

    // ── 13 校验 ──────────────────────────────────────────────────────
    void validate_minGreaterThanMaxRejectsAndProducesNothing();
    void validate_negativeLengthRejectsAndProducesNothing();

    // ── 14/15 写入位置 ───────────────────────────────────────────────
    void write_outputDirKeepsSourceIntact();
    void write_inPlaceReplacesSource();

    // ── 16/20 取消 ───────────────────────────────────────────────────
    void cancel_inPlaceKeepsSourceIntact();
    void cancel_outputDirLeavesNoResidue();

    // ── 17 空文件/空目录 ─────────────────────────────────────────────
    void emptyFile_producesZeroByteResult();

    // ── 18 计数口径 ──────────────────────────────────────────────────
    void counts_keptPlusRemovedEqualsTotal();

    // ── 19 空行语义 ──────────────────────────────────────────────────
    void emptyLine_allOffKeeps();
    void emptyLine_minLengthOneDropsAndCountsRemoved();
    void emptyLine_onlyCjkDrops_noCjkKeeps();
    void emptyLine_containsTextDrops();

    // ── 21 预估 ──────────────────────────────────────────────────────
    void estimate_passRateWithinTenPoints();
};

// ── 1/2 ────────────────────────────────────────────────────────────────

void TestDictFilter::order_isSubsequence()
{
    Fixture fx;
    const QString a = fx.writeText(QStringLiteral("a.txt"),
        QStringLiteral("pear\napple\npear\nbanana\napple\ncherry\n"));
    auto opt = baseOptions(fx);
    opt.containsText = QStringLiteral("a"); // 留下含 a 的行，顺序必须不变
    const auto rep = DictFilterEngine::run(
        expandAll(utf8Inputs({a})), opt);
    QVERIFY(rep.ok);
    QCOMPARE(rep.results.size(), std::size_t(1));
    const QStringList src = {QStringLiteral("pear"), QStringLiteral("apple"),
        QStringLiteral("pear"), QStringLiteral("banana"),
        QStringLiteral("apple"), QStringLiteral("cherry")};
    const QString outPath = PathUtils::toQString(
        PathUtils::toPath(fx.qroot() + QStringLiteral("/out/a.txt")));
    QVERIFY(isSubsequence(src, fx.readLines(outPath)));
    // 含 a 的行：pear×2、apple×2、banana（cherry 无 a 被剔除）
    QCOMPARE(fx.readLines(outPath),
        QStringList({QStringLiteral("pear"), QStringLiteral("apple"),
            QStringLiteral("pear"), QStringLiteral("banana"),
            QStringLiteral("apple")}));
}

void TestDictFilter::noDedup_keepsDuplicates()
{
    Fixture fx;
    const QString a = fx.writeText(QStringLiteral("a.txt"),
        QStringLiteral("same\nsame\nsame\nother\nsame\n"));
    auto opt = baseOptions(fx); // 四条件全关
    const auto rep = DictFilterEngine::run(expandAll(utf8Inputs({a})), opt);
    QVERIFY(rep.ok);
    QCOMPARE(fx.readLines(PathUtils::toQString(
                 PathUtils::toPath(fx.qroot() + QStringLiteral("/out/a.txt")))),
        QStringList({QStringLiteral("same"), QStringLiteral("same"),
            QStringLiteral("same"), QStringLiteral("other"),
            QStringLiteral("same")}));
    QCOMPARE(rep.keptLines, std::uint64_t(5));
    QCOMPARE(rep.removedLines, std::uint64_t(0));
}

// ── 3/4/5 ────────────────────────────────────────────────────────────────

void TestDictFilter::length_disabledEqualsCopy()
{
    Fixture fx;
    const QString a = fx.writeText(QStringLiteral("a.txt"),
        QStringLiteral("x\nlonger line here\n\n1234567890123456789012345\n"));
    auto opt = baseOptions(fx);
    opt.lengthFilter = false;
    const auto rep = DictFilterEngine::run(expandAll(utf8Inputs({a})), opt);
    QVERIFY(rep.ok);
    QCOMPARE(fx.readBytes(PathUtils::toQString(
                 PathUtils::toPath(fx.qroot() + QStringLiteral("/out/a.txt")))),
        QByteArray("x\nlonger line here\n\n1234567890123456789012345\n"));
}

void TestDictFilter::length_closedInterval()
{
    Fixture fx;
    const QString a = fx.writeText(QStringLiteral("a.txt"),
        QStringLiteral("ab\nabc\nabcd\nabcde\nabcdef\n"));
    auto opt = baseOptions(fx);
    opt.lengthFilter = true;
    opt.minLength = 3;
    opt.maxLength = 5;
    const auto rep = DictFilterEngine::run(expandAll(utf8Inputs({a})), opt);
    QVERIFY(rep.ok);
    // 闭区间：min/max 本身保留，两端之外剔除
    QCOMPARE(fx.readLines(PathUtils::toQString(
                 PathUtils::toPath(fx.qroot() + QStringLiteral("/out/a.txt")))),
        QStringList({QStringLiteral("abc"), QStringLiteral("abcd"),
            QStringLiteral("abcde")}));
    QCOMPARE(rep.keptLines, std::uint64_t(3));
    QCOMPARE(rep.removedLines, std::uint64_t(2));
}

void TestDictFilter::length_countsCharactersNotBytes()
{
    Fixture fx;
    // 「密码abc」= 2 汉字 + 3 ASCII = 5 字符（7 字节）
    const QString a = fx.writeText(QStringLiteral("a.txt"),
        QString::fromUtf8("密码abc\n1234567\n"));
    auto opt = baseOptions(fx);
    opt.lengthFilter = true;
    opt.minLength = 5;
    opt.maxLength = 5;
    const auto rep = DictFilterEngine::run(expandAll(utf8Inputs({a})), opt);
    QVERIFY(rep.ok);
    QCOMPARE(fx.readLines(PathUtils::toQString(
                 PathUtils::toPath(fx.qroot() + QStringLiteral("/out/a.txt")))),
        QStringList({QString::fromUtf8("密码abc")}));
    // 全 ASCII 行字符数 == 字节数：7 字节行被 5 区间剔除
    QCOMPARE(rep.keptLines, std::uint64_t(1));
}

// ── 6/7/8 ────────────────────────────────────────────────────────────────

void TestDictFilter::cjk_onlyKeepsCjk()
{
    Fixture fx;
    const QString a = fx.writeText(QStringLiteral("a.txt"),
        QString::fromUtf8("abc\n你好\nabc你好\n，\n。\n"));
    auto opt = baseOptions(fx);
    opt.cjkPolicy = CjkPolicy::OnlyCjk;
    const auto rep = DictFilterEngine::run(expandAll(utf8Inputs({a})), opt);
    QVERIFY(rep.ok);
    // 中文标点行按「不含汉字」处理，一并剔除
    QCOMPARE(fx.readLines(PathUtils::toQString(
                 PathUtils::toPath(fx.qroot() + QStringLiteral("/out/a.txt")))),
        QStringList({QString::fromUtf8("你好"), QString::fromUtf8("abc你好")}));
}

void TestDictFilter::cjk_excludeDropsCjk()
{
    Fixture fx;
    const QString a = fx.writeText(QStringLiteral("a.txt"),
        QString::fromUtf8("abc\n你好\nabc你好\n，\n。\n"));
    auto opt = baseOptions(fx);
    opt.cjkPolicy = CjkPolicy::NoCjk;
    const auto rep = DictFilterEngine::run(expandAll(utf8Inputs({a})), opt);
    QVERIFY(rep.ok);
    QCOMPARE(fx.readLines(PathUtils::toQString(
                 PathUtils::toPath(fx.qroot() + QStringLiteral("/out/a.txt")))),
        QStringList({QStringLiteral("abc"), QString::fromUtf8("，"),
            QString::fromUtf8("。")}));
}

void TestDictFilter::cjk_extensionAreasAndIdeographicZero()
{
    // U+3400 A U+20000 B U+3007  not han.
    const auto u8str = [](char32_t cp) {
        return QString::fromUcs4(&cp, 1).toUtf8().toStdString();
    };
    FilterOptions only;
    only.cjkPolicy = CjkPolicy::OnlyCjk;
    QVERIFY(DictFilterEngine::pass(u8str(0x3400), only));
    QVERIFY(DictFilterEngine::pass(u8str(0x20000), only));
    QVERIFY(!DictFilterEngine::pass(u8str(0x3007), only));
    FilterOptions no;
    no.cjkPolicy = CjkPolicy::NoCjk;
    QVERIFY(!DictFilterEngine::pass(u8str(0x3400), no));
    QVERIFY(!DictFilterEngine::pass(u8str(0x20000), no));
    QVERIFY(DictFilterEngine::pass(u8str(0x3007), no));
}
// ── 9 ────────────────────────────────────────────────────────────────────

void TestDictFilter::invalidUtf8_neverDropsLine()
{
    Fixture fx;
    QByteArray raw;
    raw += QByteArray("good\n");
    raw += QByteArray("\x80\x80\n"); // 孤立续字节
    raw += QByteArray("\xC0\xAF\n");  // 过长编码
    raw += QByteArray("\xF5\x80\x80\x80\n"); // F5+ 超出 Unicode
    raw += QByteArray("end\n");
    const QString a = fx.write(QStringLiteral("a.txt"), raw);
    auto opt = baseOptions(fx); // 全关：非法行也不能丢
    const auto rep = DictFilterEngine::run(expandAll(utf8Inputs({a})), opt);
    QVERIFY(rep.ok);
    QCOMPARE(rep.keptLines, std::uint64_t(5));
    QCOMPARE(rep.removedLines, std::uint64_t(0));
    // 长度口径兜底：孤立续字节行按字节计字符（2 字节 = 2 字符）
    FilterOptions len;
    len.lengthFilter = true;
    len.minLength = 2;
    len.maxLength = 2;
    QVERIFY(DictFilterEngine::pass(std::string("\x80\x80", 2), len));
    QVERIFY(!DictFilterEngine::pass(std::string("\x80", 1), len));
}

// ── 10/11 ────────────────────────────────────────────────────────────────

void TestDictFilter::contains_matchZhAndEn_emptyDisables()
{
    Fixture fx;
    const QString a = fx.writeText(QStringLiteral("a.txt"),
        QString::fromUtf8("hello world\n你好世界\nhello你好\nbye\n"));
    auto opt = baseOptions(fx);
    opt.containsText = QStringLiteral("hello");
    auto rep = DictFilterEngine::run(expandAll(utf8Inputs({a})), opt);
    QVERIFY(rep.ok);
    QCOMPARE(fx.readLines(PathUtils::toQString(
                 PathUtils::toPath(fx.qroot() + QStringLiteral("/out/a.txt")))),
        QStringList({QStringLiteral("hello world"),
            QString::fromUtf8("hello你好")}));
    // 中文子串同样命中
    auto opt2 = baseOptions(fx, QStringLiteral("out2"));
    opt2.containsText = QString::fromUtf8("你好");
    QVERIFY(DictFilterEngine::pass(std::string("abc你好"), opt2));
    // 空文本 = 不过滤
    auto opt3 = baseOptions(fx, QStringLiteral("out3"));
    QVERIFY(DictFilterEngine::pass(std::string("anything"), opt3));
}

void TestDictFilter::excludes_winsOverContains()
{
    Fixture fx;
    const QString a = fx.writeText(QStringLiteral("a.txt"),
        QStringLiteral("admin123\nadmin_root\nuser123\n"));
    auto opt = baseOptions(fx);
    opt.containsText = QStringLiteral("admin");
    opt.excludesText = QStringLiteral("root");
    const auto rep = DictFilterEngine::run(expandAll(utf8Inputs({a})), opt);
    QVERIFY(rep.ok);
    // 同时命中包含与排除 → 以排除为准
    QCOMPARE(fx.readLines(PathUtils::toQString(
                 PathUtils::toPath(fx.qroot() + QStringLiteral("/out/a.txt")))),
        QStringList({QStringLiteral("admin123")}));
}

// ── 12 ───────────────────────────────────────────────────────────────────

void TestDictFilter::allOff_equalsCopy()
{
    Fixture fx;
    const QByteArray raw("a\n\nb\nc\n\n");
    const QString a = fx.write(QStringLiteral("a.txt"), raw);
    FilterOptions opt = baseOptions(fx);
    const auto rep = DictFilterEngine::run(expandAll(utf8Inputs({a})), opt);
    QVERIFY(rep.ok);
    QCOMPARE(fx.readBytes(PathUtils::toQString(
                 PathUtils::toPath(fx.qroot() + QStringLiteral("/out/a.txt")))),
        raw);
}

// ── 13 ───────────────────────────────────────────────────────────────────

void TestDictFilter::validate_minGreaterThanMaxRejectsAndProducesNothing()
{
    Fixture fx;
    const QString a = fx.writeText(QStringLiteral("a.txt"), QStringLiteral("x\n"));
    FilterOptions opt = baseOptions(fx);
    opt.lengthFilter = true;
    opt.minLength = 9;
    opt.maxLength = 3;
    QVERIFY(!DictFilterEngine::validate(opt).isEmpty());
    const auto rep = DictFilterEngine::run(expandAll(utf8Inputs({a})), opt);
    QVERIFY(!rep.ok);
    QVERIFY(!fx.exists(fx.qroot() + QStringLiteral("/out/a.txt")));
}

// F-1：负长度必须被 validate 拦下；即使绕过 validate 直接 run 也不得写出文件。
// （旧代码把 -1 转 uint64 会绕回 2^64-1，导致全行被剔除且无报错。）
void TestDictFilter::validate_negativeLengthRejectsAndProducesNothing()
{
    Fixture fx;
    const QString a = fx.writeText(QStringLiteral("a.txt"), QStringLiteral("x\n"));
    for (const auto& lens : {std::pair(-1, 5), std::pair(0, -1), std::pair(-3, -1)}) {
        FilterOptions opt = baseOptions(fx);
        opt.lengthFilter = true;
        opt.minLength = lens.first;
        opt.maxLength = lens.second;
        QVERIFY2(!DictFilterEngine::validate(opt).isEmpty(),
            qPrintable(QStringLiteral("min=%1 max=%2").arg(lens.first).arg(lens.second)));
        const auto rep = DictFilterEngine::run(expandAll(utf8Inputs({a})), opt);
        QVERIFY(!rep.ok);
        QVERIFY(rep.error.contains(QStringLiteral("负")));
        QVERIFY(!fx.exists(fx.qroot() + QStringLiteral("/out/a.txt")));
    }
    // 防御纵深：run 的长度判定钳位后，pass(-1 经 prepare 直传）也不得崩；
    // validate 拦不住的路径（如旧快照）至少不写出错误结果。
    FilterOptions opt = baseOptions(fx);
    opt.lengthFilter = true;
    opt.minLength = -1;
    opt.maxLength = 5;
    QVERIFY(DictFilterEngine::pass("x", opt)); // 1 字符 ∈ [0,5]，钳位后通过
}

// ── 14/15 ────────────────────────────────────────────────────────────────

void TestDictFilter::write_outputDirKeepsSourceIntact()
{
    Fixture fx;
    const QByteArray before("keep1\nkeep22\n");
    const QString a = fx.write(QStringLiteral("sub/a.txt"), before);
    QVERIFY(!a.isEmpty());
    auto opt = baseOptions(fx);
    opt.lengthFilter = true;
    opt.minLength = 6;
    opt.maxLength = 6;
    // 按目录展开才能保留 rel 层级（单文件展开的 rel 只有文件名，见 DictIo.h）：
    // 输入 qroot → rel=sub/a.txt → 输出 out/sub/a.txt
    const auto rep = DictFilterEngine::run(expandAll(utf8Inputs({fx.qroot()})), opt);
    QVERIFY(rep.ok);
    // 源字节级不变
    QCOMPARE(fx.readBytes(a), before);
    // 结果落 outputDir/rel，层级一致
    QCOMPARE(fx.readLines(fx.qroot() + QStringLiteral("/out/sub/a.txt")),
        QStringList({QStringLiteral("keep22")}));
}

void TestDictFilter::write_inPlaceReplacesSource()
{
    Fixture fx;
    const QString a = fx.writeText(QStringLiteral("a.txt"),
        QStringLiteral("keepme\nxx\nkeepyou\n"));
    FilterOptions opt;
    opt.writeTarget = WriteTarget::InPlace;
    opt.lengthFilter = true;
    opt.minLength = 6;
    opt.maxLength = 20;
    const auto rep = DictFilterEngine::run(expandAll(utf8Inputs({a})), opt);
    QVERIFY(rep.ok);
    QCOMPARE(fx.readLines(a),
        QStringList({QStringLiteral("keepme"), QStringLiteral("keepyou")}));
    QVERIFY(!fx.exists(a + QStringLiteral(".part")));
}

// ── 16/20 ────────────────────────────────────────────────────────────────

void TestDictFilter::cancel_inPlaceKeepsSourceIntact()
{
    Fixture fx;
    const QByteArray before("abcdef\nghijkl\n");
    const QString a = fx.write(QStringLiteral("a.txt"), before);
    FilterOptions opt;
    opt.writeTarget = WriteTarget::InPlace;
    const auto rep = DictFilterEngine::run(expandAll(utf8Inputs({a})), opt, {},
        []() { return true; });
    QVERIFY(rep.cancelled);
    QCOMPARE(fx.readBytes(a), before);
    QVERIFY(!fx.exists(a + QStringLiteral(".part")));
}

void TestDictFilter::cancel_outputDirLeavesNoResidue()
{
    Fixture fx;
    // 20000 行：取消点（4096 倍数行）一定落在文件中间
    QString content;
    content.reserve(20000 * 8);
    for (int i = 0; i < 20000; ++i)
        content += QStringLiteral("line%1\n").arg(i);
    const QString a = fx.writeText(QStringLiteral("a.txt"), content);
    auto opt = baseOptions(fx);
    const auto rep = DictFilterEngine::run(expandAll(utf8Inputs({a})), opt, {},
        []() { return true; });
    QVERIFY(rep.cancelled);
    const QString out = fx.qroot() + QStringLiteral("/out/a.txt");
    QVERIFY(!fx.exists(out));
    QVERIFY(!fx.exists(out + QStringLiteral(".part")));
    // 源文件不变
    QCOMPARE(fx.readBytes(a), content.toUtf8());
}

// ── 17 ───────────────────────────────────────────────────────────────────

void TestDictFilter::emptyFile_producesZeroByteResult()
{
    Fixture fx;
    const QString a = fx.write(QStringLiteral("empty.txt"), QByteArray());
    auto opt = baseOptions(fx);
    const auto rep = DictFilterEngine::run(expandAll(utf8Inputs({a})), opt);
    QVERIFY(rep.ok);
    const QString out = fx.qroot() + QStringLiteral("/out/empty.txt");
    QVERIFY(fx.exists(out));
    QCOMPARE(fx.readBytes(out).size(), 0);
    QCOMPARE(rep.totalLines, std::uint64_t(0));
}

// ── 18 ───────────────────────────────────────────────────────────────────

void TestDictFilter::counts_keptPlusRemovedEqualsTotal()
{
    Fixture fx;
    const QString a = fx.writeText(QStringLiteral("a.txt"),
        QStringLiteral("aa\nbbbb\ncc\ndddd\nee\n"));
    auto opt = baseOptions(fx);
    opt.lengthFilter = true;
    opt.minLength = 4;
    opt.maxLength = 4;
    const auto rep = DictFilterEngine::run(expandAll(utf8Inputs({a})), opt);
    QVERIFY(rep.ok);
    QCOMPARE(rep.totalLines, std::uint64_t(5));
    QCOMPARE(rep.keptLines + rep.removedLines, rep.totalLines);
    QCOMPARE(rep.keptLines, std::uint64_t(2));
    QCOMPARE(rep.results.size(), std::size_t(1));
    QCOMPARE(rep.results[0].total, rep.results[0].kept + rep.results[0].removed);
}

// ── 19 空行语义 ──────────────────────────────────────────────────────────

void TestDictFilter::emptyLine_allOffKeeps()
{
    FilterOptions opt;
    QVERIFY(DictFilterEngine::pass(std::string(), opt));
}

void TestDictFilter::emptyLine_minLengthOneDropsAndCountsRemoved()
{
    Fixture fx;
    const QString a = fx.writeText(QStringLiteral("a.txt"),
        QStringLiteral("ab\n\ncd\n"));
    auto opt = baseOptions(fx);
    opt.lengthFilter = true;
    opt.minLength = 1;
    opt.maxLength = 20;
    const auto rep = DictFilterEngine::run(expandAll(utf8Inputs({a})), opt);
    QVERIFY(rep.ok);
    QCOMPARE(rep.keptLines, std::uint64_t(2));
    QCOMPARE(rep.removedLines, std::uint64_t(1)); // 空行计入 removed
    QCOMPARE(fx.readLines(PathUtils::toQString(
                 PathUtils::toPath(fx.qroot() + QStringLiteral("/out/a.txt")))),
        QStringList({QStringLiteral("ab"), QStringLiteral("cd")}));
}

void TestDictFilter::emptyLine_onlyCjkDrops_noCjkKeeps()
{
    FilterOptions only;
    only.cjkPolicy = CjkPolicy::OnlyCjk;
    QVERIFY(!DictFilterEngine::pass(std::string(), only));
    FilterOptions no;
    no.cjkPolicy = CjkPolicy::NoCjk;
    QVERIFY(DictFilterEngine::pass(std::string(), no));
}

void TestDictFilter::emptyLine_containsTextDrops()
{
    FilterOptions opt;
    opt.containsText = QStringLiteral("x");
    QVERIFY(!DictFilterEngine::pass(std::string(), opt));
}

// ── 21 ───────────────────────────────────────────────────────────────────

void TestDictFilter::estimate_passRateWithinTenPoints()
{
    Fixture fx;
    // 200 行固定样本：一半含 KEEP（一半不含）→ 真实通过率 50%
    QString content;
    for (int i = 0; i < 200; ++i)
        content += (i % 2 == 0 ? QStringLiteral("KEEP-%1\n").arg(i)
                               : QStringLiteral("drop-%1\n").arg(i));
    const QString a = fx.writeText(QStringLiteral("a.txt"), content);
    FilterOptions opt;
    opt.containsText = QStringLiteral("KEEP");
    const auto files = expandAll(utf8Inputs({a}));
    const FilterEstimate est = DictFilterEngine::estimate(files, opt);
    QVERIFY(est.passRate >= 0.40 && est.passRate <= 0.60);
    QVERIFY(est.estimatedLines > 0);
    QVERIFY(est.estimatedKept <= est.estimatedLines);
}

QTEST_MAIN(TestDictFilter)
#include "test_dict_filter.moc"
