#include <QTest>
#include <QTemporaryDir>
#include <fstream>
#include "../src/filter/RanApExcluder.h"

using namespace wifitools;

class TestRanApExcluder : public QObject {
    Q_OBJECT

private:
    Hc22000Record makePmkid(const std::string& macAp,
                            const std::string& essidHex = "48656c6c6f") {
        Hc22000Record rec;
        rec.type = 1;
        rec.macAp = macAp;
        rec.pmkid = "aabbccddeeff00112233445566778899";
        rec.essidHex = essidHex;
        rec.rawLine = "WPA*01*aabbccddeeff00112233445566778899*" + macAp + "*aabbccddeeff*" + essidHex + "*"
                      "0000000000000000000000000000000000000000000000000000000000000000*"
                      "00*00000000000000000000000000000000*00";
        return rec;
    }

    void writeLine(const QString& file, const std::string& line) {
        std::ofstream out(file.toStdString(), std::ios::binary | std::ios::app);
        out << line << '\n';
    }

private slots:
    void testExclude() {
        std::vector<Hc22000Record> records;
        records.push_back(makePmkid("001122334455"));
        records.push_back(makePmkid("66778899aabb"));

        // 排除按复合键 (MAC+ESSID) 匹配
        std::unordered_set<std::string> excludeKeys = {
            RanApExcluder::apKey("001122334455", "Hello")
        };
        auto result = RanApExcluder::exclude(records, excludeKeys);
        QCOMPARE(result.remaining.size(), size_t(1));
        QCOMPARE(result.excludedCount, size_t(1));
        QCOMPARE(result.remaining[0].macAp, std::string("66778899aabb"));
    }

    void testExcludeCaseInsensitive() {
        std::vector<Hc22000Record> records;
        records.push_back(makePmkid("0011223344FF")); // 大写

        // 排除列表用小写（apKey 会将 macAp 转小写后比较），ESSID 相同
        std::unordered_set<std::string> excludeKeys = {
            RanApExcluder::apKey("0011223344ff", "Hello")
        };
        auto result = RanApExcluder::exclude(records, excludeKeys);
        QCOMPARE(result.remaining.size(), size_t(0));
        QCOMPARE(result.excludedCount, size_t(1));
    }

    void testExcludeNone() {
        std::vector<Hc22000Record> records;
        records.push_back(makePmkid("001122334455"));

        std::unordered_set<std::string> excludeKeys;
        auto result = RanApExcluder::exclude(records, excludeKeys);
        QCOMPARE(result.remaining.size(), size_t(1));
        QCOMPARE(result.excludedCount, size_t(0));
    }

    void testSameMacDifferentEssidAreDistinct() {
        std::vector<Hc22000Record> records;
        records.push_back(makePmkid("001122334455", "48656c6c6f"));    // Hello
        records.push_back(makePmkid("001122334455", "4368696e61"));    // China

        // 同 MAC 不同 ESSID：复合键不重叠 → 都不应被排除
        std::unordered_set<std::string> excludeKeys = {
            RanApExcluder::apKey("001122334455", "Hello")
        };
        auto result = RanApExcluder::exclude(records, excludeKeys);
        QCOMPARE(result.excludedCount, size_t(1));
        QCOMPARE(result.remaining.size(), size_t(1));
        QCOMPARE(result.remaining[0].essidText(), std::string("China"));
    }

    void testCollectHistoricApKeysFromFile() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString file = dir.filePath("ran.hc22000");

        writeLine(file, makePmkid("001122334455").rawLine);
        writeLine(file, makePmkid("66778899AABB").rawLine); // 大写→小写收集

        auto keys = RanApExcluder::collectHistoricApKeys(file.toStdString());
        QCOMPARE(keys.size(), size_t(2));
        QVERIFY(keys.count(RanApExcluder::apKey("001122334455", "Hello")) == 1);
        QVERIFY(keys.count(RanApExcluder::apKey("66778899aabb", "Hello")) == 1);
    }

    void testCollectHistoricApKeysMissingFile() {
        auto keys = RanApExcluder::collectHistoricApKeys(
            "C:/nonexistent/ran.hc22000");
        QCOMPARE(keys.size(), size_t(0));
    }

    void testCollectHistoricApKeysUnion() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString a = dir.filePath("a.hc22000");
        const QString b = dir.filePath("b.hc22000");
        writeLine(a, makePmkid("001122334455").rawLine);
        writeLine(b, makePmkid("66778899aabb").rawLine);
        writeLine(b, makePmkid("001122334455").rawLine); // 跨文件重复

        auto keys = RanApExcluder::collectHistoricApKeys(
            { a.toStdString(), b.toStdString() });
        QCOMPARE(keys.size(), size_t(2));
    }

    void testAppendRecordsDedup() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString file = dir.filePath("ran.hc22000");

        std::vector<Hc22000Record> batch1{ makePmkid("001122334455") };
        QCOMPARE(RanApExcluder::appendRecords(file.toStdString(), batch1),
                 size_t(1));
        // 同一 (MAC, ESSID) 重复追加被去重
        QCOMPARE(RanApExcluder::appendRecords(file.toStdString(), batch1),
                 size_t(0));
        // 新 AP 追加
        std::vector<Hc22000Record> batch2{ makePmkid("66778899aabb") };
        QCOMPARE(RanApExcluder::appendRecords(file.toStdString(), batch2),
                 size_t(1));
        // 同 MAC 不同 ESSID → 视为不同 WiFi，允许追加
        std::vector<Hc22000Record> batch3{
            makePmkid("001122334455", "4368696e61") // China
        };
        QCOMPARE(RanApExcluder::appendRecords(file.toStdString(), batch3),
                 size_t(1));

        auto keys = RanApExcluder::collectHistoricApKeys(file.toStdString());
        QCOMPARE(keys.size(), size_t(3));
    }

    void testExcludeByHistory() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString file = dir.filePath("ran.hc22000");

        // 历史文件包含 AP 001122334455 (Hello)
        writeLine(file, makePmkid("001122334455").rawLine);

        std::vector<Hc22000Record> records;
        records.push_back(makePmkid("001122334455"));
        records.push_back(makePmkid("66778899aabb"));

        auto result = RanApExcluder::excludeByHistory(records, file.toStdString());
        QCOMPARE(result.remaining.size(), size_t(1));
        QCOMPARE(result.excludedCount, size_t(1));
        QCOMPARE(result.remaining[0].macAp, std::string("66778899aabb"));
    }

    void testMatchedApKeysByMacAndEssid() {
        std::vector<Hc22000Record> records;
        records.push_back(makePmkid("001122334455", "48656c6c6f")); // Hello
        records.push_back(makePmkid("001122334455", "4368696e61")); // China

        // 历史只含 (MAC, Hello)：仅 Hello 命中；同 MAC 的 China 不应误判
        std::unordered_set<std::string> history = {
            RanApExcluder::apKey("001122334455", "Hello")
        };
        const auto matched = RanApExcluder::matchedApKeys(records, history);
        QCOMPARE(int(matched.size()), 1);
        QCOMPARE(matched.front(),
                 RanApExcluder::apKey("001122334455", "Hello"));
    }
};

QTEST_MAIN(TestRanApExcluder)
#include "test_ranap_excluder.moc"