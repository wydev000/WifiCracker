// 在线猜密码 Profile XML 构建测试（对标 NeTools xml_builder.py）
//
// 映射梯子照抄 NeTools 顺序（WPA3→WPA2→WPA→OPEN→缺省 WPA2PSK），
// 另加 classify() 预检把企业级/EAP/OWE/WPA-NONE 拦成 Unsupported——
// NeTools 原样踩坑（WPA-Enterprise 含 WPA 滑进 WPAPSK、OWE 落进缺省 WPA2PSK），此处不跟。

#include "../src/online/OnlineProfileXml.h"

#include <QtTest/QtTest>

#include <string>

using namespace wifitools;

class TestOnlineProfileXml : public QObject
{
    Q_OBJECT

private slots:
    void authMapping()
    {
        QCOMPARE(OnlineProfileXml::authFromScan("WPA2-Personal"), std::string("WPA2PSK"));
        QCOMPARE(OnlineProfileXml::authFromScan("WPA3-Personal"), std::string("WPA3SAE"));
        QCOMPARE(OnlineProfileXml::authFromScan("开放式"), std::string("open"));
    }

    void escapesXml()
    {
        const auto xml = OnlineProfileXml::build("A&B<>\"'", "p<ss>&\"", "WPA2-Personal", "AES");
        QVERIFY(xml.find("A&amp;B") != std::string::npos);
        QVERIFY(xml.find("p&lt;ss&gt;") != std::string::npos);
        QVERIFY(xml.find("&amp;&quot;") != std::string::npos);
        QVERIFY(xml.find("&#x27;") != std::string::npos);
    }

    void openHasNoSharedKey()
    {
        const auto xml = OnlineProfileXml::build("OpenNet", std::nullopt, "Open", "");
        QVERIFY(xml.find("<sharedKey>") == std::string::npos);
    }

    void classifyUnsupported()
    {
        QCOMPARE(OnlineProfileXml::classify("WPA2-Enterprise", "AES"), AuthClass::Unsupported);
        QCOMPARE(OnlineProfileXml::classify("OWE", ""), AuthClass::Unsupported);
        QCOMPARE(OnlineProfileXml::classify("WPA-NONE", ""), AuthClass::Unsupported);
        QCOMPARE(OnlineProfileXml::classify("WPA2-Personal", "AES"), AuthClass::Psk);
        QCOMPARE(OnlineProfileXml::classify("开放式", ""), AuthClass::Open);
    }
};

QTEST_MAIN(TestOnlineProfileXml)
#include "test_online_profile_xml.moc"
