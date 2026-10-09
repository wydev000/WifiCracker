// OnlineScanner 测试（对标 NeTools WifiScanner.interfaces/scan，Phase B 只做 netsh 版）
//
// 不调真实网卡：经可注入的 RunFn 返回录制文本（解析级）；
// 多网卡合并按 SSID 取信号最强后降序（对齐 scan_for_interfaces 的 by_ssid + 倒序）；
// 空 SSID（隐藏网络）在合并层丢弃；位置权限失败返回 locationPermission + 指引文案。
// ipconfig 补 IPv4 在 Phase B 直接跳过（NeTools 表格从不显示 IP，省一次子进程）。

#include "../src/online/OnlineScanner.h"

#include <QtTest/QtTest>

#include <fstream>
#include <sstream>

using namespace wifitools;

namespace {

std::string readFile(const char* rel)
{
    std::ifstream in(std::string(QT_TESTCASE_SOURCEDIR) + "/" + rel, std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

NetshResult failResult(const QString& stderrText)
{
    NetshResult r;
    r.ok = false;
    r.exitCode = 1;
    r.stderrText = stderrText;
    return r;
}

NetshResult okResult(const std::string& stdoutText)
{
    NetshResult r;
    r.ok = true;
    r.exitCode = 0;
    r.stdoutText = QString::fromStdString(stdoutText);
    return r;
}

} // namespace

class TestOnlineScanner : public QObject
{
    Q_OBJECT

private slots:
    void mergeTakesStrongestSortsDescDropsEmpty()
    {
        OnlineNetwork a;
        a.ssid = "A";
        a.signal = 60;
        a.bssids.push_back(OnlineBssid{"aa:bb:cc:dd:ee:01", 60});
        OnlineNetwork b;
        b.ssid = "A";
        b.authentication = "WPA2-Personal";
        b.signal = 80;
        b.bssids.push_back(OnlineBssid{"aa:bb:cc:dd:ee:02", 80});
        OnlineNetwork c;
        c.ssid = "B";
        c.signal = 70;
        OnlineNetwork hidden; // 空 SSID：隐藏网络，合并层丢弃
        hidden.ssid = "";
        hidden.signal = 99;

        const auto merged = OnlineScanner::mergeNetworks({a, b, c, hidden});
        QCOMPARE(merged.size(), size_t(2));
        QCOMPARE(merged[0].ssid, std::string("A"));
        QCOMPARE(merged[0].signal, 80);
        QCOMPARE(merged[0].bssids.size(), size_t(2));
        QCOMPARE(merged[1].ssid, std::string("B"));
        QCOMPARE(merged[1].signal, 70);
    }

    void interfacesLocationError()
    {
        OnlineScanner scanner([](const QStringList&, int) -> NetshResult {
            return failResult(QString::fromUtf8("WlanQueryInterface 返回错误 5: 拒绝访问"));
        });
        const auto res = scanner.interfaces();
        QVERIFY(!res.ok);
        QVERIFY(res.locationPermission);
        QVERIFY(res.errorText.contains(QStringLiteral("ms-settings:privacy-location")));
    }

    void interfacesGenericError()
    {
        OnlineScanner scanner([](const QStringList&, int) -> NetshResult {
            return failResult(QStringLiteral("The network is not connected"));
        });
        const auto res = scanner.interfaces();
        QVERIFY(!res.ok);
        QVERIFY(!res.locationPermission);
        QVERIFY(!res.errorText.isEmpty());
    }

    void interfacesParsesCannedText()
    {
        QStringList seenArgs;
        OnlineScanner scanner([&seenArgs](const QStringList& args, int) -> NetshResult {
            seenArgs = args;
            return okResult("There is 1 interface on the system:\n"
                            "\n"
                            "    Name                   : WLAN\n"
                            "    Description            : Test Wireless Adapter\n"
                            "    State                  : connected\n"
                            "    SSID                   : TP-LINK_C5BD\n"
                            "    Signal                 : 68%\n");
        });
        const auto res = scanner.interfaces();
        // show interfaces 不带 interface= 参数（按名过滤是解析后的事）
        QVERIFY(!seenArgs.join(QLatin1Char(' ')).contains(QStringLiteral("interface=")));
        QVERIFY(res.ok);
        QCOMPARE(res.interfaces.size(), size_t(1));
        QCOMPARE(res.interfaces[0].name, std::string("WLAN"));
        QCOMPARE(res.interfaces[0].state, std::string("connected"));
    }

    void scanParsesEnglishGolden()
    {
        const std::string golden = readFile("data/show_networks_en.txt");
        QVERIFY(!golden.empty());
        OnlineScanner scanner([golden](const QStringList&, int) -> NetshResult {
            return okResult(golden);
        });
        const auto res = scanner.scan(QStringLiteral("WLAN"));
        QVERIFY(res.ok);
        QCOMPARE(res.networks.size(), size_t(2));
        QCOMPARE(res.networks[0].ssid, std::string("TP-LINK_C5BD"));
        QCOMPARE(res.networks[0].signal, 72);
    }

    void scanForInterfacesMergesAcrossNics()
    {
        OnlineScanner scanner([](const QStringList& args, int) -> NetshResult {
            const QString cmd = args.join(QLatin1Char(' '));
            if (cmd.contains(QStringLiteral("interface=WLAN2"))) {
                return okResult("SSID 1 : SharedNet\n"
                                "    Authentication         : WPA2-Personal\n"
                                "    Signal                 : 80%\n"
                                "SSID 2 : OnlyOnSecond\n"
                                "    Authentication         : WPA2-Personal\n"
                                "    Signal                 : 60%\n");
            }
            return okResult("SSID 1 : SharedNet\n"
                            "    Authentication         : WPA2-Personal\n"
                            "    Signal                 : 50%\n");
        });
        const auto res =
            scanner.scanForInterfaces(QStringList{QStringLiteral("WLAN"), QStringLiteral("WLAN2")});
        QVERIFY(res.ok);
        QCOMPARE(res.networks.size(), size_t(2));
        QCOMPARE(res.networks[0].ssid, std::string("SharedNet"));
        QCOMPARE(res.networks[0].signal, 80); // 跨网卡取最强
        QCOMPARE(res.networks[1].ssid, std::string("OnlyOnSecond"));
    }

    void scanLocationError()
    {
        OnlineScanner scanner([](const QStringList&, int) -> NetshResult {
            return failResult(QStringLiteral("Location permission denied"));
        });
        const auto res = scanner.scan(QStringLiteral("WLAN"));
        QVERIFY(!res.ok);
        QVERIFY(res.locationPermission);
    }
};

QTEST_MAIN(TestOnlineScanner)
#include "test_online_scanner.moc"
