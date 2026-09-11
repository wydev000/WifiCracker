#include <QTest>
#include <QTemporaryDir>
#include <fstream>
#include "../src/parser/Hc22000Parser.h"

using namespace wifitools;

class TestHc22000Parser : public QObject {
    Q_OBJECT

private slots:
    void testParseValidPmkid() {
        // PMKID 格式: WPA*01*... (7个字段)
        std::string line = "WPA*01*a]b3c4d5e6f7a8b9c0d1e2f3a4b5c6d7*"
                           "001122334455*aabbccddeeff*"
                           "48656c6c6f576f726c64*"
                           "0000000000000000000000000000000000000000000000000000000000000000*"
                           "00*00000000000000000000000000000000*00";

        auto rec = Hc22000Parser::parseLine(line);
        QVERIFY(rec.has_value());
        QCOMPARE(rec->type, uint8_t(1));  // PMKID
        QCOMPARE(rec->macAp, std::string("001122334455"));
        QCOMPARE(rec->macClient, std::string("aabbccddeeff"));
    }

    void testParseValidEapol() {
        // EAPOL 格式: WPA*02*... (9个字段)
        std::string line = "WPA*02*01*001122334455*aabbccddeeff*"
                           "48656c6c6f*"
                           "0000000000000000000000000000000000000000000000000000000000000000*"
                           "0100000c43747374200000000000000000000000000000000000000000000000"
                           "0000000000000000000000000000000000000000000000000000000000000000"
                           "0000000000000000000000000000000000000000000000000000000000000000"
                           "0000000000*01";

        auto rec = Hc22000Parser::parseLine(line);
        QVERIFY(rec.has_value());
        QCOMPARE(rec->type, uint8_t(2));  // EAPOL
        QCOMPARE(rec->macAp, std::string("001122334455"));
        QCOMPARE(rec->messagePair, uint32_t(1));
    }

    void testParseInvalidLine() {
        QVERIFY(!Hc22000Parser::parseLine("").has_value());
        QVERIFY(!Hc22000Parser::parseLine("garbage").has_value());
        QVERIFY(!Hc22000Parser::parseLine("WPA*99*data").has_value());
    }

    void testSerialize() {
        std::string line = "WPA*01*a]b3c4d5e6f7a8b9c0d1e2f3a4b5c6d7*"
                           "001122334455*aabbccddeeff*"
                           "48656c6c6f576f726c64*"
                           "0000000000000000000000000000000000000000000000000000000000000000*"
                           "00*00000000000000000000000000000000*00";

        auto rec = Hc22000Parser::parseLine(line);
        QVERIFY(rec.has_value());
        std::string serialized = rec->serialize();
        // 序列化结果应可重新解析
        auto rec2 = Hc22000Parser::parseLine(serialized);
        QVERIFY(rec2.has_value());
        QCOMPARE(rec->type, rec2->type);
        QCOMPARE(rec->macAp, rec2->macAp);
    }

    void testParseFile() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        // 写入测试文件
        QString filePath = dir.filePath("test.hc22000");
        std::ofstream out(filePath.toStdString());
        out << "WPA*01*a]b3c4d5e6f7a8b9c0d1e2f3a4b5c6d7*"
               "001122334455*aabbccddeeff*"
               "48656c6c6f576f726c64*"
               "0000000000000000000000000000000000000000000000000000000000000000*"
               "00*00000000000000000000000000000000*00\n";
        out << "invalid line\n";
        out.close();

        auto records = Hc22000Parser::parseFile(filePath.toStdString());
        QCOMPARE(records.size(), size_t(1));
    }

    void testParseDirectory() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        // 写入两个 .hc22000 文件
        std::ofstream out1((dir.path() + "/a.hc22000").toStdString());
        out1 << "WPA*01*a]b3c4d5e6f7a8b9c0d1e2f3a4b5c6d7*"
                "001122334455*aabbccddeeff*"
                "48656c6c6f576f726c64*"
                "0000000000000000000000000000000000000000000000000000000000000000*"
                "00*00000000000000000000000000000000*00\n";
        out1.close();

        std::ofstream out2((dir.path() + "/b.hc22000").toStdString());
        out2 << "WPA*02*01*001122334455*aabbccddeeff*"
                "48656c6c6f*"
                "0000000000000000000000000000000000000000000000000000000000000000*"
                "0100000c43747374200000000000000000000000000000000000000000000000"
                "0000000000000000000000000000000000000000000000000000000000000000"
                "0000000000000000000000000000000000000000000000000000000000000000"
                "0000000000*01\n";
        out2.close();

        auto records = Hc22000Parser::parseDirectory(dir.path().toStdString());
        QCOMPARE(records.size(), size_t(2));
    }
};

QTEST_MAIN(TestHc22000Parser)
#include "test_hc22000_parser.moc"
