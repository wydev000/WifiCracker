#include <QTest>
#include <QTemporaryDir>
#include <fstream>
#include "../src/filter/RanApExcluder.h"
#include "../src/parser/CrackedListParser.h"

using namespace wifitools;

/// password.txt 5 字段清单格式 解析/序列化/$HEX 解码测试
class TestCrackedListParser : public QObject {
    Q_OBJECT

private:
    /// 辅助：按字段构造一条 hc22000 记录（mic 或 pmkid 只影响 hashField 取值）
    static Hc22000Record makeRec(int type, std::string micOrPmkid,
                                 std::string macAp, std::string macClient,
                                 std::string essidHex) {
        Hc22000Record rec;
        rec.type = type;
        if (type == 1)
            rec.pmkid = std::move(micOrPmkid);
        else
            rec.mic = std::move(micOrPmkid);
        rec.macAp = std::move(macAp);
        rec.macClient = std::move(macClient);
        rec.essidHex = std::move(essidHex);
        return rec;
    }

private slots:
    void testParsePlain() {
        const auto e = CrackedListParser::parse(
            "f739220610c270239273bf8f4dc41180:3c6801ccf294:0a09c1a85be3:MIFI-F294:1234567890");
        QVERIFY(e.has_value());
        QCOMPARE(e->hashField, std::string("f739220610c270239273bf8f4dc41180"));
        QCOMPARE(e->macAp, std::string("3c6801ccf294"));
        QCOMPARE(e->macClient, std::string("0a09c1a85be3"));
        QCOMPARE(e->essidRaw, std::string("MIFI-F294"));
        QCOMPARE(e->password, std::string("1234567890"));
        QCOMPARE(CrackedListParser::essidText(*e), std::string("MIFI-F294"));
    }

    void testParseHexEssid() {
        // 非 ASCII（中文/GBK 原始字节）→ $HEX 包裹
        const auto e = CrackedListParser::parse(
            "aa" + std::string(30, '0') + ":001122334455:aabbccddeeff:"
            "$HEX[d5e9bfcdbec6b5ea5f3547]:pass123");
        QVERIFY(e.has_value());
        QCOMPARE(e->essidRaw, std::string("$HEX[d5e9bfcdbec6b5ea5f3547]"));
        // $HEX 内 hex 经 EssidDecoder 解码为可打印文本（GBK → UTF-8 互转）
        const auto text = CrackedListParser::essidText(*e);
        QVERIFY(text.size() >= 6); // 解码回中文/ASCII 组合，不再含 '?' 或原样 $HEX
        QVERIFY(text.find("$HEX[") == std::string::npos);
    }

    void testParseRejects() {
        // 字段不足（hc22000 行 / potfile 行）
        QVERIFY(!CrackedListParser::parse("WPA*02*aa*001122334455*aabbccddeeff*48656c6c6f*000000*00*000000*01").has_value());
        QVERIFY(!CrackedListParser::parse("aabbccddeeff00112233445566778899aabbccddeeff00112233445566778899*48656c6c6f:password").has_value());
        // MAC 非 12 位 hex
        QVERIFY(!CrackedListParser::parse("aa*00112233445g:aabbccddeeff:Hello:pass").has_value());
        // 空行 / 仅一个冒号
        QVERIFY(!CrackedListParser::parse("").has_value());
        QVERIFY(!CrackedListParser::parse("onlyone:colon").has_value());
    }

    void testPasswordContainingColon() {
        // 密码含 ':'：第 4 个冒号后的整段都是密码，不截断不拒绝
        const auto e = CrackedListParser::parse(
            "aa:001122334455:aabbccddeeff:Hello:pass:with:colons");
        QVERIFY(e.has_value());
        QCOMPARE(e->essidRaw, std::string("Hello"));
        QCOMPARE(e->password, std::string("pass:with:colons"));
        QCOMPARE(e->macAp, std::string("001122334455"));
        // 序列化往返：密码原样回来
        const auto back = CrackedListParser::parse(CrackedListParser::serialize(*e));
        QVERIFY(back.has_value());
        QCOMPARE(back->password, std::string("pass:with:colons"));
        QCOMPARE(back->essidRaw, std::string("Hello"));
    }

    void testEssidContainingColon() {
        // SSID 含 ':'（IEEE 802.11 合法，0x3A 属可打印范围）→ 必须 $HEX 转义，
        // 否则与字段分隔符冲突导致解析错位。两个字节 "ab:cd"
        const auto e = CrackedListParser::fromHcRecord(
            makeRec(2, "aa" + std::string(30, '0'), "3c6801ccf294",
                    "aabbccddeeff", "61623a6364"),
            "pw123");
        QCOMPARE(e.essidRaw, std::string("$HEX[61623a6364]"));
        // 解析回来：essidText 还原含 ':' 的原始名字
        const auto back = CrackedListParser::parse(CrackedListParser::serialize(e));
        QVERIFY(back.has_value());
        QCOMPARE(CrackedListParser::essidText(*back), std::string("ab:cd"));
        QCOMPARE(back->password, std::string("pw123"));
        // 复合键 = MAC + \x1F + 解码文本（解码后含 ':' 无妨，分隔符是 \x1F 不是 ':'）
        QVERIFY(CrackedListParser::apKey(*back).find('\x1F') != std::string::npos);
    }

    void testEssidLookingLikeHexShell() {
        // ESSID 文本恰好形如 "$HEX[xxx]" → 强制再包一层 $HEX，避免 essidText 误解码
        const auto e = CrackedListParser::fromHcRecord(
            makeRec(1, "bb" + std::string(30, '0'), "001122334455",
                    "aabbccddeeff", "244845585b68656c6c6f5d"), // "$HEX[hello]"
            "p");
        QCOMPARE(e.essidRaw, std::string("$HEX[244845585b68656c6c6f5d]"));
        const auto back = CrackedListParser::parse(CrackedListParser::serialize(e));
        QVERIFY(back.has_value());
        QCOMPARE(CrackedListParser::essidText(*back), std::string("$HEX[hello]"));
    }

    void testSerializeRoundtrip() {
        CrackedEntry e;
        e.hashField = "f739220610c270239273bf8f4dc41180";
        e.macAp = "3c6801ccf294";
        e.macClient = "0a09c1a85be3";
        e.essidRaw = "MIFI-F294";
        e.password = "1234567890";
        const auto line = CrackedListParser::serialize(e);
        const auto back = CrackedListParser::parse(line);
        QVERIFY(back.has_value());
        QCOMPARE(back->hashField, e.hashField);
        QCOMPARE(back->macAp, e.macAp);
        QCOMPARE(back->macClient, e.macClient);
        QCOMPARE(back->essidRaw, e.essidRaw);
        QCOMPARE(back->password, e.password);
    }

    void testFromHcRecordPrintable() {
        // type 02 EAPOL："Hello"（可打印）→ 文本 ESSID；field1 = mic
        Hc22000Record rec;
        rec.type = 2;
        rec.mic = "f739220610c270239273bf8f4dc41180";
        rec.macAp = "3C:68:01:CC:F2:94";
        rec.macClient = "0a09c1a85be3";
        rec.essidHex = "48656c6c6f";
        const auto e = CrackedListParser::fromHcRecord(rec, "password123");
        QCOMPARE(e.hashField, rec.mic);
        QCOMPARE(e.macAp, std::string("3c6801ccf294")); // 小写无分隔
        QCOMPARE(e.essidRaw, std::string("Hello"));
        QCOMPARE(e.password, std::string("password123"));
    }

    void testFromHcRecordNonPrintable() {
        // 中文 ESSID（GBK 字节）→ $HEX 包裹
        Hc22000Record rec;
        rec.type = 1;
        rec.pmkid = "aa" + std::string(30, '0');
        rec.macAp = "001122334455";
        rec.macClient = "aabbccddeeff";
        rec.essidHex = "d5e9bfcdbec6b5ea5f3547"; // GBK 非 ASCII 字节
        const auto e = CrackedListParser::fromHcRecord(rec, "pwd");
        QCOMPARE(e.hashField, rec.pmkid);
        QCOMPARE(e.essidRaw, std::string("$HEX[d5e9bfcdbec6b5ea5f3547]"));
        // apKey 与从 hc22000 记录算出的复合键一致（两边去重键统一）
        const auto keyRec = RanApExcluder::apKey(rec);
        const auto keyEntry = CrackedListParser::apKey(e);
        QCOMPARE(keyEntry, keyRec);
    }

    void testApKeyMatchesRanApExcluder() {
        Hc22000Record rec;
        rec.type = 2;
        rec.mic = "ff" + std::string(30, '0');
        rec.macAp = "00:11:22:33:44:55";
        rec.macClient = "aabbccddeeff";
        rec.essidHex = "48656c6c6f"; // Hello
        const auto e = CrackedListParser::fromHcRecord(rec, "pass");
        QCOMPARE(CrackedListParser::apKey(e),
                 RanApExcluder::apKey(rec));
        QCOMPARE(CrackedListParser::apKey(e),
                 std::string("001122334455\x1FHello"));
    }

    void testParseFileSkipsInvalid() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString file = dir.filePath("cracked.txt");
        {
            std::ofstream out(file.toStdString(), std::ios::binary);
            out << "f739220610c270239273bf8f4dc41180:3c6801ccf294:0a09c1a85be3:MIFI-F294:1234567890\n"
                << "garbage line\n"
                << "WPA*02*aa*001122334455*aabbccddeeff*48656c6c6f*000000*00*000000*01\n"
                << "aa:001122334455:aabbccddeeff:Hello:pass2\n";
        }
        const auto entries = CrackedListParser::parseFile(file.toStdString());
        QCOMPARE(entries.size(), size_t(2));
        QCOMPARE(entries[1].password, std::string("pass2"));
    }

    void testParseHcLineCompat() {
        // 旧 9 字段 hc22000 行 → CrackedEntry（无密码，兼容迁移读取）
        const std::string line =
            "WPA*02*aa" + std::string(30, '0') +
            "*001122334455*aabbccddeeff*48656c6c6f*"
            + std::string(64, '0') + "*" + std::string(97, '0') + "*31";
        const auto e = CrackedListParser::parseHcLine(line);
        QVERIFY(e.has_value());
        QCOMPARE(e->macAp, std::string("001122334455"));
        QCOMPARE(e->essidRaw, std::string("Hello"));
        QVERIFY(e->password.empty());
        // WPA 前缀行不能被 5 字段 parse 误认
        QVERIFY(!CrackedListParser::parse(line).has_value());
    }

    void testEssidFieldFromHex() {
        QCOMPARE(CrackedListParser::essidFieldFromHex("48656c6c6f"),
                 std::string("Hello"));
        QCOMPARE(CrackedListParser::essidFieldFromHex("d5e9bfcdbec6b5ea5f3547"),
                 std::string("$HEX[d5e9bfcdbec6b5ea5f3547]"));
        QVERIFY(CrackedListParser::essidFieldFromHex("").empty());
    }
};

QTEST_MAIN(TestCrackedListParser)
#include "test_cracked_list_parser.moc"