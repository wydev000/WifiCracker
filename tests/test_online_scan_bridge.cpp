// Task 8 RED: OnlineScanBridge —— QML 可调的扫描桥（最小形态）。
//
// 现状缺口：OnlineScanner 是纯 C++（无 QObject/QML_ELEMENT），QML 调不到；
// OnlineInterfaceModel 只有 setInterfaces(std::vector)，QML 喂不进扫描结果；
// 进度/结果文件需要只读门面（页面显示条数 + 清空进度 + 启动回灌绿标）。
//
// 最小形态（不新增信号名、不碰 Runner/Scanner 现有语义）：
// - QObject + QML_ELEMENT，后台线程跑 OnlineScanner（RunFn 可注入，测试喂录制文本）；
// - scanning 属性（忙时拒收第二次调用，QML 禁用扫描按钮）；
// - refreshInterfaces() → interfacesReady(QVariantList[{name,description,state}], errorText, locationPermission)
// - scanNetworks(ifaces) → networksReady(QVariantList[{ssid,signal,authentication,encryption,bssids}], errorText, locationPermission)
//   （networks 口径与 OnlineWifiModel::setNetworkMaps 输入一致，QML 直接喂模型）；
// - progressSummary(file) / clearProgress(file)：v2 进度（每 BSSID 游标）
// - resultRecords(file) / resultCount(file)：已猜中.txt（结果回灌）

#include "../src/online/OnlineProgressStore.h"
#include "../src/online/OnlineResultStore.h"
#include "../src/online/OnlineScanBridge.h"

#include <QtTest/QtTest>

#include <QSignalSpy>
#include <QTemporaryDir>

using namespace wifitools;

namespace {

NetshResult okResult(const std::string& out)
{
    NetshResult r;
    r.ok = true;
    r.exitCode = 0;
    r.stdoutText = QString::fromStdString(out);
    return r;
}

NetshResult failResult(const QString& err)
{
    NetshResult r;
    r.ok = false;
    r.exitCode = 1;
    r.stderrText = err;
    return r;
}

} // namespace

class TestOnlineScanBridge : public QObject {
    Q_OBJECT

private slots:
    void qmlSurface()
    {
        OnlineScanBridge bridge;
        const QMetaObject* mo = bridge.metaObject();
        // QML 可调：scanning 属性 + 三个 invokable 入口都在
        QVERIFY(mo->indexOfProperty("scanning") >= 0);
        QVERIFY(mo->indexOfMethod(QMetaObject::normalizedSignature("refreshInterfaces()")) >= 0);
        QVERIFY(mo->indexOfMethod(
                    QMetaObject::normalizedSignature("scanNetworks(QStringList)"))
                >= 0);
        QVERIFY(mo->indexOfMethod(
                    QMetaObject::normalizedSignature("clearProgress(QString)"))
                >= 0);
        QVERIFY(mo->indexOfMethod(
                    QMetaObject::normalizedSignature("resultRecords(QString)"))
                >= 0);
        QVERIFY(mo->indexOfMethod(QMetaObject::normalizedSignature("resultCount(QString)"))
                >= 0);
        QCOMPARE(bridge.scanning(), false);
    }

    void refreshInterfacesEmitsMaps()
    {
        OnlineScanBridge bridge;
        bridge.setRunFn([](const QStringList&, int) -> NetshResult {
            return okResult("There is 1 interface on the system:\n"
                            "\n"
                            "    Name                   : WLAN\n"
                            "    Description            : Test Wireless Adapter\n"
                            "    State                  : connected\n");
        });
        QSignalSpy spy(&bridge, &OnlineScanBridge::interfacesReady);
        bridge.refreshInterfaces();
        QVERIFY(QTest::qWaitFor([&] { return spy.count() > 0; }, 5000));
        QCOMPARE(spy.count(), 1);
        const QVariantList maps = spy.at(0).at(0).toList();
        QCOMPARE(maps.size(), 1);
        const QVariantMap m = maps.at(0).toMap();
        QCOMPARE(m.value(QStringLiteral("name")).toString(), QStringLiteral("WLAN"));
        QCOMPARE(m.value(QStringLiteral("description")).toString(),
                 QStringLiteral("Test Wireless Adapter"));
        QCOMPARE(m.value(QStringLiteral("state")).toString(), QStringLiteral("connected"));
        QCOMPARE(spy.at(0).at(1).toString(), QString());
        QCOMPARE(spy.at(0).at(2).toBool(), false);
    }

    void scanNetworksMergesAcrossNics()
    {
        OnlineScanBridge bridge;
        bridge.setRunFn([](const QStringList& args, int) -> NetshResult {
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
        QSignalSpy spy(&bridge, &OnlineScanBridge::networksReady);
        bridge.scanNetworks(QStringList{QStringLiteral("WLAN"), QStringLiteral("WLAN2")});
        QVERIFY(QTest::qWaitFor([&] { return spy.count() > 0; }, 5000));
        const QVariantList maps = spy.at(0).at(0).toList();
        QCOMPARE(maps.size(), 2);
        // 跨网卡按 SSID 取最强：SharedNet 取 80
        QCOMPARE(maps.at(0).toMap().value(QStringLiteral("ssid")).toString(),
                 QStringLiteral("SharedNet"));
        QCOMPARE(maps.at(0).toMap().value(QStringLiteral("signal")).toInt(), 80);
    }

    void locationPermissionPropagates()
    {
        OnlineScanBridge bridge;
        bridge.setRunFn([](const QStringList&, int) -> NetshResult {
            return failResult(QStringLiteral("Location permission denied"));
        });
        QSignalSpy spy(&bridge, &OnlineScanBridge::interfacesReady);
        bridge.refreshInterfaces();
        QVERIFY(QTest::qWaitFor([&] { return spy.count() > 0; }, 5000));
        QVERIFY(spy.at(0).at(0).toList().isEmpty());
        QVERIFY(!spy.at(0).at(1).toString().isEmpty());
        QCOMPARE(spy.at(0).at(2).toBool(), true);
    }

    void progressSummaryAndClear()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString file = dir.path() + QStringLiteral("/进度.json");
        {
            OnlineProgressStore store(std::filesystem::path(file.toStdWString()));
            store.load();
            store.setFingerprint(QStringLiteral("fp"));
            auto& t = store.ensure("aa:bb:cc:dd:ee:01", "TestNet", "aa:bb:cc:dd:ee:01");
            t.total = 10;
            t.cursor = 4;
            t.tried = 3;
            t.addPending(7, 8);
            QVERIFY(store.save());
        }
        OnlineScanBridge bridge;
        const QVariantMap summary = bridge.progressSummary(file);
        QCOMPARE(summary.value(QStringLiteral("traversed")).toLongLong(), qint64(4));
        QCOMPARE(summary.value(QStringLiteral("total")).toLongLong(), qint64(10));
        QCOMPARE(summary.value(QStringLiteral("pending")).toLongLong(), qint64(1));
        QCOMPARE(summary.value(QStringLiteral("targets")).toInt(), 1);
        QCOMPARE(summary.value(QStringLiteral("resumable")).toBool(), true);

        bridge.clearProgress(file);
        const QVariantMap cleared = bridge.progressSummary(file);
        QCOMPARE(cleared.value(QStringLiteral("traversed")).toLongLong(), qint64(0));
        QCOMPARE(cleared.value(QStringLiteral("targets")).toInt(), 0);
    }

    void resultRecordsAndCount()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString file = dir.path() + QStringLiteral("/已猜中.txt");
        {
            OnlineResultStore store(std::filesystem::path(file.toStdWString()));
            OnlineCrackedRecord rec;
            rec.ssid = "TestNet";
            rec.bssid = "aa:bb:cc:dd:ee:01";
            rec.encryption = "AES";
            rec.password = "pw-11111";
            QVERIFY(store.add(rec));
        }
        OnlineScanBridge bridge;
        QCOMPARE(bridge.resultCount(file), 1);
        const QVariantList records = bridge.resultRecords(file);
        QCOMPARE(records.size(), 1);
        QCOMPARE(records.at(0).toMap().value(QStringLiteral("bssid")).toString(),
                 QStringLiteral("aa:bb:cc:dd:ee:01"));
        QCOMPARE(records.at(0).toMap().value(QStringLiteral("password")).toString(),
                 QStringLiteral("pw-11111"));
    }
};

QTEST_MAIN(TestOnlineScanBridge)
#include "test_online_scan_bridge.moc"
