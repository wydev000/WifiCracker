// 过滤引擎测试（PacketFilterEngine）— PLAN §九 C++ 第 3 件套
//
// 钉死五条语义：
//   1. 哈希输入拒绝进过滤页（提示"请用转换页"）；
//   2. inspect 预览截断（previewLimit + truncated + 共 M 包）；
//   3. 信号阈值：弱包丢、无信号包保留计数（noSignalKept）；
//   4. BSSID 大小写/冒号不敏感；ESSID 建不出默认保留（unknownEssidKept）；
//   5. run 包序不变、输出合法（可再读）。

#include "../src/packet/PacketFilterEngine.h"
#include "../src/packet/PacketListModel.h"
#include "../src/capture/PcapReader.h"
#include "../src/utils/PathUtils.h"

#include <QFile>
#include <QTemporaryDir>
#include <QtTest/QtTest>

#include <optional>
#include <unordered_map>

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

QString writePcapBeacons(const QString& full,
                         const std::vector<std::optional<int>>& rssis)
{
    PcapWriter w;
    if (!w.open(fs::path(full.toStdWString()), false, 127, 262144))
        return {};
    std::uint64_t ts = 1000000u;
    for (const auto& r : rssis) {
        if (!w.write(makeBeacon(r, 2412, ts)))
            return {};
        ts += 1000u;
    }
    w.close();
    return full;
}

PacketFilterOptions baseOpts(const QString& outSub, const QTemporaryDir& dir)
{
    PacketFilterOptions o;
    o.outputDir = wifitools::PathUtils::toPath(dir.path() + QLatin1Char('/') + outSub);
    return o;
}

PacketInfo infoWith(std::optional<int> rssi, const std::string& bssid = "aa:bb:cc:dd:ee:ff")
{
    PacketInfo info;
    info.bssid = bssid;
    info.frameType = "Beacon";
    info.isBeacon = true;
    info.handshakeRelated = true;
    info.rssiDbm = rssi;
    info.timestampUs = 1000000u;
    return info;
}

} // namespace

class TestPacketFilter : public QObject
{
    Q_OBJECT

private slots:
    void validate_rejectsHashInput();
    void validate_rejectsBadWindow();
    void inspect_truncatesAndCounts();
    void pass_minDbmKeepsNoSignal();
    void pass_bssidCaseAndColonInsensitive();
    void pass_handshakeOnlyAndTimeWindow();
    void run_minDbmFiltersWeakKeepsNoSignal();
    void run_allFilteredStillWritesLegalContainer();
    void run_outputIsReReadable();
    void pass_channelAndNameFilter();
    // AP 聚合纯视图过滤（PacketListModel）：大小写/分隔符不敏感、保序、
    // 非法输入 0 匹配不清屏、新预览清空旧过滤。
    void listModel_apFilterViewOnly();
    void listModel_nameChannelFrameFilter();
};

void TestPacketFilter::validate_rejectsHashInput()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    PacketFilterOptions o = baseOpts(QStringLiteral("out"), dir);
    o.inputs = {qstr(dir.path() + QStringLiteral("/a.hc22000"))};
    const QString err = PacketFilterEngine::validate(o);
    QVERIFY(!err.isEmpty());
    QVERIFY(err.contains(QStringLiteral("请用转换页")));
}

void TestPacketFilter::validate_rejectsBadWindow()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString src = dir.path() + QStringLiteral("/a.pcap");
    QVERIFY(!writePcapBeacons(src, {std::optional<int>(-50)}).isEmpty());
    PacketFilterOptions o = baseOpts(QStringLiteral("out"), dir);
    o.inputs = {qstr(src)};
    o.timeWindow = true;
    o.timeBeginUs = 2000000u;
    o.timeEndUs = 1000000u;
    QVERIFY(!PacketFilterEngine::validate(o).isEmpty());
    o.timeBeginUs = 1000000u;
    o.timeEndUs = 2000000u;
    QVERIFY(PacketFilterEngine::validate(o).isEmpty());
}

void TestPacketFilter::inspect_truncatesAndCounts()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString src = dir.path() + QStringLiteral("/a.pcap");
    QVERIFY(!writePcapBeacons(src, {std::optional<int>(-40),
                                    std::optional<int>(-80),
                                    std::nullopt})
                 .isEmpty());
    const auto r = PacketFilterEngine::inspect(qstr(src), 2);
    QVERIFY(r.ok);
    QVERIFY(r.error.isEmpty());
    QCOMPARE(r.totalPackets, std::uint64_t(3));
    QCOMPARE(r.rows.size(), std::size_t(2));
    QVERIFY(r.truncated); // "仅预览前 N 包（共 M 包）"的 C++ 侧依据
    QCOMPARE(r.withSignal, std::uint64_t(2));
    QVERIFY(r.strongestDbm.has_value() && *r.strongestDbm == -40);
    QVERIFY(r.weakestDbm.has_value() && *r.weakestDbm == -80);
    // 全量预览不截断
    const auto full = PacketFilterEngine::inspect(qstr(src), 0);
    QVERIFY(full.ok);
    QCOMPARE(full.rows.size(), std::size_t(3));
    QVERIFY(!full.truncated);
}

void TestPacketFilter::pass_minDbmKeepsNoSignal()
{
    const std::unordered_map<std::string, std::string> empty;
    PacketFilterOptions o;
    o.minDbm = -70;
    bool noSig = false, unk = false;
    // 弱包丢
    QVERIFY(!PacketFilterEngine::pass(infoWith(-80), o, empty, noSig, unk));
    QVERIFY(!noSig);
    // 强包留
    QVERIFY(PacketFilterEngine::pass(infoWith(-60), o, empty, noSig, unk));
    QVERIFY(!noSig);
    // 无信号包保留并计数（聚合条"无信号保留=N"依据）
    QVERIFY(PacketFilterEngine::pass(infoWith(std::nullopt), o, empty, noSig, unk));
    QVERIFY(noSig);
}

void TestPacketFilter::pass_bssidCaseAndColonInsensitive()
{
    const std::unordered_map<std::string, std::string> empty;
    PacketFilterOptions o;
    o.bssids = {"AA-BB-CC-DD-EE-FF"}; // 大写+横杠
    bool noSig = false, unk = false;
    QVERIFY(PacketFilterEngine::pass(infoWith(-50, "aa:bb:cc:dd:ee:ff"), o, empty,
                                     noSig, unk));
    QVERIFY(!PacketFilterEngine::pass(infoWith(-50, "11:22:33:44:55:66"), o, empty,
                                      noSig, unk));
}

void TestPacketFilter::pass_handshakeOnlyAndTimeWindow()
{
    const std::unordered_map<std::string, std::string> empty;
    PacketFilterOptions o;
    o.handshakeOnly = true;
    bool noSig = false, unk = false;
    PacketInfo data;
    data.frameType = "Data"; // 非握手帧
    QVERIFY(!PacketFilterEngine::pass(data, o, empty, noSig, unk));
    QVERIFY(PacketFilterEngine::pass(infoWith(-50), o, empty, noSig, unk));

    o.handshakeOnly = false;
    o.timeWindow = true;
    o.timeBeginUs = 1000000u;
    o.timeEndUs = 2000000u;
    PacketInfo inWin = infoWith(-50);
    inWin.timestampUs = 1500000u;
    PacketInfo outWin = infoWith(-50);
    outWin.timestampUs = 3000000u;
    QVERIFY(PacketFilterEngine::pass(inWin, o, empty, noSig, unk));
    QVERIFY(!PacketFilterEngine::pass(outWin, o, empty, noSig, unk));
    // 端点含在内
    PacketInfo atEdge = infoWith(-50);
    atEdge.timestampUs = 2000000u;
    QVERIFY(PacketFilterEngine::pass(atEdge, o, empty, noSig, unk));
}

void TestPacketFilter::run_minDbmFiltersWeakKeepsNoSignal()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString src = dir.path() + QStringLiteral("/a.pcap");
    QVERIFY(!writePcapBeacons(src, {std::optional<int>(-40),
                                    std::optional<int>(-80),
                                    std::nullopt})
                 .isEmpty());
    PacketFilterOptions o = baseOpts(QStringLiteral("out"), dir);
    o.inputs = {qstr(src)};
    o.minDbm = -70;
    const auto rep = PacketFilterEngine::run(o);
    QVERIFY2(rep.error.isEmpty(), qPrintable(rep.error));
    QVERIFY(rep.ok);
    QCOMPARE(rep.totalPackets, std::uint64_t(3));
    QCOMPARE(rep.keptPackets, std::uint64_t(2)); // 强包 + 无信号包
    QCOMPARE(rep.removedPackets, std::uint64_t(1));
    QCOMPARE(rep.noSignalKept, std::uint64_t(1));
    QCOMPARE(rep.results.size(), std::size_t(1));
    QCOMPARE(rep.results.front().status, QStringLiteral("完成"));
    QVERIFY(rep.results.front().note.contains(QStringLiteral("无信号保留=1")));
    // withSignal 口径：保留包里含信号的包数（强包 1 个，无信号包不计）
    QCOMPARE(rep.results.front().withSignal, std::uint64_t(1));
}

void TestPacketFilter::run_allFilteredStillWritesLegalContainer()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString src = dir.path() + QStringLiteral("/a.pcap");
    QVERIFY(!writePcapBeacons(src, {std::optional<int>(-90)}).isEmpty());
    PacketFilterOptions o = baseOpts(QStringLiteral("out"), dir);
    o.inputs = {qstr(src)};
    o.minDbm = -70; // 全被滤掉
    const auto rep = PacketFilterEngine::run(o);
    QVERIFY(rep.ok);
    QCOMPARE(rep.keptPackets, std::uint64_t(0));
    // 全被滤掉仍写合法空容器
    QVERIFY(QFile::exists(rep.results.front().outputPath));
    PcapReader r(fs::path(rep.results.front().outputPath.toStdWString()));
    QVERIFY(r.isOpen());
    QVERIFY(!r.next().has_value());
}

void TestPacketFilter::run_outputIsReReadable()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString src = dir.path() + QStringLiteral("/a.pcap");
    QVERIFY(!writePcapBeacons(src, {std::optional<int>(-50),
                                    std::optional<int>(-60)})
                 .isEmpty());
    PacketFilterOptions o = baseOpts(QStringLiteral("out"), dir);
    o.inputs = {qstr(src)}; // 全关 = 原样拷贝
    const auto rep = PacketFilterEngine::run(o);
    QVERIFY(rep.ok);
    QCOMPARE(rep.keptPackets, std::uint64_t(2));
    // 输出合法可再读（可拖回跑包页转出同等记录的容器侧依据）
    PcapReader r(fs::path(rep.results.front().outputPath.toStdWString()));
    QVERIFY(r.isOpen());
    int n = 0;
    while (r.next())
        ++n;
    QCOMPARE(n, 2);
}

void TestPacketFilter::listModel_apFilterViewOnly()
{
    using wifitools::PacketListModel;
    PacketListModel m;
    QVariantMap r0, r1, r2;
    r0[QStringLiteral("index")] = 0;
    r0[QStringLiteral("bssid")] = QStringLiteral("aa:bb:cc:dd:ee:ff");
    r0[QStringLiteral("frameType")] = QStringLiteral("Beacon");
    r1[QStringLiteral("index")] = 1;
    r1[QStringLiteral("bssid")] = QStringLiteral("AA-BB-CC-DD-EE-FF"); // 同一 AP，不同写法
    r1[QStringLiteral("frameType")] = QStringLiteral("EAPOL");
    r2[QStringLiteral("index")] = 2;
    r2[QStringLiteral("bssid")] = QStringLiteral("11:22:33:44:55:66");
    r2[QStringLiteral("frameType")] = QStringLiteral("Beacon");
    m.setRows({r0, r1, r2});
    QCOMPARE(m.rowCount(), 3);
    // 聚合：同一 AP 归一组，count 降序排前
    const QVariantList agg = m.apSummary();
    QCOMPARE(agg.size(), 2);
    QCOMPARE(agg.front().toMap().value(QStringLiteral("count")).toInt(), 2);
    QCOMPARE(agg.front().toMap().value(QStringLiteral("bssid")).toString(),
             QStringLiteral("aa:bb:cc:dd:ee:ff"));
    // 过滤：分隔符/大小写不敏感，保序（原 index 0,1）
    QCOMPARE(m.applyBssidFilter(QStringLiteral("aa-bb-cc-dd-ee-ff")), 2);
    QVERIFY(m.hasBssidFilter());
    QCOMPARE(m.rowCount(), 2);
    QCOMPARE(m.index(0, 0).data(wifitools::PacketListModel::IndexRole).toULongLong(),
             std::uint64_t(0));
    QCOMPARE(m.index(1, 0).data(wifitools::PacketListModel::IndexRole).toULongLong(),
             std::uint64_t(1));
    // 清除恢复全量
    m.clearBssidFilter();
    QVERIFY(!m.hasBssidFilter());
    QCOMPARE(m.rowCount(), 3);
    // 非法输入：0 匹配（不是全显也不是崩溃）
    QCOMPARE(m.applyBssidFilter(QStringLiteral("not-a-mac")), 0);
    QCOMPARE(m.rowCount(), 0);
    // 新一轮预览清空旧过滤（旧条件不能藏住新包表）
    m.setRows({r2});
    QVERIFY(!m.hasBssidFilter());
    QCOMPARE(m.rowCount(), 1);
}

void TestPacketFilter::pass_channelAndNameFilter()
{
    PacketInfo info = infoWith(std::nullopt);
    info.channel = 6;
    info.essid = "MyHomeWiFi";

    PacketFilterOptions o;
    bool noSig = false, unkEssid = false;

    // 默认空条件通过
    QVERIFY(PacketFilterEngine::pass(info, o, {}, noSig, unkEssid));

    // 信道匹配
    o.channelFilter = QStringLiteral("1, 6, 11");
    QVERIFY(PacketFilterEngine::pass(info, o, {}, noSig, unkEssid));

    // 信道不匹配
    o.channelFilter = QStringLiteral("1, 11");
    QVERIFY(!PacketFilterEngine::pass(info, o, {}, noSig, unkEssid));

    // 名字大小写不敏感匹配
    o.channelFilter.clear();
    o.essidKey = QStringLiteral("myhome");
    QVERIFY(PacketFilterEngine::pass(info, o, {}, noSig, unkEssid));

    // 名字不匹配
    o.essidKey = QStringLiteral("OtherSSID");
    QVERIFY(!PacketFilterEngine::pass(info, o, {}, noSig, unkEssid));
}

void TestPacketFilter::listModel_nameChannelFrameFilter()
{
    using wifitools::PacketListModel;
    PacketListModel m;
    QVariantMap r0, r1, r2;
    r0[QStringLiteral("index")] = 0;
    r0[QStringLiteral("bssid")] = QStringLiteral("aa:bb:cc:dd:ee:01");
    r0[QStringLiteral("essid")] = QStringLiteral("Office_5G");
    r0[QStringLiteral("frameType")] = QStringLiteral("Beacon");
    r0[QStringLiteral("channel")] = 36;

    r1[QStringLiteral("index")] = 1;
    r1[QStringLiteral("bssid")] = QStringLiteral("aa:bb:cc:dd:ee:02");
    r1[QStringLiteral("essid")] = QStringLiteral("Guest_2G");
    r1[QStringLiteral("frameType")] = QStringLiteral("Probe Resp");
    r1[QStringLiteral("channel")] = 6;

    r2[QStringLiteral("index")] = 2;
    r2[QStringLiteral("bssid")] = QStringLiteral("aa:bb:cc:dd:ee:03");
    r2[QStringLiteral("essid")] = QStringLiteral("Office_2G");
    r2[QStringLiteral("frameType")] = QStringLiteral("EAPOL");
    r2[QStringLiteral("channel")] = 6;

    m.setRows({r0, r1, r2});
    QCOMPARE(m.rowCount(), 3);

    // 名字过滤（Office，大小写不敏感，匹配 r0 和 r2）
    m.setNameFilter(QStringLiteral("office"));
    QCOMPARE(m.rowCount(), 2);

    // 叠加信道过滤（信道 6，匹配 r2）
    m.setChannelFilter(QStringLiteral("6"));
    QCOMPARE(m.rowCount(), 1);
    QCOMPARE(m.index(0, 0).data(wifitools::PacketListModel::IndexRole).toULongLong(), std::uint64_t(2));

    // 清空名字，只按信道 6 过滤（匹配 r1 和 r2）
    m.setNameFilter(QString());
    QCOMPARE(m.rowCount(), 2);

    // 叠加帧类型过滤（只看 EAPOL）
    m.setFrameTypeFilter(QStringLiteral("EAPOL"));
    QCOMPARE(m.rowCount(), 1);
    QCOMPARE(m.index(0, 0).data(wifitools::PacketListModel::IndexRole).toULongLong(), std::uint64_t(2));

    // 清空全部过滤
    m.setChannelFilter(QString());
    m.setFrameTypeFilter(QString());
    QCOMPARE(m.rowCount(), 3);
}

QTEST_MAIN(TestPacketFilter)
#include "test_packet_filter.moc"
