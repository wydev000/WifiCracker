// 抓包底座测试（PcapReader/PcapWriter + sniff + CaptureTypes）— PLAN §九 C++ 第 1 件套
//
// 钉死三条语义：
//   1. sniff 按后缀主规则做魔数抽查（坏魔数只拒该文件，口径与引擎一致）；
//   2. pcap↔pcapng 往返包数一致且 radiotap（信号/频率）保留，包序不变；
//   3. 后缀大小写不敏感，.cap 与 .pcap 同容器。

#include "../src/capture/CaptureTypes.h"
#include "../src/capture/PcapReader.h"

#include <QFile>
#include <QTemporaryDir>
#include <QtTest/QtTest>

#include <cstdint>
#include <vector>

using namespace wifitools::capture;
namespace fs = std::filesystem;

namespace {

// 最小 radiotap + beacon 帧：一包 = radiotap 头 + 24 字节 beacon 头。
// rssi/freq 为空 = 无信号包（present=0，头长 8）。
RawPacket makeBeacon(std::optional<int> rssiDbm, std::optional<int> freqMhz,
                     std::uint64_t tsUs = 1000000u)
{
    std::vector<std::uint8_t> rt;
    const bool hasRt = rssiDbm.has_value() || freqMhz.has_value();
    std::uint32_t present = 0;
    if (freqMhz.has_value())
        present |= (1u << 3); // CHANNEL
    if (rssiDbm.has_value())
        present |= (1u << 5); // ANTENNA_SIGNAL
    if (!hasRt) {
        rt = {0, 0, 8, 0, 0, 0, 0, 0};
    } else {
        // 先占位，字段按 bit 序排（channel 先，signal 后），对齐基准=头起始。
        rt = {0, 0, 0, 0,
              static_cast<std::uint8_t>(present & 0xFF),
              static_cast<std::uint8_t>((present >> 8) & 0xFF),
              static_cast<std::uint8_t>((present >> 16) & 0xFF),
              static_cast<std::uint8_t>((present >> 24) & 0xFF)};
        std::size_t pos = 8;
        if (freqMhz.has_value()) {
            // CHANNEL：size 4 align 2
            pos = (pos + 1) & ~std::size_t(1);
            const int f = *freqMhz;
            rt.push_back(static_cast<std::uint8_t>(f & 0xFF));
            rt.push_back(static_cast<std::uint8_t>((f >> 8) & 0xFF));
            rt.push_back(0); // flags
            rt.push_back(0);
            pos += 4;
        }
        if (rssiDbm.has_value()) {
            rt.push_back(static_cast<std::uint8_t>(static_cast<std::int8_t>(*rssiDbm)));
            pos += 1;
        }
        const std::size_t total = pos;
        rt[2] = static_cast<std::uint8_t>(total & 0xFF);
        rt[3] = static_cast<std::uint8_t>((total >> 8) & 0xFF);
    }

    // 24 字节 beacon 管理帧：fc0=0x80，addr1 广播，addr2 STA，addr3 BSSID。
    const std::uint8_t dot11[24] = {
        0x80, 0x00, 0x00, 0x00,
        0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
        0x11, 0x22, 0x33, 0x44, 0x55, 0x66,
        0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF,
        0x00, 0x00,
    };

    RawPacket pkt;
    pkt.timestampUs = tsUs;
    pkt.linktype = 127; // DLT_IEEE80211_RADIO
    pkt.data.reserve(rt.size() + sizeof(dot11));
    pkt.data.insert(pkt.data.end(), rt.begin(), rt.end());
    pkt.data.insert(pkt.data.end(), dot11, dot11 + sizeof(dot11));
    pkt.caplen = static_cast<std::uint32_t>(pkt.data.size());
    pkt.origlen = pkt.caplen;
    pkt.rssiDbm = rssiDbm;
    pkt.freqMhz = freqMhz;
    return pkt;
}

fs::path qpath(const QTemporaryDir& dir, const QString& rel)
{
    const QString full = dir.path() + QLatin1Char('/') + rel;
    return fs::path(full.toStdWString());
}

std::uint64_t countPackets(const fs::path& p, PcapStats* statsOut = nullptr)
{
    PcapReader r(p);
    if (!r.isOpen())
        return 0;
    std::uint64_t n = 0;
    while (r.next())
        ++n;
    if (statsOut)
        *statsOut = r.stats();
    return n;
}

} // namespace

class TestPcapReader : public QObject
{
    Q_OBJECT

private slots:
    void suffix_caseInsensitiveAndCapSameContainer();
    void sniff_rejectsBadMagicPerFile();
    void sniff_hashRules();
    void writer_pcapRoundTripKeepsCountAndSignal();
    void convert_pcapToPcapngKeepsRadiotap();
    void convert_pcapngToPcapKeepsCount();
    void convert_emptyFileWritesLegalContainer();
};

void TestPcapReader::suffix_caseInsensitiveAndCapSameContainer()
{
    QCOMPARE(formatFromSuffix("pcap"), CaptureFormat::Pcap);
    QCOMPARE(formatFromSuffix("PCAP"), CaptureFormat::Pcap);
    QCOMPARE(formatFromSuffix("PcapNg"), CaptureFormat::Pcapng);
    QCOMPARE(formatFromSuffix("CAP"), CaptureFormat::Cap);
    QCOMPARE(formatFromSuffix("HCCAPX"), CaptureFormat::Hccapx);
    QCOMPARE(formatFromSuffix("hc22000"), CaptureFormat::Hc22000);
    QCOMPARE(formatFromSuffix("nope"), CaptureFormat::Unknown);
    // 路径后缀提取同样大小写不敏感
    QCOMPARE(formatFromPath("X:/a/B.PCAP"), CaptureFormat::Pcap);
    QCOMPARE(formatFromPath("X:/a/b.CaP"), CaptureFormat::Cap);
    // .cap 即 libpcap 同容器：抓包三件套都算 isCapture
    QVERIFY(isCapture(CaptureFormat::Pcap));
    QVERIFY(isCapture(CaptureFormat::Pcapng));
    QVERIFY(isCapture(CaptureFormat::Cap));
    QVERIFY(!isCapture(CaptureFormat::Hc22000));
    QVERIFY(isHash(CaptureFormat::Hc22000));
    QVERIFY(isHash(CaptureFormat::Hccapx));
    QCOMPARE(QString::fromStdString(suffixFor(CaptureFormat::Cap)),
             QStringLiteral(".cap"));
    // 频率→信道换算不出显示频率原文（换算不出返回 0）
    QCOMPARE(freqToChannel(2412), 1);
    QCOMPARE(freqToChannel(2484), 14);
    QCOMPARE(freqToChannel(5180), 36);
    QCOMPARE(freqToChannel(0), 0);
}

void TestPcapReader::sniff_rejectsBadMagicPerFile()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    // 合法 pcap：写 1 包后 sniff 通过
    {
        const fs::path p = qpath(dir, QStringLiteral("good.pcap"));
        PcapWriter w;
        QVERIFY(w.open(p, false, 127, 262144));
        const RawPacket pkt = makeBeacon(-50, 2412);
        QVERIFY(w.write(pkt));
        w.close();
        QVERIFY(sniffCaptureFile(p, CaptureFormat::Pcap).empty());
        QVERIFY(sniffCaptureFile(p, CaptureFormat::Cap).empty()); // 同容器同魔数
        QVERIFY(!sniffCaptureFile(p, CaptureFormat::Pcapng).empty()); // SHB 对不上
    }
    // 坏魔数：文本冒充 pcap 只拒该文件（返回非空原因）
    {
        const QString full = dir.path() + QStringLiteral("/bad.pcap");
        QFile f(full);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("NOT A PCAP FILE AT ALL........................");
        f.close();
        QVERIFY(!sniffCaptureFile(qpath(dir, QStringLiteral("bad.pcap")),
                                  CaptureFormat::Pcap)
                     .empty());
    }
    // 大小写后缀不影响 sniff（按传入 fmt 判定，不按路径）
    {
        const fs::path p = qpath(dir, QStringLiteral("upper.PCAP"));
        PcapWriter w;
        QVERIFY(w.open(p, false, 127, 262144));
        const RawPacket pkt = makeBeacon(-60, 2412);
        QVERIFY(w.write(pkt));
        w.close();
        QVERIFY(sniffCaptureFile(p, formatFromPath("upper.PCAP")).empty());
    }
}

void TestPcapReader::sniff_hashRules()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    // hc22000：首行 WPA* 即过
    {
        const QString full = dir.path() + QStringLiteral("/a.hc22000");
        QFile f(full);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("WPA*01*aa*bb*cc*dd***\n");
        f.close();
        QVERIFY(sniffCaptureFile(qpath(dir, QStringLiteral("a.hc22000")),
                                 CaptureFormat::Hc22000)
                    .empty());
    }
    // hc22000：首行不是 WPA* 拒绝
    {
        const QString full = dir.path() + QStringLiteral("/b.hc22000");
        QFile f(full);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("NOT A HASH\n");
        f.close();
        QVERIFY(!sniffCaptureFile(qpath(dir, QStringLiteral("b.hc22000")),
                                  CaptureFormat::Hc22000)
                     .empty());
    }
    // hccapx：393 整数倍 + HCPX 签名
    {
        const QString full = dir.path() + QStringLiteral("/a.hccapx");
        QFile f(full);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QByteArray rec(393, 0);
        rec[0] = 'H';
        rec[1] = 'C';
        rec[2] = 'P';
        rec[3] = 'X';
        f.write(rec);
        f.close();
        QVERIFY(sniffCaptureFile(qpath(dir, QStringLiteral("a.hccapx")),
                                 CaptureFormat::Hccapx)
                    .empty());
    }
    // hccapx：大小不是 393 整数倍拒绝
    {
        const QString full = dir.path() + QStringLiteral("/b.hccapx");
        QFile f(full);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write(QByteArray(100, 0));
        f.close();
        QVERIFY(!sniffCaptureFile(qpath(dir, QStringLiteral("b.hccapx")),
                                  CaptureFormat::Hccapx)
                     .empty());
    }
}

void TestPcapReader::writer_pcapRoundTripKeepsCountAndSignal()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const fs::path p = qpath(dir, QStringLiteral("in.pcap"));

    PcapWriter w;
    QVERIFY(w.open(p, false, 127, 262144));
    QVERIFY(w.write(makeBeacon(-40, 2412, 1000000u)));
    QVERIFY(w.write(makeBeacon(-80, 2412, 2000000u)));
    QVERIFY(w.write(makeBeacon(std::nullopt, std::nullopt, 3000000u)));
    w.close();

    PcapStats stats;
    QCOMPARE(countPackets(p, &stats), std::uint64_t(3));
    QCOMPARE(stats.packets, std::uint64_t(3));
    QCOMPARE(stats.withSignal, std::uint64_t(2));
    QVERIFY(stats.hasRadiotap);

    // 包序不变：时间戳递增读回
    PcapReader r(p);
    QVERIFY(r.isOpen());
    std::vector<std::uint64_t> ts;
    while (auto pkt = r.next())
        ts.push_back(pkt->timestampUs);
    QCOMPARE(ts.size(), std::size_t(3));
    QVERIFY(ts[0] < ts[1] && ts[1] < ts[2]);
}

void TestPcapReader::convert_pcapToPcapngKeepsRadiotap()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const fs::path src = qpath(dir, QStringLiteral("a.pcap"));
    const fs::path dst = qpath(dir, QStringLiteral("a.pcapng"));

    PcapWriter w;
    QVERIFY(w.open(src, false, 127, 262144));
    QVERIFY(w.write(makeBeacon(-50, 2412, 1000000u)));
    QVERIFY(w.write(makeBeacon(-70, 2437, 2000000u)));
    QVERIFY(w.write(makeBeacon(std::nullopt, std::nullopt, 3000000u)));
    w.close();

    PcapStats stats;
    QVERIFY(convertCaptureFile(src, dst, true, &stats));
    QCOMPARE(countPackets(dst), std::uint64_t(3));

    // radiotap 保留：信号/频率逐包一致
    PcapReader r(dst);
    QVERIFY(r.isOpen());
    std::vector<std::optional<int>> rssis;
    std::vector<std::optional<int>> freqs;
    while (auto pkt = r.next()) {
        rssis.push_back(pkt->rssiDbm);
        freqs.push_back(pkt->freqMhz);
    }
    QCOMPARE(rssis.size(), std::size_t(3));
    QVERIFY(rssis[0].has_value() && *rssis[0] == -50);
    QVERIFY(rssis[1].has_value() && *rssis[1] == -70);
    QVERIFY(!rssis[2].has_value());
    QVERIFY(freqs[0].has_value() && *freqs[0] == 2412);
    QVERIFY(freqs[1].has_value() && *freqs[1] == 2437);
}

void TestPcapReader::convert_pcapngToPcapKeepsCount()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const fs::path src = qpath(dir, QStringLiteral("a.pcapng"));
    const fs::path dst = qpath(dir, QStringLiteral("a.pcap"));

    PcapWriter w;
    QVERIFY(w.open(src, true, 127, 262144));
    for (int i = 0; i < 5; ++i)
        QVERIFY(w.write(makeBeacon(-60 + i, 2412, 1000000u + std::uint64_t(i) * 1000u)));
    w.close();
    QVERIFY(sniffCaptureFile(src, CaptureFormat::Pcapng).empty());

    QVERIFY(convertCaptureFile(src, dst, false));
    QCOMPARE(countPackets(dst), std::uint64_t(5));
    QVERIFY(sniffCaptureFile(dst, CaptureFormat::Pcap).empty());
}

void TestPcapReader::convert_emptyFileWritesLegalContainer()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const fs::path src = qpath(dir, QStringLiteral("empty.pcap"));
    const fs::path dst = qpath(dir, QStringLiteral("empty.pcapng"));

    // 空容器源（0 包但头合法）
    {
        PcapWriter w;
        QVERIFY(w.open(src, false, 127, 262144));
        w.close();
    }
    QVERIFY(convertCaptureFile(src, dst, true));
    // 空输出仍是合法容器：可打开、0 包
    PcapReader r(dst);
    QVERIFY(r.isOpen());
    QCOMPARE(countPackets(dst), std::uint64_t(0));
}

QTEST_MAIN(TestPcapReader)
#include "test_pcap_reader.moc"
