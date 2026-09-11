#include <QTest>
#include <QFileInfo>
#include <QTemporaryDir>
#include <fstream>
#include "../src/export/PotfileExporter.h"
#include "../src/crypto/CryptoUtils.h"
#include "../src/parser/CrackedListParser.h"

using namespace wifitools;

class TestPotfileExporter : public QObject {
    Q_OBJECT

private:
    // 辅助：hex string → byte vector
    static std::vector<uint8_t> hexToBytes(std::string_view hex) {
        std::vector<uint8_t> v;
        v.reserve(hex.size() / 2);
        for (size_t i = 0; i + 1 < hex.size(); i += 2) {
            auto h = hex[i], l = hex[i + 1];
            auto nibble = [](char c) -> int {
                if (c >= '0' && c <= '9') return c - '0';
                if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                return -1;
            };
            int hi = nibble(h), lo = nibble(l);
            if (hi < 0 || lo < 0) return {};
            v.push_back(static_cast<uint8_t>((hi << 4) | lo));
        }
        return v;
    }

    // 辅助：byte array → hex string
    static std::string bytesToHex(std::span<const uint8_t> bytes) {
        static const char hex[] = "0123456789abcdef";
        std::string s;
        s.reserve(bytes.size() * 2);
        for (auto b : bytes) {
            s.push_back(hex[b >> 4]);
            s.push_back(hex[b & 0xf]);
        }
        return s;
    }

    // 构造一条 PMKID 记录，使用真实的 PMKID 计算
    Hc22000Record makePmkidRecord(const std::string& macAp,
                                  const std::string& macSta,
                                  const std::string& pmk,
                                  const std::string& essidHex) {
        auto pmkBytes = hexToBytes(pmk);
        auto macApBytes = hexToBytes(macAp);
        auto macStaBytes = hexToBytes(macSta);

        auto pmkid = CryptoUtils::calcPmkid(pmkBytes, macApBytes, macStaBytes);
        std::string pmkidHex = bytesToHex(pmkid);

        Hc22000Record rec;
        rec.type = 1;
        rec.macAp = macAp;
        rec.macClient = macSta;
        rec.pmkid = pmkidHex;
        rec.essidHex = essidHex;
        rec.rawLine = "WPA*01*" + pmkidHex + "*" + macAp + "*" + macSta + "*" + essidHex + "*"
                      "0000000000000000000000000000000000000000000000000000000000000000*"
                      "00*00000000000000000000000000000000*00";
        return rec;
    }

private slots:
    void testMatch() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        // 64 hex chars = 32 bytes = 256 bit PMK
        std::string pmk = "aabbccddeeff00112233445566778899aabbccddeeff00112233445566778899";
        std::string macAp = "001122334455";
        std::string macSta = "aabbccddeeff";
        std::string essidHex = "48656c6c6f"; // "Hello"

        QString potfilePath = dir.filePath("hashcat.potfile");
        std::ofstream out(potfilePath.toStdString());
        out << pmk << "*" << essidHex << ":password123\n";
        out.close();

        std::vector<Hc22000Record> records;
        records.push_back(makePmkidRecord(macAp, macSta, pmk, essidHex));

        auto result = PotfileExporter::match(potfilePath.toStdString(), records);
        QCOMPARE(result.checkedCount, size_t(1));
        QCOMPARE(result.matchedCount, size_t(1));
        QCOMPARE(result.uniqueCount, size_t(1));
        QCOMPARE(result.matchedLines.size(), size_t(1));
        // 附带密码：UI 靠它把已破解状态刷进 WIFI 列表
        QCOMPARE(result.matchedPasswords.size(), size_t(1));
        QCOMPARE(result.matchedPasswords[0].first, records[0].rawLine);
        QCOMPARE(result.matchedPasswords[0].second, std::string("password123"));
    }

    void testMatchSameEssidMultiAp() {
        // 同一 ESSID 下两个 AP（mac 不同）：potfile 只破解了 AP1，
        // 密码学校验必须只命中 AP1，不得把同 ESSID 的 AP2 误判为已破解
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        std::string pmk1 = "aabbccddeeff00112233445566778899aabbccddeeff00112233445566778899";
        std::string pmk2 = "112233445566778899aabbccddeeff00112233445566778899aabbccddeeff00";
        std::string essidHex = "48656c6c6f"; // "Hello"

        QString potfilePath = dir.filePath("hashcat.potfile");
        std::ofstream out(potfilePath.toStdString());
        out << pmk1 << "*" << essidHex << ":hello123\n";
        out.close();

        std::vector<Hc22000Record> recAp1;
        recAp1.push_back(makePmkidRecord("001122334455", "aabbccddeeff",
                                         pmk1, essidHex));
        std::vector<Hc22000Record> recAp2;
        recAp2.push_back(makePmkidRecord("66778899aabb", "ccddeeff0011",
                                         pmk2, essidHex));

        auto result1 = PotfileExporter::match(potfilePath.toStdString(), recAp1);
        QCOMPARE(result1.matchedCount, size_t(1));
        QCOMPARE(result1.matchedPasswords.size(), size_t(1));
        QCOMPARE(result1.matchedPasswords[0].second, std::string("hello123"));

        auto result2 = PotfileExporter::match(potfilePath.toStdString(), recAp2);
        QCOMPARE(result2.matchedCount, size_t(0));
        QVERIFY(result2.matchedPasswords.empty());
    }

    void testNoMatch() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        QString potfilePath = dir.filePath("hashcat.potfile");
        std::ofstream out(potfilePath.toStdString());
        out.close();

        std::vector<Hc22000Record> records;
        records.push_back(makePmkidRecord("001122334455", "aabbccddeeff",
            "aabbccddeeff00112233445566778899aabbccddeeff00112233445566778899", "48656c6c6f"));

        auto result = PotfileExporter::match(potfilePath.toStdString(), records);
        QCOMPARE(result.checkedCount, size_t(1));
        QCOMPARE(result.matchedCount, size_t(0));
        QCOMPARE(result.matchedLines.size(), size_t(0));
    }

    void testAppendCrackedList() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        std::string pmk = "aabbccddeeff00112233445566778899aabbccddeeff00112233445566778899";
        std::string macAp = "001122334455";
        std::string macSta = "aabbccddeeff";
        std::string essidHex = "48656c6c6f"; // "Hello"

        QString potfilePath = dir.filePath("hashcat.potfile");
        std::ofstream out(potfilePath.toStdString());
        out << pmk << "*" << essidHex << ":password123\n";
        out.close();

        std::vector<Hc22000Record> records;
        records.push_back(makePmkidRecord(macAp, macSta, pmk, essidHex));

        QString crackedFile = dir.filePath("cracked.txt");
        auto n = PotfileExporter::appendCrackedList(potfilePath.toStdString(),
                                                    records,
                                                    crackedFile.toStdString());
        QCOMPARE(n, size_t(1));

        // 内容为 5 字段清单格式：field1=pmkid，带 MAC 与密码
        std::ifstream in(crackedFile.toStdString());
        std::string content((std::istreambuf_iterator<char>(in)),
                            std::istreambuf_iterator<char>());
        const auto entries = CrackedListParser::parseFile(crackedFile.toStdString());
        QCOMPARE(entries.size(), size_t(1));
        QCOMPARE(entries[0].macAp, macAp);
        QCOMPARE(entries[0].password, std::string("password123"));
        QVERIFY(entries[0].hashField == records[0].pmkid);
        // 不含 hc22000 WPA 前缀（不再是 9 字段格式）
        QVERIFY(content.find("WPA*") == std::string::npos);

        // 再次追加 → 同 (MAC, ESSID) 复合键去重不重复
        QCOMPARE(PotfileExporter::appendCrackedList(potfilePath.toStdString(),
                                                    records,
                                                    crackedFile.toStdString()),
                 size_t(0));
        QCOMPARE(CrackedListParser::parseFile(crackedFile.toStdString()).size(),
                 size_t(1));
    }
};

QTEST_MAIN(TestPotfileExporter)
#include "test_potfile_exporter.moc"