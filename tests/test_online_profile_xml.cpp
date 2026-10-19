// 在线猜密码 Profile XML 构建测试（对标 NeTools xml_builder.py）
//
// 三处与 NeTools 的刻意差异，各自有用例钉住：
//   1) classify() 预检（企业级 / OWE / WPA-NONE / 802.1X / 空认证一律 Unsupported，白名单口径）；
//   2) profile 名与 SSID 解耦：<name> 是唯一临时名，<SSID><name> 才是真实 SSID（P0-4）；
//   3) 64 位十六进制原始密钥用 keyType=networkKey，其余用 passPhrase。

#include "../src/online/OnlineProfileXml.h"

#include <QtTest/QtTest>

#include <optional>
#include <string>

using namespace wifitools;

namespace {

/// 子串出现次数（用于断言「兼容重载下两个 <name> 都是 SSID」）。
size_t countOf(const std::string& haystack, const std::string& needle)
{
    size_t count = 0;
    for (size_t pos = haystack.find(needle); pos != std::string::npos;
         pos = haystack.find(needle, pos + needle.size()))
        ++count;
    return count;
}

} // namespace

class TestOnlineProfileXml : public QObject
{
    Q_OBJECT

private slots:
    void authMapping()
    {
        QCOMPARE(OnlineProfileXml::authFromScan("WPA2-Personal"), std::string("WPA2PSK"));
        QCOMPARE(OnlineProfileXml::authFromScan("WPA3-Personal"), std::string("WPA3SAE"));
        // 开放网络没有 WPA token：必须先判 OPEN / 开放，否则会落到缺省 WPA2PSK
        QCOMPARE(OnlineProfileXml::authFromScan("开放式"), std::string("open"));
    }

    void classifyPsk()
    {
        QCOMPARE(OnlineProfileXml::classify("WPA2-Personal", "AES"), AuthClass::Psk);
        QCOMPARE(OnlineProfileXml::classify("WPA3-Personal", "CCMP"), AuthClass::Psk);
        // zh-CN 的真机值（P0-5b：只认 ASCII 时这些会被当成未知/企业级）
        QCOMPARE(OnlineProfileXml::classify("WPA2-个人", ""), AuthClass::Psk);
        QCOMPARE(OnlineProfileXml::classify("WPA3-个人", ""), AuthClass::Psk);
        // 下面这条只是加密列为空：认证仍是口令型，不能因为空加密就判 Unsupported
        QCOMPARE(OnlineProfileXml::classify("WPA2-Personal", ""), AuthClass::Psk);
    }

    void classifyUnsupported()
    {
        QCOMPARE(OnlineProfileXml::classify("WPA2-Enterprise", "AES"), AuthClass::Unsupported);
        QCOMPARE(OnlineProfileXml::classify("WPA2-企业", ""), AuthClass::Unsupported);
        QCOMPARE(OnlineProfileXml::classify("OWE", ""), AuthClass::Unsupported);
        QCOMPARE(OnlineProfileXml::classify("WPA-NONE", ""), AuthClass::Unsupported);
        QCOMPARE(OnlineProfileXml::classify("802.1X", ""), AuthClass::Unsupported);
        // 认证为空 = 安全信息没读到：不猜（盲猜整本字典只会给出错误结论）
        QCOMPARE(OnlineProfileXml::classify("", ""), AuthClass::Unsupported);
    }

    void classifyOpen()
    {
        QCOMPARE(OnlineProfileXml::classify("开放式", ""), AuthClass::Open);
        QCOMPARE(OnlineProfileXml::classify("Open", ""), AuthClass::Open);
    }

    void profileNameIndependentOfSsid()
    {
        const std::string profileName = "WiFiTools-0123456789abcdef0123";
        const std::string ssid = "测试网络";
        QVERIFY(profileName != ssid);

        const std::string xml =
            OnlineProfileXml::build(profileName, ssid, std::string("secret123"), "WPA2-Personal",
                                    "AES");
        // <name> 必须是唯一 profile 名（delete profile name= 靠它），真实 SSID 只在 SSIDConfig 里
        QVERIFY(xml.find("<name>" + profileName + "</name>") != std::string::npos);
        QVERIFY(xml.find("<SSID>\n            <name>" + ssid + "</name>") != std::string::npos);
        QCOMPARE(countOf(xml, "<name>"), size_t(2));
    }

    void hexKeyUsesNetworkKey()
    {
        const std::string hex64(64, 'a'); // 64 hex = 原始 PSK 形态
        const std::string xml = OnlineProfileXml::build("WiFiTools-aaaaaaaaaaaaaaaaaaaa", "Net",
                                                        hex64, "WPA2-Personal", "AES");
        QVERIFY(xml.find("<keyType>networkKey</keyType>") != std::string::npos);
        QVERIFY(xml.find("<keyMaterial>" + hex64 + "</keyMaterial>") != std::string::npos);
    }

    void passphraseUsesPassPhrase()
    {
        const std::string xml = OnlineProfileXml::build("WiFiTools-bbbbbbbbbbbbbbbbbbbb", "Net",
                                                        std::string("plain-pass-123"),
                                                        "WPA2-Personal", "AES");
        QVERIFY(xml.find("<keyType>passPhrase</keyType>") != std::string::npos);
        QVERIFY(xml.find("<keyType>networkKey</keyType>") == std::string::npos);
    }

    void legacyFourArgBuildUsesSsidAsProfileName()
    {
        // 旧 4 参重载（profile 名 = SSID）仍可用：只给兼容/旧测试用，生产路径必须传唯一名
        const std::string xml =
            OnlineProfileXml::build("LegacySsid", std::string("secret123"), "WPA2-Personal", "AES");
        QCOMPARE(countOf(xml, "<name>LegacySsid</name>"), size_t(2));
    }

    void escapesXml()
    {
        const std::string xml = OnlineProfileXml::build("A&B<>\"'", "p<ss>&\"",
                                                        std::string("k<ey>&\""), "WPA2-Personal",
                                                        "AES");
        QVERIFY(xml.find("A&amp;B") != std::string::npos);
        QVERIFY(xml.find("p&lt;ss&gt;") != std::string::npos);
        QVERIFY(xml.find("&amp;&quot;") != std::string::npos);
        QVERIFY(xml.find("&#x27;") != std::string::npos);
    }

    void openHasNoSharedKey()
    {
        const std::string xml = OnlineProfileXml::build("WiFiTools-cccccccccccccccccccc", "OpenNet",
                                                        std::nullopt, "开放式", "无");
        QVERIFY(xml.find("<sharedKey>") == std::string::npos);
        QVERIFY(xml.find("<authentication>open</authentication>") != std::string::npos);
        QVERIFY(xml.find("<encryption>none</encryption>") != std::string::npos);
    }

    void plausiblePskRules()
    {
        QVERIFY(!OnlineProfileXml::isPlausiblePsk(std::string("1234567"))); // 7 字符太短
        QVERIFY(OnlineProfileXml::isPlausiblePsk(std::string("12345678"))); // 8 字符下限
        QVERIFY(OnlineProfileXml::isPlausiblePsk(std::string(63, 'a')));    // 63 字符上限
        QVERIFY(OnlineProfileXml::isPlausiblePsk(std::string(64, 'a')));    // 64 hex 原始密钥
        QVERIFY(!OnlineProfileXml::isPlausiblePsk(std::string(64, 'z')));   // 64 长但非 hex
        QVERIFY(OnlineProfileXml::isPlausiblePsk(std::nullopt));           // 开放网络
    }
};

QTEST_MAIN(TestOnlineProfileXml)
#include "test_online_profile_xml.moc"
