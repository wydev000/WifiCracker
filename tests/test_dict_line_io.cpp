// 字典底层读写测试：DictLineReader / LineHasher / FingerprintSet / ExternalSorter
//
// 这里钉的是最容易悄悄错掉、又最难从上层看出来的行为：
//   - 行尾分隔符的四种形态（\n / \r\n / 裸 \r / 文件末尾无分隔符）与「末尾不产出多余空行」
//   - \r\n 正好跨读取块边界时不能被拆成两个分隔符（多产出一个空行）
//   - 行内容按字节原样取出：含 \0、多字节 UTF-8/GBK 都不许被截断或转码
//   - 128 位指纹：相同字节恒等、不同字节不等、{0,0} 被避开（哈希表空槽标记）
//   - 外排器：内存直排与溢写归并产出同一序列，多趟归并、取消、临时文件清理

#include "../src/dict/DictLineReader.h"
#include "../src/dict/ExternalSorter.h"
#include "../src/dict/FingerprintSet.h"
#include "../src/dict/LineHasher.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest/QtTest>

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

using namespace wifitools;

namespace {

/// 写一个测试用文件并返回路径（内容按字节写，不做任何编码转换）
std::filesystem::path writeRaw(const QTemporaryDir& dir, const QString& name, const QByteArray& data)
{
    const auto path = std::filesystem::path(dir.path().toStdWString()) / name.toStdWString();
    QFile f(QString::fromStdWString(path.wstring()));
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return {};
    f.write(data);
    f.close();
    return path;
}

/// 读完整个文件的所有行
std::vector<std::string> readAllLines(const std::filesystem::path& p)
{
    std::vector<std::string> out;
    DictLineReader r(p);
    while (auto l = r.next())
        out.emplace_back(*l);
    return out;
}

QString tmpPath(const QTemporaryDir& dir)
{
    return QString::fromStdWString(std::filesystem::path(dir.path().toStdWString()).wstring());
}

} // namespace

class TestDictLineIo : public QObject
{
    Q_OBJECT

private slots:
    // ── DictLineReader：行尾形态 ──────────────────────────────────────────
    void reader_lfOnly();
    void reader_crlfStripsCarriageReturn();
    void reader_bareCrIsASeparator();
    void reader_mixedLineEndings();
    void reader_noTrailingNewlineKeepsLastLine();
    void reader_trailingNewlineDoesNotMakeExtraEmptyLine();
    void reader_emptyFileYieldsNoLines();
    void reader_onlyNewlineYieldsOneEmptyLine();
    void reader_consecutiveSeparatorsYieldEmptyLines();

    // ── DictLineReader：跨块边界 ──────────────────────────────────────────
    void reader_crlfAcrossChunkBoundary();
    void reader_crAtLastByteOfChunk();
    void reader_longLineSpanningManyChunks();
    void reader_exactChunkSize();
    void reader_binaryContentPreserved();

    // ── LineHasher ───────────────────────────────────────────────────────
    void hasher_equalForEqualBytes();
    void hasher_differsForDifferentBytes();
    void hasher_neverProducesZeroFingerprint();
    void hasher_stabilityAcrossCalls();
    void normalize_trimBlankAndLowerCase();

    // ── FingerprintSet ───────────────────────────────────────────────────
    void set_insertReportsNewAndDuplicate();
    void set_growsPastLoadFactor();
    void set_hardCapStopsGrowth();
    void set_manyRandomFingerprintsAllFound();

    // ── ExternalSorter ───────────────────────────────────────────────────
    void sorter_sortsInMemoryWithoutSpilling();
    void sorter_forcedSpillSortsIdentically();
    void sorter_multiPassMerge();
    void sorter_cancelStopsRun();
    void sorter_cleansUpTempFiles();

private:
    static bool isSorted(const std::vector<std::uint64_t>& v)
    {
        return std::is_sorted(v.begin(), v.end());
    }
};

// ══════════════════════ DictLineReader ══════════════════════

void TestDictLineIo::reader_lfOnly()
{
    QTemporaryDir dir;
    const auto p = writeRaw(dir, u8"a.txt", QByteArray("abc\ndef\nghi\n"));
    const auto lines = readAllLines(p);
    QCOMPARE(lines.size(), std::size_t(3));
    QCOMPARE(QString::fromStdString(lines[0]), QStringLiteral("abc"));
    QCOMPARE(QString::fromStdString(lines[2]), QStringLiteral("ghi"));
}

void TestDictLineIo::reader_crlfStripsCarriageReturn()
{
    QTemporaryDir dir;
    const auto p = writeRaw(dir, "crlf.txt", QByteArray("abc\r\ndef\r\n"));
    const auto lines = readAllLines(p);
    QCOMPARE(lines.size(), std::size_t(2));
    QCOMPARE(QString::fromStdString(lines[0]), QStringLiteral("abc"));
    QCOMPARE(QString::fromStdString(lines[1]), QStringLiteral("def"));
}

void TestDictLineIo::reader_bareCrIsASeparator()
{
    QTemporaryDir dir;
    const auto p = writeRaw(dir, "cr.txt", QByteArray("abc\rdef\r"));
    const auto lines = readAllLines(p);
    QCOMPARE(lines.size(), std::size_t(2));
    QCOMPARE(QString::fromStdString(lines[0]), QStringLiteral("abc"));
    QCOMPARE(QString::fromStdString(lines[1]), QStringLiteral("def"));
}

void TestDictLineIo::reader_mixedLineEndings()
{
    QTemporaryDir dir;
    const auto p = writeRaw(dir, "mix.txt", QByteArray("a\r\nb\rc\nd\r\n\r\ne"));
    const auto lines = readAllLines(p);
    QCOMPARE(lines.size(), std::size_t(6));
    QCOMPARE(QString::fromStdString(lines[0]), QStringLiteral("a"));
    QCOMPARE(QString::fromStdString(lines[1]), QStringLiteral("b"));
    QCOMPARE(QString::fromStdString(lines[2]), QStringLiteral("c"));
    QCOMPARE(QString::fromStdString(lines[3]), QStringLiteral("d"));
    // "\r\n\r\n" = 一个分隔符 + 一个空行 + 一个分隔符 → 中间那个是空行
    QVERIFY(lines[4].empty());
    QCOMPARE(QString::fromStdString(lines[5]), QStringLiteral("e"));
}

void TestDictLineIo::reader_noTrailingNewlineKeepsLastLine()
{
    QTemporaryDir dir;
    const auto p = writeRaw(dir, "tail.txt", QByteArray("a\nb\nc"));
    const auto lines = readAllLines(p);
    QCOMPARE(lines.size(), std::size_t(3));
    QCOMPARE(QString::fromStdString(lines.back()), QStringLiteral("c"));
}

void TestDictLineIo::reader_trailingNewlineDoesNotMakeExtraEmptyLine()
{
    QTemporaryDir dir;
    const auto p = writeRaw(dir, "t2.txt", QByteArray("a\nb\n"));
    // "a\nb\n" 是 2 行，不是 3 行
    QCOMPARE(readAllLines(p).size(), std::size_t(2));
}

void TestDictLineIo::reader_emptyFileYieldsNoLines()
{
    QTemporaryDir dir;
    const auto p = writeRaw(dir, "empty.txt", QByteArray(""));
    DictLineReader r(p);
    QVERIFY(r.isOpen());
    QVERIFY(!r.next().has_value());
    QCOMPARE(r.lineCount(), std::uint64_t(0));
}

void TestDictLineIo::reader_onlyNewlineYieldsOneEmptyLine()
{
    QTemporaryDir dir;
    const auto p = writeRaw(dir, "nl.txt", QByteArray("\n"));
    const auto lines = readAllLines(p);
    QCOMPARE(lines.size(), std::size_t(1));
    QVERIFY(lines[0].empty());
}

void TestDictLineIo::reader_consecutiveSeparatorsYieldEmptyLines()
{
    QTemporaryDir dir;
    const auto p = writeRaw(dir, "empty-lines.txt", QByteArray("a\n\n\nb\n"));
    const auto lines = readAllLines(p);
    QCOMPARE(lines.size(), std::size_t(4));
    QCOMPARE(QString::fromStdString(lines[0]), QStringLiteral("a"));
    QVERIFY(lines[1].empty());
    QVERIFY(lines[2].empty());
    QCOMPARE(QString::fromStdString(lines[3]), QStringLiteral("b"));
}

// ── 跨块边界：这组是"看代码看不出来、单测一次就中招"的坑 ──────────────

void TestDictLineIo::reader_crlfAcrossChunkBoundary()
{
    QTemporaryDir dir;
    // 让 '\r' 恰好落在第 1 个块的最后字节（index = kChunkBytes-1）、'\n' 落在第 2 个块的首字节。
    // 读法若只在块内判断 \r\n，这里就会把一个分隔符拆成两个、多吐一个空行。
    const std::string filler(DictLineReader::kChunkBytes - 1, 'x');
    QByteArray data;
    data.reserve(DictLineReader::kChunkBytes + 64);
    data.append(filler.data(), static_cast<qsizetype>(filler.size()));
    data.append("\r\ntail"); // '\r' 正好是块内最后一字节，'\n' 是下一块第一字节
    const auto p = writeRaw(dir, "boundary.txt", data);

    const auto lines = readAllLines(p);
    QCOMPARE(lines.size(), std::size_t(2));
    QCOMPARE(lines[0].size(), filler.size());
    QCOMPARE(QString::fromStdString(lines[1]), QStringLiteral("tail"));
}

void TestDictLineIo::reader_crAtLastByteOfChunk()
{
    QTemporaryDir dir;
    // 同上，但用裸 \r + \n 组合，且第一行自带一个完整分隔符，确认多行场景也没问题
    const std::string pad(DictLineReader::kChunkBytes - 1, 'y');
    QByteArray data;
    data.reserve(DictLineReader::kChunkBytes + 64);
    data.append("head\r");
    data.append(pad.data(), static_cast<qsizetype>(pad.size()));
    data.append("\r\nsecond");
    const auto p = writeRaw(dir, "cr-last.txt", data);

    const auto lines = readAllLines(p);
    QCOMPARE(lines.size(), std::size_t(3));
    QCOMPARE(QString::fromStdString(lines[0]), QStringLiteral("head"));
    QCOMPARE(lines[1].size(), pad.size());
    QCOMPARE(QString::fromStdString(lines[2]), QStringLiteral("second"));
}

void TestDictLineIo::reader_longLineSpanningManyChunks()
{
    QTemporaryDir dir;
    // 单行超过 3 个块：验证跨块拼接不丢字节
    const std::string longLine(DictLineReader::kChunkBytes * 3 + 17, 'z');
    QByteArray data(longLine.data(), static_cast<qsizetype>(longLine.size()));
    data.append("\nsecond");
    const auto p = writeRaw(dir, "long.txt", data);

    const auto lines = readAllLines(p);
    QCOMPARE(lines.size(), std::size_t(2));
    QCOMPARE(lines[0].size(), longLine.size());
    QCOMPARE(lines[0], longLine);
    QCOMPARE(QString::fromStdString(lines[1]), QStringLiteral("second"));
}

void TestDictLineIo::reader_exactChunkSize()
{
    QTemporaryDir dir;
    // 恰好一个块：既不能丢最后一行，也不能多产空行
    const std::string line(DictLineReader::kChunkBytes - 1, 'q'); // + '\n' = 恰好一块
    QByteArray data(line.data(), static_cast<qsizetype>(line.size()));
    data.append('\n');
    const auto p = writeRaw(dir, "exact.txt", data);

    const auto lines = readAllLines(p);
    QCOMPARE(lines.size(), std::size_t(1));
    QCOMPARE(lines[0].size(), line.size());
}

void TestDictLineIo::reader_binaryContentPreserved()
{
    QTemporaryDir dir;
    // 行内容含 \0、含多字节 UTF-8 与 GBK 字节：必须原样取出
    QByteArray data;
    data.append("a\0b", 3);
    data.append('\n');
    data.append("\xe4\xb8\xad\xe6\x96\x87", 6);   // UTF-8 中文
    data.append('\n');
    data.append("\xd6\xd0\xce\xc4", 4);          // GBK 中文
    data.append('\n');
    const auto p = writeRaw(dir, "bin.txt", data);

    DictLineReader r(p);
    auto l1 = r.next();
    QVERIFY(l1.has_value());
    QCOMPARE(QByteArray(l1->data(), static_cast<qsizetype>(l1->size())), QByteArray("a\0b", 3));
    auto l2 = r.next();
    QVERIFY(l2.has_value());
    QCOMPARE(QString::fromUtf8(l2->data(), static_cast<qsizetype>(l2->size())),
             QStringLiteral("中文"));
    auto l3 = r.next();
    QVERIFY(l3.has_value());
    QCOMPARE(QByteArray(l3->data(), static_cast<qsizetype>(l3->size())),
             QByteArray("\xd6\xd0\xce\xc4", 4));
    QVERIFY(!r.next().has_value());
}

// ══════════════════════ LineHasher ══════════════════════

void TestDictLineIo::hasher_equalForEqualBytes()
{
    const std::string a = "12345678";
    const std::string b = "12345678";
    QVERIFY(hashLine(a) == hashLine(b));
    QVERIFY(!(hashLine(a) != hashLine(b)));
}

void TestDictLineIo::hasher_differsForDifferentBytes()
{
    // 逐位改动都要产生不同指纹（1/2 概率的双 64 位也会命中，等价于测了 2^-128 的碰撞）
    const std::string base = "password123";
    for (std::size_t i = 0; i < base.size(); ++i) {
        std::string other = base;
        other[i] = static_cast<char>(other[i] ^ 0x01);
        QVERIFY(hashLine(base) != hashLine(other));
    }
    QVERIFY(hashLine(std::string("")) != hashLine(std::string(" ")));
    QVERIFY(hashLine(std::string("ab")) != hashLine(std::string("ba")));
}

void TestDictLineIo::hasher_neverProducesZeroFingerprint()
{
    // {0,0} 是哈希表的空槽标记，hashLine 必须永远避开它
    QVERIFY(hashLine(std::string("")).hi != 0 || hashLine(std::string("")).lo != 0);
    for (int i = 0; i < 1000; ++i) {
        const auto fp = hashLine(std::to_string(i));
        QVERIFY(fp.hi != 0 || fp.lo != 0);
    }
}

void TestDictLineIo::hasher_stabilityAcrossCalls()
{
    // 指纹必须可复现：外排的临时文件把指纹原样写盘再读回，指纹变了整条管线就错
    const auto fp1 = hashLine("reproducible");
    for (int i = 0; i < 10; ++i)
        QVERIFY(hashLine("reproducible") == fp1);
}

void TestDictLineIo::normalize_trimBlankAndLowerCase()
{
    QCOMPARE(QString::fromStdString(normalizeLine("  abc  ", true, false)),
             QStringLiteral("abc"));
    QCOMPARE(QString::fromStdString(normalizeLine("ABC", false, true)), QStringLiteral("abc"));
    QCOMPARE(QString::fromStdString(normalizeLine(" Ab C ", true, true)), QStringLiteral("ab c"));
    // 不开任何开关 = 原样
    QCOMPARE(QString::fromStdString(normalizeLine(" Ab C ", false, false)), QStringLiteral(" Ab C "));
    // 只动 ASCII，非 ASCII 字节不许被"转换"
    const std::string utf8 = "\xe4\xb8\xad";
    QCOMPARE(normalizeLine(utf8, true, true), utf8);
}

// ══════════════════════ FingerprintSet ══════════════════════

void TestDictLineIo::set_insertReportsNewAndDuplicate()
{
    FingerprintSet s;
    QVERIFY(s.insert(hashLine("a")));
    QVERIFY(!s.insert(hashLine("a")));
    QVERIFY(s.contains(hashLine("a")));
    QVERIFY(!s.contains(hashLine("b")));
    QCOMPARE(s.size(), std::size_t(1));
    QVERIFY(!s.overflowed());
}

void TestDictLineIo::set_growsPastLoadFactor()
{
    FingerprintSet s(16);
    s.reserve(10);
    const std::size_t before = s.bytesUsed();
    // 远超初始容量，必须扩容且仍全部可查
    for (int i = 0; i < 2000; ++i)
        QVERIFY(s.insert(hashLine(std::to_string(i))));
    QCOMPARE(s.size(), std::size_t(2000));
    QVERIFY(s.bytesUsed() > before);
    for (int i = 0; i < 2000; ++i)
        QVERIFY(s.contains(hashLine(std::to_string(i))));
    // 重复插入不改变大小
    for (int i = 0; i < 2000; ++i)
        QVERIFY(!s.insert(hashLine(std::to_string(i))));
    QCOMPARE(s.size(), std::size_t(2000));
}

void TestDictLineIo::set_hardCapStopsGrowth()
{
    FingerprintSet s;
    s.setHardCap(1024 * 16); // 16 KiB = 1024 个槽位
    int inserted = 0;
    for (int i = 0; i < 100000 && !s.overflowed(); ++i) {
        if (s.insert(hashLine(std::to_string(i))))
            ++inserted;
    }
    QVERIFY(s.overflowed());
    QVERIFY(inserted > 0);
    QVERIFY(s.bytesUsed() <= 1024 * 16);
}

void TestDictLineIo::set_manyRandomFingerprintsAllFound()
{
    FingerprintSet s;
    s.reserve(10000);
    std::vector<Fingerprint> fps;
    fps.reserve(10000);
    for (int i = 0; i < 10000; ++i) {
        const auto fp = hashLine(std::to_string(i) + "-payload");
        fps.push_back(fp);
        QVERIFY(s.insert(fp));
    }
    for (const auto& fp : fps)
        QVERIFY(s.contains(fp));
    QVERIFY(!s.contains(hashLine("never-inserted")));
}

// ══════════════════════ ExternalSorter ══════════════════════

namespace {

struct Rec {
    std::uint64_t key = 0;
    std::uint32_t tag = 0;
    std::uint32_t seq = 0;
};
static_assert(sizeof(Rec) == 16, "Rec 需为定长可原样读写（ExternalSorter 的前提）");

struct RecLess {
    bool operator()(const Rec& a, const Rec& b) const
    {
        if (a.key != b.key)
            return a.key < b.key;
        if (a.tag != b.tag)
            return a.tag < b.tag;
        return a.seq < b.seq;
    }
};

using RecSorter = ExternalSorter<Rec, RecLess>;

std::vector<std::uint64_t> collect(RecSorter& s)
{
    std::vector<std::uint64_t> out;
    const bool ok = s.merge([&out](const Rec& r) {
        out.push_back(r.key);
        return true;
    });
    if (!ok)
        out.clear();
    return out;
}

} // namespace

void TestDictLineIo::sorter_sortsInMemoryWithoutSpilling()
{
    QTemporaryDir dir;
    const auto tmp = std::filesystem::path(dir.path().toStdWString());
    RecSorter s(tmp, 1u << 20); // 1 MiB / 16 B = 65536 条 → 1000 条不溢写
    for (int i = 0; i < 1000; ++i)
        QVERIFY(s.push(Rec{static_cast<std::uint64_t>(999 - i), 0, static_cast<std::uint32_t>(i)}));
    QCOMPARE(s.spilledRuns(), std::size_t(0));
    QVERIFY(s.finish());

    const auto out = collect(s);
    QCOMPARE(out.size(), std::size_t(1000));
    QVERIFY(isSorted(out));
    QCOMPARE(out.front(), std::uint64_t(0));
    QCOMPARE(out.back(), std::uint64_t(999));
}

void TestDictLineIo::sorter_forcedSpillSortsIdentically()
{
    QTemporaryDir dir;
    const auto tmp = std::filesystem::path(dir.path().toStdWString());
    // 20000 条 > ExternalSorter 的 4096 条/块下限 → 必然溢写多个 run 再归并；
    // 结果必须与"全放内存直接排"逐字节一致
    std::vector<Rec> input;
    for (int i = 0; i < 20000; ++i) {
        input.push_back(Rec{static_cast<std::uint64_t>((static_cast<std::uint64_t>(i) * 2654435761u)
                                                      % 20000),
                            static_cast<std::uint32_t>(i % 3), static_cast<std::uint32_t>(i)});
    }

    std::vector<std::uint64_t> expected;
    {
        RecSorter inMem(tmp / "mem", 1u << 24); // 16 MiB → 1M 条/块，不溢写
        for (const auto& r : input)
            QVERIFY(inMem.push(r));
        QVERIFY(inMem.finish());
        QCOMPARE(inMem.spilledRuns(), std::size_t(0));
        QVERIFY(inMem.merge([&expected](const Rec& r) {
            expected.push_back((r.key << 2) | r.tag);
            return true;
        }));
    }
    {
        RecSorter spilled(tmp / "spill", 1); // 预算 1 字节 → 块大小取下限 4096 条
        for (const auto& r : input)
            QVERIFY(spilled.push(r));
        QVERIFY(spilled.spilledRuns() > 0);
        QVERIFY(spilled.finish());
        std::vector<std::uint64_t> full;
        QVERIFY(spilled.merge([&full](const Rec& r) {
            full.push_back((r.key << 2) | r.tag);
            return true;
        }));
        QCOMPARE(full.size(), expected.size());
        QCOMPARE(full, expected);
    }
}

void TestDictLineIo::sorter_multiPassMerge()
{
    QTemporaryDir dir;
    const auto tmp = std::filesystem::path(dir.path().toStdWString());
    // 每块 4096 条、总量 4096*20 = 81920 条 → 20 个 run；
    // maxRunsPerMerge 压到 3，强制走多趟归并（reduction）
    std::vector<Rec> input;
    for (int i = 0; i < 4096 * 20; ++i) {
        input.push_back(Rec{static_cast<std::uint64_t>((static_cast<std::uint64_t>(i) * 2654435761u)
                                                      % 40000),
                            0, static_cast<std::uint32_t>(i)});
    }
    RecSorter s(tmp, 1, nullptr, 3);
    for (const auto& r : input)
        QVERIFY(s.push(r));
    QCOMPARE(s.spilledRuns(), std::size_t(20));
    QVERIFY(s.finish());
    QCOMPARE(s.spilledRuns(), std::size_t(20));

    std::vector<std::uint64_t> out;
    QVERIFY(s.merge([&out](const Rec& r) {
        out.push_back(r.key);
        return true;
    }));
    QCOMPARE(out.size(), input.size());
    QVERIFY(isSorted(out));
}

void TestDictLineIo::sorter_cancelStopsRun()
{
    QTemporaryDir dir;
    const auto tmp = std::filesystem::path(dir.path().toStdWString());
    std::atomic_bool cancel{false};
    RecSorter s(tmp, 1, &cancel, 4);
    for (int i = 0; i < 4096 * 5; ++i)
        QVERIFY(s.push(Rec{static_cast<std::uint64_t>(i), 0, static_cast<std::uint32_t>(i)}));
    QVERIFY(s.finish());

    cancel.store(true);
    std::size_t seen = 0;
    QVERIFY(!s.merge([&seen](const Rec&) {
        ++seen;
        return true;
    }));
    QCOMPARE(seen, std::size_t(0));

    // push 也要能被取消打断
    RecSorter s2(tmp / "c2", 1, &cancel, 4);
    QVERIFY(!s2.push(Rec{1, 0, 1}));
}

void TestDictLineIo::sorter_cleansUpTempFiles()
{
    QTemporaryDir dir;
    const auto runs = std::filesystem::path(dir.path().toStdWString()) / "runs";
    QVERIFY(std::filesystem::create_directories(runs));
    const QString runsQ = QString::fromStdWString(runs.wstring());

    {
        RecSorter s(runs, 1);
        for (int i = 0; i < 4096 * 6; ++i)
            QVERIFY(s.push(Rec{static_cast<std::uint64_t>(i), 0, static_cast<std::uint32_t>(i)}));
        QVERIFY(s.finish());
        QVERIFY(s.spilledRuns() > 0);
        QVERIFY(!QDir(runsQ).isEmpty());
        s.cleanup();
        QVERIFY(QDir(runsQ).isEmpty());
    }
    // 析构即清理：不显式 cleanup 就出作用域，目录必须已空
    {
        RecSorter s(runs, 1);
        for (int i = 0; i < 4096 * 6; ++i)
            QVERIFY(s.push(Rec{static_cast<std::uint64_t>(i), 0, static_cast<std::uint32_t>(i)}));
        QVERIFY(s.finish());
        QVERIFY(!QDir(runsQ).isEmpty());
    }
    QVERIFY(QDir(runsQ).isEmpty());
}

QTEST_MAIN(TestDictLineIo)
#include "test_dict_line_io.moc"