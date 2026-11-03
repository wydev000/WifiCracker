// Task 7 RED: OnlineInterfaceModel + OnlineWifiModel（QML 勾选模型）。
//
// 口径（见 .agents/2026-10-08_185500-online-guess.md Task 7）：
// - label = description || name || "-"（对齐 on_interfaces 网卡行）
// - setInterfaces/setNetworks 保留上次勾选（对齐 checked_names/checked_ssids）
// - WiFi 按信号降序；缺失字段 data() 直接给 "-"；frequency 照抄 format_frequency
// - best_bssid：按 RSSI 最大，缺失按 -1000——Phase B 的 netsh 文本无 RSSI 字段，
//   全部缺席打平取首个 BSSID（与 Python max 首个最大一致；刻意不用 signal 排序）
// - 过滤只存文本不删行（QML delegate 按 filterText visible），勾选保留

#include <QtTest>

#include "../src/online/OnlineInterfaceModel.h"
#include "../src/online/OnlineWifiModel.h"

using namespace wifitools;

namespace {

OnlineNetwork makeNet(const std::string& ssid, int signal, const std::string& auth = "WPA2-Personal",
                      const std::string& enc = "CCMP")
{
    OnlineNetwork n;
    n.ssid = ssid;
    n.signal = signal;
    n.authentication = auth;
    n.encryption = enc;
    return n;
}

} // namespace

class TestOnlineModels : public QObject {
    Q_OBJECT

private slots:
    // ---- OnlineInterfaceModel ----
    void labelPrefersDescription()
    {
        OnlineInterfaceModel m;
        std::vector<OnlineInterface> ifs(1);
        ifs[0].name = "WLAN";
        ifs[0].description = "Intel Wi-Fi";
        m.setInterfaces(ifs);
        QCOMPARE(m.rowCount(), 1);
        const QModelIndex idx = m.index(0, 0);
        QCOMPARE(m.data(idx, OnlineInterfaceModel::LabelRole).toString(),
                 QStringLiteral("Intel Wi-Fi"));
    }

    void labelFallsBackToNameThenDash()
    {
        OnlineInterfaceModel m;
        std::vector<OnlineInterface> ifs(2);
        ifs[0].name = "WLAN";
        ifs[0].description = "";
        ifs[1].name = "";
        ifs[1].description = "";
        m.setInterfaces(ifs);
        QCOMPARE(m.data(m.index(0, 0), OnlineInterfaceModel::LabelRole).toString(),
                 QStringLiteral("WLAN"));
        QCOMPARE(m.data(m.index(1, 0), OnlineInterfaceModel::LabelRole).toString(),
                 QStringLiteral("-"));
    }

    void interfacesPreserveCheckedAcrossRefresh()
    {
        OnlineInterfaceModel m;
        std::vector<OnlineInterface> ifs(2);
        ifs[0].name = "WLAN";
        ifs[1].name = "WLAN 2";
        m.setInterfaces(ifs);
        m.setChecked(1, true);
        m.setChecked(0, false);
        // 刷新：改序 + 新增，旧勾选按名保留，新网卡默认不勾
        std::vector<OnlineInterface> ifs2(3);
        ifs2[0].name = "WLAN 2";
        ifs2[1].name = "WLAN";
        ifs2[2].name = "WLAN 3";
        m.setInterfaces(ifs2);
        QCOMPARE(m.checkedNames(), QStringList{QStringLiteral("WLAN 2")});
        QCOMPARE(m.data(m.index(0, 0), OnlineInterfaceModel::CheckedRole).toBool(), true);
        QCOMPARE(m.data(m.index(1, 0), OnlineInterfaceModel::CheckedRole).toBool(), false);
        QCOMPARE(m.data(m.index(2, 0), OnlineInterfaceModel::CheckedRole).toBool(), false);
    }

    void interfacesFirstLoadChecksFirstOnly()
    {
        // §6.1：QML 默认只勾选首个网卡——首次填充时模型直接落实，页面无需额外逻辑
        OnlineInterfaceModel m;
        std::vector<OnlineInterface> ifs(2);
        ifs[0].name = "WLAN";
        ifs[1].name = "WLAN 2";
        m.setInterfaces(ifs);
        QCOMPARE(m.checkedNames(), QStringList{QStringLiteral("WLAN")});
    }

    void interfacesCheckAll()
    {
        OnlineInterfaceModel m;
        QVERIFY(!m.allChecked());
        std::vector<OnlineInterface> ifs(2);
        ifs[0].name = "A";
        ifs[1].name = "B";
        m.setInterfaces(ifs);
        QVERIFY(!m.allChecked());
        m.checkAll(false);
        QVERIFY(m.checkedNames().isEmpty());
        QVERIFY(!m.allChecked());
        m.checkAll(true);
        QCOMPARE(m.checkedNames().size(), 2);
        QVERIFY(m.allChecked());
    }

    void interfacesCheckedInterfaces()
    {
        OnlineInterfaceModel m;
        std::vector<OnlineInterface> ifs(2);
        ifs[0].name = "WLAN";
        ifs[0].description = "Intel Wi-Fi";
        ifs[1].name = "WLAN 2";
        ifs[1].description = "Realtek";
        m.setInterfaces(ifs);
        m.checkAll(true);
        const QVariantList list = m.checkedInterfaces();
        QCOMPARE(list.size(), 2);
        QCOMPARE(list[0].toMap().value(QStringLiteral("name")).toString(), QStringLiteral("WLAN"));
        QCOMPARE(list[0].toMap().value(QStringLiteral("description")).toString(), QStringLiteral("Intel Wi-Fi"));
    }

    void interfacesSetCheckedNames()
    {
        OnlineInterfaceModel m;
        std::vector<OnlineInterface> ifs(3);
        ifs[0].name = "WLAN";
        ifs[1].name = "WLAN 2";
        ifs[2].name = "WLAN 3";
        m.setInterfaces(ifs);
        // 初始仅勾首个
        QCOMPARE(m.checkedNames(), QStringList{"WLAN"});

        // 批量指定勾选 WLAN 2 和 WLAN 3
        m.setCheckedNames({"WLAN 2", "WLAN 3"});
        QStringList checked = m.checkedNames();
        QCOMPARE(checked.size(), 2);
        QVERIFY(checked.contains("WLAN 2"));
        QVERIFY(checked.contains("WLAN 3"));
        QVERIFY(!checked.contains("WLAN"));

        // 传入空列表：所有网卡均应取消勾选，不应强制勾选首个
        m.setCheckedNames(QStringList{});
        QVERIFY(m.checkedNames().isEmpty());

        // 刷新接口：由于已有明确勾选配置（m_hadChecked = true），刷新后应维持全未勾选，不应重置为仅勾首个
        m.setInterfaces(ifs);
        QVERIFY(m.checkedNames().isEmpty());
    }

    // ---- OnlineWifiModel ----
    void networksSortBySignalDesc()
    {
        OnlineWifiModel m;
        m.setNetworks({makeNet("Weak", 20), makeNet("Strong", 80), makeNet("Mid", 50)});
        QCOMPARE(m.rowCount(), 3);
        QCOMPARE(m.data(m.index(0, 0), OnlineWifiModel::SsidRole).toString(),
                 QStringLiteral("Strong"));
        QCOMPARE(m.data(m.index(1, 0), OnlineWifiModel::SsidRole).toString(),
                 QStringLiteral("Mid"));
        QCOMPARE(m.data(m.index(2, 0), OnlineWifiModel::SsidRole).toString(),
                 QStringLiteral("Weak"));
    }

    void networksPreserveCheckedSsid()
    {
        OnlineWifiModel m;
        m.setNetworks({makeNet("A", 90), makeNet("B", 80)});
        m.setChecked(1, true); // 勾 B
        m.setChecked(0, false);
        m.setNetworks({makeNet("B", 81), makeNet("A", 91), makeNet("C", 70)});
        QCOMPARE(m.checkedTargets().size(), 1);
        QCOMPARE(m.checkedTargets().at(0).toMap().value(QStringLiteral("ssid")).toString(),
                 QStringLiteral("B"));
    }

    void setCrackedMarksGreenAndStoresPassword()
    {
        OnlineWifiModel m;
        m.setNetworks({makeNet("A", 90)});
        QVERIFY(!m.cracked(QStringLiteral("A")));
        m.setCracked(QStringLiteral("A"), QStringLiteral("secret123"));
        QVERIFY(m.cracked(QStringLiteral("A")));
        QVERIFY(!m.cracked(QStringLiteral("Nope")));
        QCOMPARE(m.data(m.index(0, 0), OnlineWifiModel::CrackedRole).toBool(), true);
        QCOMPARE(m.data(m.index(0, 0), OnlineWifiModel::PasswordRole).toString(),
                 QStringLiteral("secret123"));
    }

    void setCrackedWithoutBssidFallsBackToSsid()
    {
        OnlineWifiModel m;
        m.setNetworks({makeNet("A", 90)});
        QVERIFY(!m.cracked(QStringLiteral("A")));
        m.setCracked(QString(), QStringLiteral("A"), QStringLiteral("secret123"));
        QVERIFY(m.cracked(QStringLiteral("A")));
        QCOMPARE(m.data(m.index(0, 0), OnlineWifiModel::PasswordRole).toString(),
                 QStringLiteral("secret123"));
    }

    void setTargetStatusSetsNote()
    {
        OnlineWifiModel m;
        m.setNetworks({makeNet("A", 90)});
        m.setTargetStatus(QString(), QStringLiteral("A"), QStringLiteral("待重试"), 5, 10, QStringLiteral("连接超时"));
        QCOMPARE(m.data(m.index(0, 0), OnlineWifiModel::StatusRole).toString(), QStringLiteral("待重试"));
        QCOMPARE(m.data(m.index(0, 0), OnlineWifiModel::NoteRole).toString(), QStringLiteral("连接超时"));
    }

    void checkedTargetsCarryAuthEnc()
    {
        OnlineWifiModel m;
        m.setNetworks({makeNet("A", 90, "WPA2-Personal", "CCMP")});
        m.setChecked(0, true);
        const QVariantList targets = m.checkedTargets();
        QCOMPARE(targets.size(), 1);
        const QVariantMap t = targets.at(0).toMap();
        QCOMPARE(t.value(QStringLiteral("ssid")).toString(), QStringLiteral("A"));
        QCOMPARE(t.value(QStringLiteral("authentication")).toString(),
                 QStringLiteral("WPA2-Personal"));
        QCOMPARE(t.value(QStringLiteral("encryption")).toString(), QStringLiteral("CCMP"));
    }

    void missingFieldsShowDash()
    {
        OnlineWifiModel m;
        OnlineNetwork n;
        n.ssid = "Bare";
        m.setNetworks({n});
        const QModelIndex idx = m.index(0, 0);
        QCOMPARE(m.data(idx, OnlineWifiModel::SsidRole).toString(), QStringLiteral("Bare"));
        QCOMPARE(m.data(idx, OnlineWifiModel::SignalRole).toInt(), 0);
        QCOMPARE(m.data(idx, OnlineWifiModel::AuthenticationRole).toString(), QStringLiteral("-"));
        QCOMPARE(m.data(idx, OnlineWifiModel::EncryptionRole).toString(), QStringLiteral("-"));
        QCOMPARE(m.data(idx, OnlineWifiModel::BssidRole).toString(), QStringLiteral("-"));
        QCOMPARE(m.data(idx, OnlineWifiModel::RssiRole).toString(), QStringLiteral("-"));
        QCOMPARE(m.data(idx, OnlineWifiModel::ChannelRole).toString(), QStringLiteral("-"));
        QCOMPARE(m.data(idx, OnlineWifiModel::FrequencyRole).toString(), QStringLiteral("-"));
        QCOMPARE(m.data(idx, OnlineWifiModel::CrackedRole).toBool(), false);
    }

    void formatFrequencyPortsNeTools()
    {
        // 照抄 wifi_table.format_frequency
        QCOMPARE(OnlineWifiModel::formatFrequency(QString()), QStringLiteral("-"));
        QCOMPARE(OnlineWifiModel::formatFrequency(QStringLiteral("2412000")),
                 QStringLiteral("2412 MHz"));
        QCOMPARE(OnlineWifiModel::formatFrequency(QStringLiteral("2400")),
                 QStringLiteral("2400 MHz"));
        QCOMPARE(OnlineWifiModel::formatFrequency(QStringLiteral("auto")),
                 QStringLiteral("auto"));
    }

    void bssidTakesFirstBssidRow()
    {
        // Phase B 无 RSSI：全部按 -1000 打平 → 取首个（不用 signal 排序）
        OnlineWifiModel m;
        OnlineNetwork n = makeNet("Multi", 70);
        n.bssids.push_back(OnlineBssid{"aa:bb:cc:dd:ee:02", 50});
        n.bssids.push_back(OnlineBssid{"aa:bb:cc:dd:ee:01", 80});
        m.setNetworks({n});
        QCOMPARE(m.data(m.index(0, 0), OnlineWifiModel::BssidRole).toString(),
                 QStringLiteral("aa:bb:cc:dd:ee:02"));
    }

    void filterTextKeepsRowsAndChecks()
    {
        OnlineWifiModel m;
        m.setNetworks({makeNet("HomeNet", 90), makeNet("Office", 80)});
        m.setChecked(0, true);
        m.setFilterText(QStringLiteral("home"));
        QCOMPARE(m.filterText(), QStringLiteral("home"));
        // P2-21: 真实过滤行，避免 ListView 空白断层
        QCOMPARE(m.rowCount(), 1);
        QCOMPARE(m.data(m.index(0, 0), OnlineWifiModel::SsidRole).toString(), QStringLiteral("HomeNet"));
        // 勾选依然保留不受过滤影响
        QCOMPARE(m.checkedTargets().size(), 1);
        // 清空过滤后恢复两行
        m.setFilterText(QStringLiteral(""));
        QCOMPARE(m.rowCount(), 2);
    }

    void networksPreserveCrackedAcrossRescan()
    {
        OnlineWifiModel m;
        m.setNetworks({makeNet("A", 90)});
        m.setCracked(QStringLiteral("A"), QStringLiteral("pw"));
        m.setNetworks({makeNet("A", 88)}); // 重扫不丢绿
        QVERIFY(m.cracked(QStringLiteral("A")));
        QCOMPARE(m.data(m.index(0, 0), OnlineWifiModel::PasswordRole).toString(),
                 QStringLiteral("pw"));
    }

    void networkMapsFeedFromQmlShape()
    {
        // QML 侧喂 QVariantList<Map> 通道
        OnlineWifiModel m;
        QVariantMap net;
        net.insert(QStringLiteral("ssid"), QStringLiteral("QmlNet"));
        net.insert(QStringLiteral("signal"), 66);
        net.insert(QStringLiteral("authentication"), QStringLiteral("WPA2-Personal"));
        net.insert(QStringLiteral("encryption"), QStringLiteral("CCMP"));
        QVariantMap bss;
        bss.insert(QStringLiteral("bssid"), QStringLiteral("11:22:33:44:55:66"));
        bss.insert(QStringLiteral("signal"), 66);
        net.insert(QStringLiteral("bssids"), QVariantList{bss});
        m.setNetworkMaps({net});
        QCOMPARE(m.rowCount(), 1);
        QCOMPARE(m.data(m.index(0, 0), OnlineWifiModel::SsidRole).toString(),
                 QStringLiteral("QmlNet"));
        QCOMPARE(m.data(m.index(0, 0), OnlineWifiModel::BssidRole).toString(),
                 QStringLiteral("11:22:33:44:55:66"));
    }

    void interfacesCodeRoleAndHelpers()
    {
        OnlineInterfaceModel m;
        std::vector<OnlineInterface> ifs(2);
        ifs[0].name = "WLAN 1";
        ifs[0].description = "Realtek";
        ifs[1].name = "WLAN 2";
        ifs[1].description = "Intel";
        m.setInterfaces(ifs);

        QCOMPARE(m.data(m.index(0, 0), OnlineInterfaceModel::CodeRole).toString(), QStringLiteral("[A]"));
        QCOMPARE(m.data(m.index(1, 0), OnlineInterfaceModel::CodeRole).toString(), QStringLiteral("[B]"));
        QCOMPARE(m.codeForName(QStringLiteral("WLAN 1")), QStringLiteral("[A]"));
        QCOMPARE(m.codeForName(QStringLiteral("WLAN 2")), QStringLiteral("[B]"));
        QCOMPARE(m.codeForRow(0), QStringLiteral("[A]"));
        QCOMPARE(m.codeForRow(1), QStringLiteral("[B]"));
        QCOMPARE(m.interfaceNames(), (QStringList{QStringLiteral("WLAN 1"), QStringLiteral("WLAN 2")}));
    }

    void wifiModelVisibleNicsFormatting()
    {
        OnlineWifiModel m;
        m.setInterfaceOrder({QStringLiteral("WLAN 1"), QStringLiteral("WLAN 2")});

        OnlineNetwork n1;
        n1.ssid = "DualNet";
        n1.signal = 85;
        n1.nicSignals = {{"WLAN 1", 85}, {"WLAN 2", 40}};

        OnlineNetwork n2;
        n2.ssid = "ExclNet";
        n2.signal = 20;
        n2.nicSignals = {{"WLAN 1", 20}};

        m.setNetworks({n1, n2});
        QCOMPARE(m.rowCount(), 2);
        QCOMPARE(m.data(m.index(0, 0), OnlineWifiModel::VisibleNicsRole).toString(),
                 QStringLiteral("[A] 85%, [B] 40%"));
        QCOMPARE(m.data(m.index(1, 0), OnlineWifiModel::VisibleNicsRole).toString(),
                 QStringLiteral("[A] 20%"));

        m.setChecked(0, true);
        const auto targets = m.checkedTargets();
        QCOMPARE(targets.size(), 1);
        QVERIFY(targets[0].toMap().contains(QStringLiteral("nicSignals")));
        const auto sigList = targets[0].toMap().value(QStringLiteral("nicSignals")).toList();
        QCOMPARE(sigList.size(), 2);
        QCOMPARE(sigList[0].toMap().value(QStringLiteral("nic")).toString(), QStringLiteral("WLAN 1"));
        QCOMPARE(sigList[0].toMap().value(QStringLiteral("signal")).toInt(), 85);
    }
};

QTEST_MAIN(TestOnlineModels)
#include "test_online_models.moc"
