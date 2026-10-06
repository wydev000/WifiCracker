// 字典工具共用 IO 原语测试（dictio::）
//
// 这里钉的是 DictIo 从 DedupEngine.cpp 匿名命名空间搬出来之后的行为：
// 字典过滤 / 合并 / 拆分三个新引擎直接依赖它，**不再经过 DedupEngine**，
// 所以「去重页的回归网」（test_dict_dedup）覆盖不到 dictio 自身。
// 本文件是那几个公共原语的直接测试。
//
// 覆盖：
//   1. hasTextExtension 的扩展名白名单与大小写无关性
//   2. expand 的顺序 / 相对路径 / 扩展名过滤 / 重复输入去重 / 警告
//   3. outputPathFor 的 InPlace vs OutputDir
//   4. allocateOutputPaths 的「按原始下标返回」契约与同名冲突改名
//   5. writeAtomically 的 .part + rename / 回滚 / 覆盖既有目标
//   6. removePart 删 .part

#include "../src/dict/DictIo.h"
#include "../src/utils/PathUtils.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtTest/QtTest>

#include <filesystem>
#include <fstream>
#include <numeric>
#include <string>
#include <vector>

using namespace wifitools;
namespace fs = std::filesystem;

namespace {

std::vector<std::string> utf8List(std::initializer_list<QString> items)
{
    std::vector<std::string> v;
    for (const auto& s : items)
        v.push_back(s.toUtf8().toStdString());
    return v;
}

class Fixture
{
public:
    Fixture()
    {
        Q_ASSERT(dir.isValid());
    }
    QString qroot() const { return dir.path(); }
    fs::path root() const { return fs::path(dir.path().toStdWString()); }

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
    QString writeLines(const QString& rel, const QStringList& lines)
    {
        QByteArray c;
        for (const auto& l : lines)
            c += l.toUtf8() + '\n';
        return write(rel, c);
    }
    QByteArray readBytes(const QString& full) const
    {
        QFile f(full);
        if (!f.open(QIODevice::ReadOnly))
            return {};
        return f.readAll();
    }
    bool exists(const QString& p) const { return QFileInfo::exists(p); }
    /// ⚠️ Fixture 里所有 exists() 调用都必须给**绝对**路径：QFileInfo 解析相对路径时
    /// 用的是进程 CWD（ctest 下是源码目录），不是临时目录，会静默返回 false。
    QString abs(const QString& rel) const { return qroot() + QLatin1Char('/') + rel; }

private:
    QTemporaryDir dir;
};

std::vector<std::size_t> identityOrder(std::size_t n)
{
    std::vector<std::size_t> v(n);
    std::iota(v.begin(), v.end(), 0);
    return v;
}

} // namespace

class TestDictIo : public QObject
{
    Q_OBJECT

private slots:
    // ── hasTextExtension ────────────────────────────────────────────────
    void hasTextExtension_acceptsWhitelistIgnoringCase();
    void hasTextExtension_rejectsOthers();

    // ── expand ──────────────────────────────────────────────────────────
    void expand_returnsEmptyForMissingOrEmptyInput();
    void expand_fileOrderFollowsInputOrder();
    void expand_directoryIsSortedByRelativePath();
    void expand_nonRecursiveStaysFlat();
    void expand_extensionFilterDropsUnknownFiles();
    void expand_duplicateInputsSkippedWithWarning();
    void expand_sameFileViaDirectoryAndFileIsDeduplicated();
    void expand_sizeFieldIsPopulated();

    // ── outputPathFor ───────────────────────────────────────────────────
    void outputPathFor_inPlaceReturnsSource();
    void outputPathFor_outputDirJoinsRelativePath();

    // ── allocateOutputPaths ─────────────────────────────────────────────
    void allocateOutputPaths_inPlaceReturnsSources();
    void allocateOutputPaths_indexesByOriginalOrderNotByOrder();
    void allocateOutputPaths_renamesOnCollisionWithWarning();
    void allocateOutputPaths_renamesCaseOnlyCollisionOnWindows();
    void allocateOutputPaths_handlesMissingOrderSlots();

    // ── writeAtomically ─────────────────────────────────────────────────
    void writeAtomically_createsFileAndParents();
    void writeAtomically_failureLeavesNoPart();
    void writeAtomically_overwritesExistingTarget();
    void writeAtomically_renamesAwayStalePart();

    // ── removePart ──────────────────────────────────────────────────────
    void removePart_deletesPartFileOnly();
};

// ── hasTextExtension ───────────────────────────────────────────────────────

void TestDictIo::hasTextExtension_acceptsWhitelistIgnoringCase()
{
    using namespace wifitools::dictio;
    // ⚠️ 路径一律经 PathUtils::toPath 从 QString 构造：`fs::path(const char*)`
    // 在 Windows 上走窄码页转换，遇到中文会抛 std::filesystem::filesystem_error。
    const auto hasExt = [](const QString& name) {
        return hasTextExtension(PathUtils::toPath(name));
    };
    for (const QString& p : {QStringLiteral("a.txt"), QStringLiteral("a.TXT"),
                             QStringLiteral("a.Txt"), QStringLiteral("b.dic"),
                             QStringLiteral("c.lst"), QStringLiteral("d.list"),
                             QStringLiteral("e.dict"), QStringLiteral("f.text"),
                             QStringLiteral("中文名.txt")})
        QVERIFY2(hasExt(p), qPrintable(p));
}

void TestDictIo::hasTextExtension_rejectsOthers()
{
    using namespace wifitools::dictio;
    for (const QString& p : {QStringLiteral("a.pcap"), QStringLiteral("a.png"),
                             QStringLiteral("a.exe"), QStringLiteral("a.txt.exe"),
                             QStringLiteral("a."), QStringLiteral("a.bak"),
                             QStringLiteral("a.bAk"),
                             // .txt.bak 的 extension() 是 .bak，不在白名单内
                             QStringLiteral("a.txt.bak"),
                             // 无扩展名的文件不在白名单内（扩展名过滤只认那 6 种）
                             QStringLiteral("无扩展名"), QStringLiteral("noext")})
        QVERIFY2(!hasTextExtension(PathUtils::toPath(p)), qPrintable(p));
}

// ── expand ────────────────────────────────────────────────────────────────

void TestDictIo::expand_returnsEmptyForMissingOrEmptyInput()
{
    using namespace wifitools::dictio;
    Fixture fx;
    QVERIFY(expand({}, true, true).empty());
    QVERIFY(expand(utf8List({fx.qroot() + QStringLiteral("/nope.txt")}), true, true).empty());
    // 空目录展开 0 个文件（不产生警告，由调用方决定怎么提示）
    QDir().mkpath(fx.qroot() + QStringLiteral("/emptyDir"));
    QVERIFY(expand(utf8List({fx.qroot() + QStringLiteral("/emptyDir")}), true, true).empty());
}

void TestDictIo::expand_fileOrderFollowsInputOrder()
{
    using namespace wifitools::dictio;
    Fixture fx;
    fx.writeLines(QStringLiteral("c.txt"), {QStringLiteral("3")});
    fx.writeLines(QStringLiteral("a.txt"), {QStringLiteral("1")});
    fx.writeLines(QStringLiteral("b.txt"), {QStringLiteral("2")});

    // 勾选顺序 = c, a, b → 展开顺序必须原样保持（不做任何排序）
    const auto files = expand(utf8List({fx.qroot() + QStringLiteral("/c.txt"),
                                        fx.qroot() + QStringLiteral("/a.txt"),
                                        fx.qroot() + QStringLiteral("/b.txt")}),
                              true, true);
    QCOMPARE(files.size(), std::size_t(3));
    QCOMPARE(QFileInfo(QString::fromStdWString(files[0].src.wstring())).fileName(),
             QStringLiteral("c.txt"));
    QCOMPARE(QFileInfo(QString::fromStdWString(files[1].src.wstring())).fileName(),
             QStringLiteral("a.txt"));
    QCOMPARE(QFileInfo(QString::fromStdWString(files[2].src.wstring())).fileName(),
             QStringLiteral("b.txt"));
}

void TestDictIo::expand_directoryIsSortedByRelativePath()
{
    using namespace wifitools::dictio;
    Fixture fx;
    fx.writeLines(QStringLiteral("d/z.txt"), {QStringLiteral("z")});
    fx.writeLines(QStringLiteral("d/a.txt"), {QStringLiteral("a")});
    fx.writeLines(QStringLiteral("d/m/b.txt"), {QStringLiteral("b")});
    fx.writeLines(QStringLiteral("d/m/a.txt"), {QStringLiteral("a2")});

    const auto files = expand(utf8List({fx.qroot() + QStringLiteral("/d")}), true, true);
    QStringList names;
    for (const auto& f : files)
        names << QString::fromStdWString(f.rel.wstring()).replace(QLatin1Char('\\'), QLatin1Char('/'));
    // 相对路径字典序：d/a.txt < d/m/a.txt < d/m/b.txt < d/z.txt
    QCOMPARE(names, QStringList({QStringLiteral("a.txt"), QStringLiteral("m/a.txt"),
                                 QStringLiteral("m/b.txt"), QStringLiteral("z.txt")}));
}

void TestDictIo::expand_nonRecursiveStaysFlat()
{
    using namespace wifitools::dictio;
    Fixture fx;
    fx.writeLines(QStringLiteral("d/a.txt"), {QStringLiteral("a")});
    fx.writeLines(QStringLiteral("d/sub/b.txt"), {QStringLiteral("b")});

    const auto flat = expand(utf8List({fx.qroot() + QStringLiteral("/d")}), false, true);
    QCOMPARE(flat.size(), std::size_t(1));
    QCOMPARE(QString::fromStdWString(flat[0].rel.wstring()), QStringLiteral("a.txt"));

    const auto deep = expand(utf8List({fx.qroot() + QStringLiteral("/d")}), true, true);
    QCOMPARE(deep.size(), std::size_t(2));
}

void TestDictIo::expand_extensionFilterDropsUnknownFiles()
{
    using namespace wifitools::dictio;
    Fixture fx;
    fx.writeLines(QStringLiteral("d/keep.txt"), {QStringLiteral("k")});
    fx.write(QStringLiteral("d/skip.pcap"), QByteArray("x"));

    const auto filtered = expand(utf8List({fx.qroot() + QStringLiteral("/d")}), true, true);
    QCOMPARE(filtered.size(), std::size_t(1));
    QCOMPARE(QString::fromStdWString(filtered[0].rel.wstring()), QStringLiteral("keep.txt"));

    // 关掉扩展名过滤后两个都收（.pcap 也会作为「字典」被处理）
    const auto all = expand(utf8List({fx.qroot() + QStringLiteral("/d")}), true, false);
    QCOMPARE(all.size(), std::size_t(2));
}

void TestDictIo::expand_duplicateInputsSkippedWithWarning()
{
    using namespace wifitools::dictio;
    Fixture fx;
    const QString a = fx.writeLines(QStringLiteral("a.txt"), {QStringLiteral("1")});

    std::vector<QString> warnings;
    const auto files = expand(utf8List({a, a}), true, true, &warnings);
    QCOMPARE(files.size(), std::size_t(1));
    QCOMPARE(warnings.size(), std::size_t(1));
    QVERIFY(warnings[0].contains(QStringLiteral("重复")));
}

void TestDictIo::expand_sameFileViaDirectoryAndFileIsDeduplicated()
{
    using namespace wifitools::dictio;
    Fixture fx;
    fx.writeLines(QStringLiteral("d/a.txt"), {QStringLiteral("1")});
    fx.writeLines(QStringLiteral("d/b.txt"), {QStringLiteral("2")});

    // 先勾目录再单勾其中一个文件 → 该文件只应出现一次
    std::vector<QString> warnings;
    const auto files = expand(utf8List({fx.qroot() + QStringLiteral("/d"),
                                        fx.qroot() + QStringLiteral("/d/a.txt")}),
                              true, true, &warnings);
    QCOMPARE(files.size(), std::size_t(2));
    QCOMPARE(warnings.size(), std::size_t(1));
}

void TestDictIo::expand_sizeFieldIsPopulated()
{
    using namespace wifitools::dictio;
    Fixture fx;
    const QString a = fx.write(QStringLiteral("a.txt"), QByteArray(1234, 'x'));

    const auto files = expand(utf8List({a}), true, true);
    QCOMPARE(files.size(), std::size_t(1));
    QCOMPARE(files[0].size, std::uint64_t(1234));
}

// ── outputPathFor ──────────────────────────────────────────────────────────

void TestDictIo::outputPathFor_inPlaceReturnsSource()
{
    using namespace wifitools::dictio;
    SourceFile sf;
    sf.src = PathUtils::toPath(QStringLiteral("X:/a/b.txt"));
    sf.rel = PathUtils::toPath(QStringLiteral("b.txt"));
    QCOMPARE(outputPathFor(sf, PathUtils::toPath(QStringLiteral("X:/out")), true), sf.src);
}

void TestDictIo::outputPathFor_outputDirJoinsRelativePath()
{
    using namespace wifitools::dictio;
    SourceFile sf;
    sf.src = PathUtils::toPath(QStringLiteral("X:/src/sub/b.txt"));
    sf.rel = PathUtils::toPath(QStringLiteral("sub/b.txt"));
    const auto p = outputPathFor(sf, PathUtils::toPath(QStringLiteral("X:/out")), false);
    QCOMPARE(QString::fromStdWString(p.wstring()).replace(QLatin1Char('\\'), QLatin1Char('/')),
             QStringLiteral("X:/out/sub/b.txt"));
}

// ── allocateOutputPaths ───────────────────────────────────────────────────

void TestDictIo::allocateOutputPaths_inPlaceReturnsSources()
{
    using namespace wifitools::dictio;
    std::vector<SourceFile> files(3);
    files[0].src = PathUtils::toPath(QStringLiteral("X:/a.txt"));
    files[1].src = PathUtils::toPath(QStringLiteral("X:/b.txt"));
    files[2].src = PathUtils::toPath(QStringLiteral("X:/c.txt"));
    const auto out = allocateOutputPaths(files, identityOrder(3),
                                         PathUtils::toPath(QStringLiteral("X:/out")), true);
    QCOMPARE(out.size(), std::size_t(3));
    for (std::size_t i = 0; i < 3; ++i)
        QCOMPARE(out[i], files[i].src);
}

void TestDictIo::allocateOutputPaths_indexesByOriginalOrderNotByOrder()
{
    using namespace wifitools::dictio;
    // files = [x, a, b]；处理顺序 order = [2, 0, 1]（b 先、x 再、a 最后）
    // 返回值必须按下标对齐 files（out[0] 是 x 的路径），而不是按 order 的位置。
    std::vector<SourceFile> files(3);
    files[0].src = PathUtils::toPath(QStringLiteral("X:/x.txt"));
    files[0].rel = PathUtils::toPath(QStringLiteral("x.txt"));
    files[1].src = PathUtils::toPath(QStringLiteral("X:/a.txt"));
    files[1].rel = PathUtils::toPath(QStringLiteral("a.txt"));
    files[2].src = PathUtils::toPath(QStringLiteral("X:/b.txt"));
    files[2].rel = PathUtils::toPath(QStringLiteral("b.txt"));

    const auto out = allocateOutputPaths(files, {2, 0, 1},
                                         PathUtils::toPath(QStringLiteral("X:/out")), false);
    QCOMPARE(out.size(), std::size_t(3));
    QCOMPARE(out[0].filename(), fs::path(std::wstring(L"x.txt")));
    QCOMPARE(out[1].filename(), fs::path(std::wstring(L"a.txt")));
    QCOMPARE(out[2].filename(), fs::path(std::wstring(L"b.txt")));
}

void TestDictIo::allocateOutputPaths_renamesOnCollisionWithWarning()
{
    using namespace wifitools::dictio;
    // 两个不同源目录下的同名文件 → 展开后 rel 都是 a.txt → 输出路径冲突
    std::vector<SourceFile> files(2);
    files[0].src = PathUtils::toPath(QStringLiteral("X:/p/a.txt"));
    files[0].rel = PathUtils::toPath(QStringLiteral("a.txt"));
    files[1].src = PathUtils::toPath(QStringLiteral("X:/q/a.txt"));
    files[1].rel = PathUtils::toPath(QStringLiteral("a.txt"));

    std::vector<QString> warnings;
    const auto out = allocateOutputPaths(files, identityOrder(2),
                                         PathUtils::toPath(QStringLiteral("X:/out")),
                                         false, &warnings);
    QCOMPARE(out.size(), std::size_t(2));
    QCOMPARE(QString::fromStdWString(out[0].filename().wstring()), QStringLiteral("a.txt"));
    QCOMPARE(QString::fromStdWString(out[1].filename().wstring()), QStringLiteral("a (2).txt"));
    QCOMPARE(warnings.size(), std::size_t(1));
    QVERIFY(warnings[0].contains(QStringLiteral("同名冲突")));

    // 三个同名 → 依次 (2)(3)
    files.push_back(files[1]);
    files[2].src = PathUtils::toPath(QStringLiteral("X:/r/a.txt"));
    const auto out3 = allocateOutputPaths(files, identityOrder(3),
                                          PathUtils::toPath(QStringLiteral("X:/out")), false);
    QCOMPARE(QString::fromStdWString(out3[2].filename().wstring()), QStringLiteral("a (3).txt"));
}

// I-2：Windows 不区分大小写，a.txt 与 A.txt 同目录输出会互覆盖 → 必须改名。
void TestDictIo::allocateOutputPaths_renamesCaseOnlyCollisionOnWindows()
{
    using namespace wifitools::dictio;
    std::vector<SourceFile> files(2);
    files[0].src = PathUtils::toPath(QStringLiteral("X:/p/a.txt"));
    files[0].rel = PathUtils::toPath(QStringLiteral("a.txt"));
    files[1].src = PathUtils::toPath(QStringLiteral("X:/q/A.txt"));
    files[1].rel = PathUtils::toPath(QStringLiteral("A.txt"));

    std::vector<QString> warnings;
    const auto out = allocateOutputPaths(files, identityOrder(2),
                                         PathUtils::toPath(QStringLiteral("X:/out")),
                                         false, &warnings);
    QCOMPARE(out.size(), std::size_t(2));
    QVERIFY(out[0].filename() != out[1].filename());
    QCOMPARE(warnings.size(), std::size_t(1));
    QVERIFY(warnings[0].contains(QStringLiteral("同名冲突")));
}

void TestDictIo::allocateOutputPaths_handlesMissingOrderSlots()
{
    using namespace wifitools::dictio;
    std::vector<SourceFile> files(3);
    for (int i = 0; i < 3; ++i) {
        files[i].src = PathUtils::toPath(QStringLiteral("X:/f%1.txt").arg(i));
        files[i].rel = PathUtils::toPath(QStringLiteral("f%1.txt").arg(i));
    }
    // order 长度不足：契约上不会发生，但必须给出可用的兜底路径而不是空路径
    const auto out = allocateOutputPaths(files, {0},
                                         PathUtils::toPath(QStringLiteral("X:/out")), false);
    QCOMPARE(out.size(), std::size_t(3));
    for (const auto& p : out)
        QVERIFY(!p.empty());
}

// ── writeAtomically ───────────────────────────────────────────────────────

void TestDictIo::writeAtomically_createsFileAndParents()
{
    using namespace wifitools::dictio;
    Fixture fx;
    const fs::path target = fx.root() / L"sub" / L"deep" / L"out.txt";
    std::string err;
    QVERIFY2(writeAtomically(target, [](std::ofstream& o) {
                  o << "hello\n";
                  return true;
              }, &err), err.c_str());
    QCOMPARE(fx.readBytes(QString::fromStdWString(target.wstring())), QByteArray("hello\n"));
    QVERIFY(!QFileInfo::exists(QString::fromStdWString((target.wstring() + L".part"))));
}

void TestDictIo::writeAtomically_failureLeavesNoPart()
{
    using namespace wifitools::dictio;
    Fixture fx;
    const fs::path target = fx.root() / L"out.txt";
    std::string err;
    // produce 返回 false → 回滚：不产出目标文件、.part 也必须删掉
    QVERIFY(!writeAtomically(target, [](std::ofstream&) { return false; }, &err));
    QVERIFY(!QFileInfo::exists(QString::fromStdWString(target.wstring())));
    QVERIFY(!QFileInfo::exists(QString::fromStdWString((target.wstring() + L".part"))));
    // 半途写了一点也算失败（模拟磁盘满）
    QVERIFY(!writeAtomically(target,
                             [](std::ofstream& o) {
                                 o << "partial";
                                 return false;
                             },
                             &err));
    QVERIFY(!QFileInfo::exists(QString::fromStdWString((target.wstring() + L".part"))));
}

void TestDictIo::writeAtomically_overwritesExistingTarget()
{
    using namespace wifitools::dictio;
    Fixture fx;
    const fs::path target = fx.root() / L"out.txt";
    QVERIFY(writeAtomically(target, [](std::ofstream& o) {
        o << "old\n";
        return true;
    }, nullptr));
    QVERIFY(writeAtomically(target, [](std::ofstream& o) {
        o << "new\n";
        return true;
    }, nullptr));
    QCOMPARE(fx.readBytes(QString::fromStdWString(target.wstring())), QByteArray("new\n"));
}

void TestDictIo::writeAtomically_renamesAwayStalePart()
{
    using namespace wifitools::dictio;
    Fixture fx;
    const fs::path target = fx.root() / L"out.txt";
    // 上次运行崩溃留下的 .part 必须被本次写入覆盖掉，不能让新内容与旧残渣拼在一起
    fx.write(QStringLiteral("out.txt.part"), QByteArray("STALE-GARBAGE"));
    QVERIFY(writeAtomically(target, [](std::ofstream& o) {
        o << "fresh\n";
        return true;
    }, nullptr));
    QCOMPARE(fx.readBytes(QString::fromStdWString(target.wstring())), QByteArray("fresh\n"));
    QVERIFY(!fx.exists(fx.abs(QStringLiteral("out.txt.part"))));
}

// ── removePart ────────────────────────────────────────────────────────────

void TestDictIo::removePart_deletesPartFileOnly()
{
    using namespace wifitools::dictio;
    Fixture fx;
    // ⚠️ Fixture::write()/writeLines() 自己会拼 qroot()，所以**只能传相对路径**
// （传绝对路径会变成 <tmp>/<tmp>/out.txt，文件写进了多套一层的目录里）。
    fx.writeLines(QStringLiteral("out.txt"), {QStringLiteral("keep")});
    fx.writeLines(QStringLiteral("out.txt.part"), {QStringLiteral("drop")});

    const fs::path target = fx.root() / L"out.txt";
    removePart(target);
    QVERIFY(fx.exists(fx.abs(QStringLiteral("out.txt"))));
    QVERIFY(!fx.exists(fx.abs(QStringLiteral("out.txt.part"))));

    // 目标不存在时也不该抛异常（幂等收尾）
    removePart(target);
    removePart(fs::path(fx.qroot().toStdWString()) / L"nope.txt");
}

QTEST_MAIN(TestDictIo)
#include "test_dict_io.moc"