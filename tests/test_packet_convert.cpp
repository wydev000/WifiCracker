// 转换引擎测试（PacketConvertEngine）— PLAN §九 C++ 第 2 件套
//
// 钉死四条语义：
//   1. 同批只能同后缀（混批拒绝，大小写不敏感）；
//   2. 矩阵禁用：hc22000→pcap/pcapng 拒绝（提示"请用 cap"）；
//   3. pcap↔pcapng 往返包数一致且 radiotap 保留（自研互转，不依赖外部工具）；
//   4. 抓包→哈希无工具时 QSKIP（不断言外部工具行为）。

#include "../src/packet/PacketConvertEngine.h"
#include "../src/capture/PcapReader.h"
#include "../src/tools/PcapConverter.h"
#include "../src/utils/PathUtils.h"

#include <QFile>
#include <QTemporaryDir>
#include <QtTest/QtTest>

#include <optional>

using namespace wifitools::packet;
using namespace wifitools::capture;
namespace fs = std::filesystem;

namespace {

wifitools::capture::RawPacket makeBeacon(std::optional<int> rssiDbm,
                                         std::optional<int> freqMhz,
                                         std::uint64_t tsUs = 1000000u)
{
    std::vector<std::uint8_t> rt;
    std::uint32_t present = 0;
    if (freqMhz.has_value())
        present |= (1u << 3);
    if (rssiDbm.has_value())
        present |= (1u << 5);
    if (!rssiDbm.has_value() && !freqMhz.has_value()) {
        rt = {0, 0, 8, 0, 0, 0, 0, 0};
    } else {
        rt = {0, 0, 0, 0,
              static_cast<std::uint8_t>(present & 0xFF),
              static_cast<std::uint8_t>((present >> 8) & 0xFF),
              static_cast<std::uint8_t>((present >> 16) & 0xFF),
              static_cast<std::uint8_t>((present >> 24) & 0xFF)};
        std::size_t pos = 8;
        if (freqMhz.has_value()) {
            pos = (pos + 1) & ~std::size_t(1);
            const int f = *freqMhz;
            rt.push_back(static_cast<std::uint8_t>(f & 0xFF));
            rt.push_back(static_cast<std::uint8_t>((f >> 8) & 0xFF));
            rt.push_back(0);
            rt.push_back(0);
            pos += 4;
        }
        if (rssiDbm.has_value()) {
            rt.push_back(static_cast<std::uint8_t>(static_cast<std::int8_t>(*rssiDbm)));
            pos += 1;
        }
        rt[2] = static_cast<std::uint8_t>(pos & 0xFF);
        rt[3] = static_cast<std::uint8_t>((pos >> 8) & 0xFF);
    }
    const std::uint8_t dot11[24] = {
        0x80, 0x00, 0x00, 0x00,
        0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
        0x11, 0x22, 0x33, 0x44, 0x55, 0x66,
        0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF,
        0x00, 0x00,
    };
    wifitools::capture::RawPacket pkt;
    pkt.timestampUs = tsUs;
    pkt.linktype = 127;
    pkt.data.reserve(rt.size() + sizeof(dot11));
    pkt.data.insert(pkt.data.end(), rt.begin(), rt.end());
    pkt.data.insert(pkt.data.end(), dot11, dot11 + sizeof(dot11));
    pkt.caplen = static_cast<std::uint32_t>(pkt.data.size());
    pkt.origlen = pkt.caplen;
    pkt.rssiDbm = rssiDbm;
    pkt.freqMhz = freqMhz;
    return pkt;
}

std::string qstr(const QString& s)
{
    return s.toUtf8().toStdString();
}

QString writePcap(const QString& full, int n, int baseDbm = -50)
{
    PcapWriter w;
    if (!w.open(fs::path(full.toStdWString()), false, 127, 262144))
        return {};
    for (int i = 0; i < n; ++i) {
        const auto pkt = makeBeacon(baseDbm + i, 2412,
                                    1000000u + std::uint64_t(i) * 1000u);
        if (!w.write(pkt))
            return {};
    }
    w.close();
    return full;
}

PacketConvertOptions baseOpts(const QString& outSub, const QTemporaryDir& dir)
{
    PacketConvertOptions o;
    o.outputDir = wifitools::PathUtils::toPath(dir.path() + QLatin1Char('/') + outSub);
    return o;
}

} // namespace

class TestPacketConvert : public QObject
{
    Q_OBJECT

private slots:
    void matrix_hashCannotRestorePcap();
    void matrix_lossyFlagsAndNotes();
    void validate_rejectsMixedSuffix();
    void validate_caseInsensitiveSameFormat();
    void validate_rejectsEmpty();
    void estimate_cartesianCountsAndLossy();
    void run_pcapToPcapAndPcapngKeepsPackets();
    void run_sameHashCopiesWithoutTool();
    void run_badFileFailsOnlyThatFile();
    void run_captureToHashSkipsWithoutTool();
};

void TestPacketConvert::matrix_hashCannotRestorePcap()
{
    // 哈希无链路层帧 → pcap/pcapng 恒禁（提示"请用 cap"）；cap 开放
    QVERIFY(!convertTargetAllowed(CaptureFormat::Hc22000, ConvertTarget::Pcap));
    QVERIFY(!convertTargetAllowed(CaptureFormat::Hc22000, ConvertTarget::Pcapng));
    QVERIFY(!convertTargetAllowed(CaptureFormat::Hccapx, ConvertTarget::Pcap));
    QVERIFY(!convertTargetAllowed(CaptureFormat::Hccapx, ConvertTarget::Pcapng));
    QVERIFY(convertTargetAllowed(CaptureFormat::Hc22000, ConvertTarget::Cap));
    QVERIFY(convertTargetAllowed(CaptureFormat::Hccapx, ConvertTarget::Hc22000));
    // 抓包输入全开
    QVERIFY(convertTargetAllowed(CaptureFormat::Pcap, ConvertTarget::Hc22000));
    QVERIFY(convertTargetAllowed(CaptureFormat::Pcapng, ConvertTarget::Pcap));
    QVERIFY(convertTargetAllowed(CaptureFormat::Cap, ConvertTarget::Cap));
}

void TestPacketConvert::matrix_lossyFlagsAndNotes()
{
    // 抓包→哈希有损三处一致（勾选副标题/汇总/说明列共用同一文案函数）
    QVERIFY(convertTargetLossy(CaptureFormat::Pcap, ConvertTarget::Hc22000));
    QVERIFY(!convertLossyNote(CaptureFormat::Pcap, ConvertTarget::Hc22000).isEmpty());
    QVERIFY(convertTargetLossy(CaptureFormat::Hc22000, ConvertTarget::Hccapx));
    QVERIFY(convertTargetLossy(CaptureFormat::Hccapx, ConvertTarget::Hc22000));
    QVERIFY(convertTargetLossy(CaptureFormat::Hc22000, ConvertTarget::Cap));
    // pcapng→pcap 降级（snaplen/精度/块丢弃）
    QVERIFY(convertTargetLossy(CaptureFormat::Pcapng, ConvertTarget::Pcap));
    QVERIFY(!convertLossyNote(CaptureFormat::Pcapng, ConvertTarget::Pcap).isEmpty());
    // pcap→pcapng 无损（note 为"正常无损搬运"，但 lossy=false）
    QVERIFY(!convertTargetLossy(CaptureFormat::Pcap, ConvertTarget::Pcapng));
    QVERIFY(!convertTargetLossy(CaptureFormat::Pcap, ConvertTarget::Pcap));
}

void TestPacketConvert::validate_rejectsMixedSuffix()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    PacketConvertOptions o = baseOpts(QStringLiteral("out"), dir);
    o.inputs = {qstr(dir.path() + QStringLiteral("/a.pcap")),
                qstr(dir.path() + QStringLiteral("/b.pcapng"))};
    o.outputs = {ConvertTarget::Pcapng};
    const QString err = PacketConvertEngine::validate(o);
    QVERIFY(!err.isEmpty());
    QVERIFY(err.contains(QStringLiteral("同一种格式")));
}

void TestPacketConvert::validate_caseInsensitiveSameFormat()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    PacketConvertOptions o = baseOpts(QStringLiteral("out"), dir);
    // 大小写不同但同格式 → 通过后缀门禁（魔数留给 run 逐个记失败）
    o.inputs = {qstr(dir.path() + QStringLiteral("/a.pcap")),
                qstr(dir.path() + QStringLiteral("/b.PCAP"))};
    o.outputs = {ConvertTarget::Pcapng};
    const QString err = PacketConvertEngine::validate(o);
    QVERIFY(err.isEmpty());
}

void TestPacketConvert::validate_rejectsEmpty()
{
    PacketConvertOptions o;
    QVERIFY(!PacketConvertEngine::validate(o).isEmpty()); // 空输入
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    o = baseOpts(QStringLiteral("out"), dir);
    o.inputs = {qstr(dir.path() + QStringLiteral("/a.pcap"))};
    QVERIFY(!PacketConvertEngine::validate(o).isEmpty()); // 空输出
    o.outputs = {ConvertTarget::Pcap};
    o.outputDir.clear();
    QVERIFY(!PacketConvertEngine::validate(o).isEmpty()); // 输出目录空
    // 哈希→pcap 矩阵拒绝
    o = baseOpts(QStringLiteral("out"), dir);
    o.inputs = {qstr(dir.path() + QStringLiteral("/a.hc22000"))};
    o.outputs = {ConvertTarget::Pcap};
    const QString err = PacketConvertEngine::validate(o);
    QVERIFY(!err.isEmpty());
    QVERIFY(err.contains(QStringLiteral("请用 cap")));
}

void TestPacketConvert::estimate_cartesianCountsAndLossy()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(!writePcap(dir.path() + QStringLiteral("/a.pcap"), 3).isEmpty());
    QVERIFY(!writePcap(dir.path() + QStringLiteral("/b.pcap"), 2).isEmpty());

    PacketConvertOptions o = baseOpts(QStringLiteral("out"), dir);
    o.inputs = {qstr(dir.path() + QStringLiteral("/a.pcap")),
                qstr(dir.path() + QStringLiteral("/b.pcap"))};
    o.outputs = {ConvertTarget::Pcap, ConvertTarget::Pcapng};
    const auto est = PacketConvertEngine::estimate(o);
    // 笛卡尔积展开：2 源 × 2 输出 = 4 文件
    QCOMPARE(est.fileCount, std::uint64_t(4));
    QVERIFY(!est.hasLossy);
    QVERIFY(est.totalBytes > 0);
    QCOMPARE(est.packets, std::uint64_t(5));

    o.outputs = {ConvertTarget::Hc22000};
    const auto est2 = PacketConvertEngine::estimate(o);
    QVERIFY(est2.hasLossy);
    QCOMPARE(est2.fileCount, std::uint64_t(2));
}

void TestPacketConvert::run_pcapToPcapAndPcapngKeepsPackets()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString src = dir.path() + QStringLiteral("/in.pcap");
    QVERIFY(!writePcap(src, 4, -60).isEmpty());

    PacketConvertOptions o = baseOpts(QStringLiteral("out"), dir);
    o.inputs = {qstr(src)};
    o.outputs = {ConvertTarget::Pcap, ConvertTarget::Pcapng};
    const auto rep = PacketConvertEngine::run(o);
    QVERIFY2(rep.error.isEmpty(), qPrintable(rep.error));
    QVERIFY(rep.ok);
    QCOMPARE(rep.results.size(), std::size_t(2));
    for (const auto& r : rep.results) {
        QCOMPARE(r.status, QStringLiteral("完成"));
        QCOMPARE(r.total, std::uint64_t(4));
        QCOMPARE(r.kept, std::uint64_t(4));
        QCOMPARE(r.withSignal, std::uint64_t(4));
        QVERIFY(QFile::exists(r.outputPath));
    }
    // 输出包数一致且 radiotap 保留（逐包信号一致）
    for (const auto& r : rep.results) {
        PcapReader reader(fs::path(r.outputPath.toStdWString()));
        QVERIFY(reader.isOpen());
        int n = 0;
        while (auto pkt = reader.next()) {
            QVERIFY(pkt->rssiDbm.has_value());
            QCOMPARE(*pkt->rssiDbm, -60 + n);
            ++n;
        }
        QCOMPARE(n, 4);
    }
}

void TestPacketConvert::run_sameHashCopiesWithoutTool()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString src = dir.path() + QStringLiteral("/a.hc22000");
    {
        QFile f(src);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("WPA*01*aa*bb*cc*dd***\nWPA*01*11*22*33*44***\n");
        f.close();
    }
    PacketConvertOptions o = baseOpts(QStringLiteral("out"), dir);
    o.inputs = {qstr(src)};
    o.outputs = {ConvertTarget::Hc22000}; // 同格式拷贝，不走外部工具
    const auto rep = PacketConvertEngine::run(o);
    QVERIFY2(rep.error.isEmpty(), qPrintable(rep.error));
    QVERIFY(rep.ok);
    QCOMPARE(rep.results.size(), std::size_t(1));
    QCOMPARE(rep.results.front().status, QStringLiteral("完成"));
    QCOMPARE(rep.results.front().total, std::uint64_t(2));
    QCOMPARE(rep.results.front().kept, std::uint64_t(2));
}

void TestPacketConvert::run_badFileFailsOnlyThatFile()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString bad = dir.path() + QStringLiteral("/bad.pcap");
    {
        QFile f(bad);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("NOT A PCAP FILE AT ALL........................");
        f.close();
    }
    const QString good = dir.path() + QStringLiteral("/good.pcap");
    QVERIFY(!writePcap(good, 2).isEmpty());

    // 逐个验证：坏文件只记该文件失败（整批同后缀门禁已过）
    PacketConvertOptions oBad = baseOpts(QStringLiteral("out1"), dir);
    oBad.inputs = {qstr(bad)};
    oBad.outputs = {ConvertTarget::Pcapng};
    const auto repBad = PacketConvertEngine::run(oBad);
    QVERIFY(repBad.ok); // 整任务不塌
    QCOMPARE(repBad.results.size(), std::size_t(1));
    QCOMPARE(repBad.results.front().status, QStringLiteral("失败"));

    PacketConvertOptions oGood = baseOpts(QStringLiteral("out2"), dir);
    oGood.inputs = {qstr(good)};
    oGood.outputs = {ConvertTarget::Pcapng};
    const auto repGood = PacketConvertEngine::run(oGood);
    QVERIFY(repGood.ok);
    QCOMPARE(repGood.results.front().status, QStringLiteral("完成"));
}

void TestPacketConvert::run_captureToHashSkipsWithoutTool()
{
    // 抓包→哈希走 hcxpcapngtool：无工具时 QSKIP（不断言外部行为）
    if (wifitools::PcapConverter::toolPath().empty())
        QSKIP("hcxpcapngtool 未配置，跳过抓包→哈希实转");
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString src = dir.path() + QStringLiteral("/in.pcap");
    QVERIFY(!writePcap(src, 2).isEmpty());
    PacketConvertOptions o = baseOpts(QStringLiteral("out"), dir);
    o.inputs = {qstr(src)};
    o.outputs = {ConvertTarget::Hc22000};
    const auto rep = PacketConvertEngine::run(o);
    QVERIFY(rep.ok);
    QCOMPARE(rep.results.size(), std::size_t(1));
}

QTEST_MAIN(TestPacketConvert)
#include "test_packet_convert.moc"
