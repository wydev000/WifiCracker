// NetshClient 测试（对标 NeTools NetshManager，只测参数拼装与返回码口径）
//
// 真机调用留给 Task 10 手工验证：此处用可注入的 program（假 netsh.bat）
// 测"缺失→127"，用参数回显测 connect 双参数 + interface 可选追加。
// 注意：QProcess 跑 .bat 需要经由 cmd.exe，测试里 program 指向 cmd，
// args 前置 /c + bat 路径——拼装逻辑与 NetshClient 同构。

#include "../src/online/NetshClient.h"

#include <QtTest/QtTest>

#include <QFileInfo>
#include <QTemporaryDir>
#include <atomic>
#include <chrono>
#include <thread>

using namespace wifitools;

class TestNetshClient : public QObject
{
    Q_OBJECT

private slots:
    void missingProgramReturns127()
    {
        NetshClient client(QStringLiteral("C:/no/such/netsh.exe"));
        const NetshResult r = client.run(QStringList{QStringLiteral("wlan"),
                                                     QStringLiteral("show"),
                                                     QStringLiteral("interfaces")});
        QVERIFY(!r.ok);
        QCOMPARE(r.exitCode, 127);
    }

    void cancelKillsInflightWith130()
    {
        // 用 ping 做一个"长时间运行"的子进程：cancel 置位后应 kill 并返回 130
        NetshClient client(QStringLiteral("C:/Windows/System32/ping.exe"));
        std::atomic<bool> cancel{false};
        // run 是阻塞调用，同线程的 QTimer 不会触发：用 std::thread 置 cancel
        std::thread canceller([&] {
            std::this_thread::sleep_for(std::chrono::milliseconds(300));
            cancel.store(true);
        });
        const NetshResult r =
            client.run(QStringList{QStringLiteral("-n"), QStringLiteral("30"),
                                   QStringLiteral("127.0.0.1")},
                       25000, &cancel);
        QVERIFY(!r.ok);
        QCOMPARE(r.exitCode, 130);
        canceller.join();
    }

    void cancelStartedOnlyKillsWith130()
    {
        NetshClient client(QStringLiteral("C:/Windows/System32/ping.exe"));
        std::atomic<bool> cancel{true};
        const NetshResult r =
            client.run(QStringList{QStringLiteral("-n"), QStringLiteral("30"),
                                   QStringLiteral("127.0.0.1")},
                       25000, &cancel);
        QVERIFY(!r.ok);
        QCOMPARE(r.exitCode, 130);
    }

    void decodeBomAndCrlf()
    {
        const QByteArray withBom = QByteArray::fromHex("efbbbf") + "SSID : ABC\r\n";
        QCOMPARE(NetshClient::decode(withBom), QStringLiteral("SSID : ABC\r\n"));
        const QByteArray gbk = QByteArray::fromHex("b2e2cad4");
        QCOMPARE(NetshClient::decode(gbk), QString::fromLocal8Bit(gbk));
    }

    void timeoutKillsWith124()
    {
        // 超时口径：短预算跑长进程 → kill 并返回 124（stderr 带"超时"兜底文案）
        NetshClient client(QStringLiteral("C:/Windows/System32/ping.exe"));
        const NetshResult r =
            client.run(QStringList{QStringLiteral("-n"), QStringLiteral("30"),
                                   QStringLiteral("127.0.0.1")},
                       500, nullptr);
        QVERIFY(!r.ok);
        QCOMPARE(r.exitCode, 124);
        QVERIFY(r.stderrText.contains(QStringLiteral("超时")));
    }

    void connectBuildsDualParams()
    {
        // 参数拼装是纯函数，可直接断言（旧两参重载：profileName = ssid）
        QCOMPARE(NetshClient::connectArgs(QStringLiteral("MySsid"), {}),
                 QStringList({QStringLiteral("wlan"), QStringLiteral("connect"),
                              QStringLiteral("name=MySsid"), QStringLiteral("ssid=MySsid")}));
        QCOMPARE(NetshClient::connectArgs(QStringLiteral("MySsid"),
                                          QStringLiteral("WLAN")),
                 QStringList({QStringLiteral("wlan"), QStringLiteral("connect"),
                              QStringLiteral("name=MySsid"), QStringLiteral("ssid=MySsid"),
                              QStringLiteral("interface=WLAN")}));
    }

    void connectArgsSeparatesProfileFromSsid()
    {
        // 生产路径三参版：name= 是临时 profile 的唯一名，ssid= 是真实 SSID。
        // P0-3/P0-4 的根因之一就是旧实现把 SSID 同时塞给了这两个参数。
        const QStringList args = NetshClient::connectArgs(
            QStringLiteral("WiFiTools-0123456789abcdef0123"), QStringLiteral("RealSSID"),
            QStringLiteral("WLAN"));
        QCOMPARE(args, QStringList({QStringLiteral("wlan"), QStringLiteral("connect"),
                                    QStringLiteral("name=WiFiTools-0123456789abcdef0123"),
                                    QStringLiteral("ssid=RealSSID"),
                                    QStringLiteral("interface=WLAN")}));
        // 顺序与内容都钉死：name= 在前、ssid= 在后，且两者不是同一个值
        QCOMPARE(args[2].left(5), QStringLiteral("name="));
        QCOMPARE(args[3].left(5), QStringLiteral("ssid="));
        QCOMPARE(args[2].mid(5), QStringLiteral("WiFiTools-0123456789abcdef0123"));
        QCOMPARE(args[3].mid(5), QStringLiteral("RealSSID"));

        // 不传 iface 时不追加 interface=（interface= 是可选尾巴）
        const QStringList noIface = NetshClient::connectArgs(
            QStringLiteral("WiFiTools-0123456789abcdef0123"), QStringLiteral("RealSSID"), {});
        QVERIFY(noIface.size() == 4);
        QCOMPARE(noIface[2], QStringLiteral("name=WiFiTools-0123456789abcdef0123"));
        QCOMPARE(noIface[3], QStringLiteral("ssid=RealSSID"));
    }

    void addProfileUsesAbsolutePath()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QStringList args =
            NetshClient::addProfileArgs(QStringLiteral("profile_WLAN.xml"), {});
        QVERIFY(args.size() == 4);
        QVERIFY(args[3].startsWith(QStringLiteral("filename=")));
        QVERIFY(QFileInfo(args[3].mid(9)).isAbsolute());
    }

    void deleteProfileUsesProfileName()
    {
        // delete profile name= 必须是 profile 名（临时配置的唯一名），不是 SSID
        const QStringList args = NetshClient::deleteProfileArgs(
            QStringLiteral("WiFiTools-0123456789abcdef0123"), QStringLiteral("WLAN"));
        QCOMPARE(args, QStringList({QStringLiteral("wlan"), QStringLiteral("delete"),
                                    QStringLiteral("profile"),
                                    QStringLiteral("name=WiFiTools-0123456789abcdef0123"),
                                    QStringLiteral("interface=WLAN")}));
    }
};

QTEST_MAIN(TestNetshClient)
#include "test_netsh_client.moc"
