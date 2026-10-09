// netsh 文本解析测试（对标 NeTools parse_interfaces/parse_networks/is_location_permission_error）
//
// parse_networks 在 NeTools 中零调用者（死代码），无对照行为可抄：
// 解析语义以真机抓的 tests/data/show_networks_{en,cn}.txt 为 golden。
// parse_interfaces 对标 parse_interfaces + parse_key_value_line + parse_percent。

#include "../src/online/NetshOutput.h"

#include <QtTest/QtTest>

#include <fstream>
#include <sstream>
#include <string>

using namespace wifitools;

namespace {

std::string readFile(const char* rel)
{
    std::ifstream in(std::string(QT_TESTCASE_SOURCEDIR) + "/" + rel, std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

} // namespace

class TestNetshOutput : public QObject
{
    Q_OBJECT

private slots:
    void parseEnglishGolden()
    {
        const auto nets = NetshOutput::parseNetworks(readFile("data/show_networks_en.txt"));
        // SSID 3 是空 SSID（隐藏网络），合并层丢弃，只剩 2 个
        QCOMPARE(nets.size(), size_t(2));
        QCOMPARE(nets[0].ssid, std::string("TP-LINK_C5BD"));
        QCOMPARE(nets[0].authentication, std::string("WPA2-Personal"));
        QCOMPARE(nets[0].signal, 72);
        QCOMPARE(nets[0].bssids.size(), size_t(1));
        QCOMPARE(nets[1].ssid, std::string("scjwf"));
        QCOMPARE(nets[1].signal, 60);
    }

    void parseChineseGolden()
    {
        const auto nets = NetshOutput::parseNetworks(readFile("data/show_networks_cn.txt"));
        QCOMPARE(nets.size(), size_t(2));
        QCOMPARE(nets[0].ssid, std::string("测试网络"));
        QCOMPARE(nets[0].authentication, std::string("WPA2-Personal"));
        QCOMPARE(nets[0].signal, 72);
        QCOMPARE(nets[1].ssid, std::string("开放网络"));
        QCOMPARE(nets[1].authentication, std::string("开放式"));
    }

    void ssidWithoutNumber()
    {
        // 不要照抄 parse_networks 死代码里的内联正则 ^SSID\s+\d+（要求数字必填）：
        // "SSID : x"（无数字）必须也能吃
        const auto nets = NetshOutput::parseNetworks("SSID : Nonum\n    Authentication : WPA2-Personal\n");
        QCOMPARE(nets.size(), size_t(1));
        QCOMPARE(nets[0].ssid, std::string("Nonum"));
    }

    void parseInterfacesEn()
    {
        const std::string text =
            "There is 1 interface on the system:\n"
            "\n"
            "    Name                   : WLAN\n"
            "    Description            : Test Wireless Adapter\n"
            "    State                  : connected\n"
            "    SSID                   : TP-LINK_C5BD\n"
            "    BSSID                  : 8e:45:cc:64:9e:c7\n"
            "    Signal                 : 68%\n"
            "    Radio type             : 802.11ac\n"
            "    Channel                : 149\n"
            "    Physical address       : 50:89:65:1a:86:ae\n";
        const auto ifs = NetshOutput::parseInterfaces(text);
        QCOMPARE(ifs.size(), size_t(1));
        QCOMPARE(ifs[0].name, std::string("WLAN"));
        QCOMPARE(ifs[0].description, std::string("Test Wireless Adapter"));
        QCOMPARE(ifs[0].state, std::string("connected"));
        QCOMPARE(ifs[0].ssid, std::string("TP-LINK_C5BD"));
        QCOMPARE(ifs[0].signal, std::string("68%"));
        QCOMPARE(ifs[0].macAddress, std::string("50:89:65:1a:86:ae"));
    }

    void ssidBssidExactMatch()
    {
        // ssid/bssid 是精确相等（key == "ssid"），不要子串匹配
        const auto ifs = NetshOutput::parseInterfaces("    Name : WLAN\n    SSID : Foo\n");
        QCOMPARE(ifs.size(), size_t(1));
        QCOMPARE(ifs[0].ssid, std::string("Foo"));
    }

    void locationPermission()
    {
        QVERIFY(NetshOutput::isLocationPermissionError("Location permission denied"));
        QVERIFY(NetshOutput::isLocationPermissionError("WlanQueryInterface 返回错误 5: 拒绝访问"));
        QVERIFY(NetshOutput::isLocationPermissionError("请检查位置 ms-settings:privacy-location 设置"));
        QVERIFY(!NetshOutput::isLocationPermissionError("The network is not connected"));
    }

    void percentClamp()
    {
        QCOMPARE(NetshOutput::parsePercent("68%"), 68);
        QCOMPARE(NetshOutput::parsePercent("abc"), 0);
        QCOMPARE(NetshOutput::parsePercent("150%"), 100);
    }
};

QTEST_MAIN(TestNetshOutput)
#include "test_netsh_output.moc"
