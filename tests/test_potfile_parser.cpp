#include <QTest>
#include <QTemporaryDir>
#include <fstream>
#include "../src/parser/PotfileParser.h"

using namespace wifitools;

class TestPotfileParser : public QObject {
    Q_OBJECT

private slots:
    void testParse() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        QString filePath = dir.filePath("hashcat.potfile");
        std::ofstream out(filePath.toStdString());
        out << "aabbccddeeff00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff00112233445566778899*48656c6c6f:password123\n";
        out << "112233445566778899aabbccddeeff00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff00112233445566778899*576966693a123456:otherpass\n";
        out.close();

        auto entries = PotfileParser::parse(filePath.toStdString());
        QCOMPARE(entries.size(), size_t(2));
        QCOMPARE(entries[0].essidHex, std::string("48656c6c6f"));
        QCOMPARE(entries[0].password, std::string("password123"));
        QCOMPARE(entries[1].essidHex, std::string("576966693a123456"));
    }

    void testParseEmptyFile() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        QString filePath = dir.filePath("empty.potfile");
        std::ofstream out(filePath.toStdString());
        out.close();

        auto entries = PotfileParser::parse(filePath.toStdString());
        QCOMPARE(entries.size(), size_t(0));
    }

    void testParseMissingFile() {
        // 不存在的文件 → 空结果
        auto entries = PotfileParser::parse("C:/nonexistent/xyz.potfile");
        QCOMPARE(entries.size(), size_t(0));
    }

    void testParseByEssid() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        QString filePath = dir.filePath("hashcat.potfile");
        std::ofstream out(filePath.toStdString());
        // 同一 ESSID 两条不同密码
        out << "aabbccddeeff00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff00112233445566778899*48656c6c6f:password123\n";
        out << "112233445566778899aabbccddeeff00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff00112233445566778899*48656c6c6f:password456\n";
        out << "99887766554433221100aabbccddeeff00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff00112233445566778899*576966693a123456:otherpass\n";
        out.close();

        auto byEssid = PotfileParser::parseByEssid(filePath.toStdString());
        QCOMPARE(byEssid.size(), size_t(2));
        QCOMPARE(byEssid["48656c6c6f"].size(), size_t(2));
        QCOMPARE(byEssid["576966693a123456"].size(), size_t(1));
    }
};

QTEST_MAIN(TestPotfileParser)
#include "test_potfile_parser.moc"