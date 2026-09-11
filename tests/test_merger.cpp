#include <QTest>
#include "../src/merger/HashMerger.h"

using namespace wifitools;

class TestMerger : public QObject {
    Q_OBJECT

private:
    Hc22000Record makePmkid(const std::string& macAp, const std::string& pmkid = "aabbccddeeff00112233445566778899",
                            const std::string& essidHex = "48656c6c6f") {
        Hc22000Record rec;
        rec.type = 1;
        rec.macAp = macAp;
        rec.pmkid = pmkid;
        rec.essidHex = essidHex;
        rec.rawLine = "WPA*01*" + pmkid + "*" + macAp + "*aabbccddeeff*" + essidHex + "*"
                      "0000000000000000000000000000000000000000000000000000000000000000*"
                      "00*00000000000000000000000000000000*00";
        return rec;
    }

    Hc22000Record makeEapol(const std::string& macAp, uint32_t msgPair) {
        Hc22000Record rec;
        rec.type = 2;
        rec.macAp = macAp;
        rec.messagePair = msgPair;
        rec.essidHex = "48656c6c6f";
        rec.rawLine = "WPA*02*01*" + macAp + "*aabbccddeeff*48656c6c6f*"
                      "0000000000000000000000000000000000000000000000000000000000000000*"
                      "0100000c43747374200000000000000000000000000000000000000000000000"
                      "0000000000000000000000000000000000000000000000000000000000000000"
                      "0000000000000000000000000000000000000000000000000000000000000000"
                      "0000000000*" + std::to_string(msgPair);
        return rec;
    }

private slots:
    void testMergeDedupe() {
        // 两个相同 AP 的记录 → 去重为 1
        std::vector<Hc22000Record> records;
        records.push_back(makePmkid("001122334455"));
        records.push_back(makePmkid("001122334455"));

        auto result = HashMerger::merge(records);
        QCOMPARE(result.totalInput, size_t(2));
        QCOMPARE(result.records.size(), size_t(1));
        QCOMPARE(result.duplicateCount, size_t(1));
    }

    void testMergeCaseInsensitiveMac() {
        // 大小写不同的 MAC 应视为同一 AP
        std::vector<Hc22000Record> records;
        records.push_back(makePmkid("001122334455"));
        records.push_back(makePmkid("0011223344FF")); // 不同 MAC

        auto result = HashMerger::merge(records);
        QCOMPARE(result.records.size(), size_t(2));

        // 同一 MAC 大小写不同 → 应合并
        std::vector<Hc22000Record> records2;
        records2.push_back(makePmkid("0011223344FF"));
        records2.push_back(makePmkid("0011223344ff")); // 小写
        auto result2 = HashMerger::merge(records2);
        QCOMPARE(result2.records.size(), size_t(1));
    }

    void testMergeKeepBestScore() {
        // 同一 AP：PMKID (50分) 应胜过 EAPOL msgPair=1 (30分)
        std::vector<Hc22000Record> records;
        records.push_back(makeEapol("001122334455", 1)); // 30 分
        records.push_back(makePmkid("001122334455"));    // 50 分

        auto result = HashMerger::merge(records);
        QCOMPARE(result.records.size(), size_t(1));
        QCOMPARE(result.records[0].type, uint8_t(1)); // 保留 PMKID
    }

    void testMergeInvalidSkipped() {
        // 无效记录 (msgPair=3) 应被跳过
        std::vector<Hc22000Record> records;
        records.push_back(makeEapol("001122334455", 3)); // 无效
        records.push_back(makePmkid("001122334455"));

        auto result = HashMerger::merge(records);
        QCOMPARE(result.invalidCount, size_t(1));
        QCOMPARE(result.records.size(), size_t(1));
    }

    void testMergeDifferentAps() {
        // 不同 AP 不应去重
        std::vector<Hc22000Record> records;
        records.push_back(makePmkid("001122334455"));
        records.push_back(makePmkid("66778899aabb"));

        auto result = HashMerger::merge(records);
        QCOMPARE(result.records.size(), size_t(2));
        QCOMPARE(result.duplicateCount, size_t(0));
    }

    void testMergeSameMacDifferentEssid() {
        // 同一 MAC 但名字不同 → 不同 WiFi，合并时都保留
        std::vector<Hc22000Record> records;
        records.push_back(makePmkid("001122334455"));                       // Hello
        records.push_back(makePmkid("001122334455", "aabbccddeeff00112233445566778899",
                                    "4368696e61"));                         // China

        auto result = HashMerger::merge(records);
        QCOMPARE(result.records.size(), size_t(2));
        QCOMPARE(result.duplicateCount, size_t(0));
    }

    void testWriteHc22000() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        std::vector<Hc22000Record> records;
        records.push_back(makePmkid("001122334455"));

        std::filesystem::path out = dir.path().toStdString() + "/out.hc22000";
        HashMerger::writeHc22000(out, records);

        // 读回验证
        auto parsed = Hc22000Parser::parseFile(out);
        QCOMPARE(parsed.size(), size_t(1));
        QCOMPARE(parsed[0].macAp, std::string("001122334455"));
    }

    void testPerFileDedupStats() {
        // 模拟 PipelineRunner 的每文件去重统计：
        // 文件 A 有 5 条记录（3 个唯一 AP），文件 B 有 2 条（1 个唯一 AP）
        std::filesystem::path fileA = L"X:/dir/a.pcap";
        std::filesystem::path fileB = L"X:/dir/b.pcap";

        std::vector<Hc22000Record> records;
        // 文件 A: AP1 出现 2 次（PMKID 50分 + EAPOL 30分），AP2 出现 2 次，AP3 出现 1 次
        auto r1 = makePmkid("001122334455"); r1.sourceFile = fileA;
        auto r2 = makeEapol("001122334455", 1); r2.sourceFile = fileA;
        auto r3 = makePmkid("66778899aabb"); r3.sourceFile = fileA;
        auto r4 = makeEapol("66778899aabb", 2); r4.sourceFile = fileA;
        auto r5 = makePmkid("aabbccddeeff"); r5.sourceFile = fileA;
        // 文件 B: AP4 出现 2 次
        auto r6 = makePmkid("112233445566"); r6.sourceFile = fileB;
        auto r7 = makeEapol("112233445566", 1); r7.sourceFile = fileB;
        records.push_back(r1); records.push_back(r2); records.push_back(r3);
        records.push_back(r4); records.push_back(r5); records.push_back(r6);
        records.push_back(r7);

        auto merged = HashMerger::merge(records);
        QCOMPARE(merged.totalInput, size_t(7));
        QCOMPARE(merged.records.size(), size_t(4)); // 4 个唯一 AP

        // 模拟 PipelineRunner 的统计循环
        auto countFor = [&](const std::filesystem::path& input) {
            size_t total = 0;
            for (const auto& rec : records)
                if (rec.sourceFile == input) ++total;
            size_t kept = 0;
            for (const auto& rec : merged.records)
                if (rec.sourceFile == input) ++kept;
            return std::make_pair(total, kept);
        };

        // 文件 A: total=5, kept=3, dup=2
        auto [totalA, keptA] = countFor(fileA);
        QCOMPARE(totalA, size_t(5));
        QCOMPARE(keptA, size_t(3));
        QCOMPARE(totalA - keptA, size_t(2));

        // 文件 B: total=2, kept=1, dup=1
        auto [totalB, keptB] = countFor(fileB);
        QCOMPARE(totalB, size_t(2));
        QCOMPARE(keptB, size_t(1));
        QCOMPARE(totalB - keptB, size_t(1));
    }

    void testPerFileStatsWithInvalidRecords() {
        // 模拟真实场景：无效记录（msgPair=3）不计入 kept，但计入 total
        std::filesystem::path fileA = L"X:/dir/a.pcap";
        std::vector<Hc22000Record> records;
        auto r1 = makeEapol("001122334455", 3); r1.sourceFile = fileA; // 无效
        auto r2 = makePmkid("001122334455"); r2.sourceFile = fileA;    // 有效
        auto r3 = makePmkid("66778899aabb"); r3.sourceFile = fileA;    // 有效
        records.push_back(r1); records.push_back(r2); records.push_back(r3);

        auto merged = HashMerger::merge(records);
        QCOMPARE(merged.invalidCount, size_t(1));
        QCOMPARE(merged.records.size(), size_t(2));

        size_t total = 0, kept = 0;
        for (const auto& rec : records)
            if (rec.sourceFile == fileA) ++total;
        for (const auto& rec : merged.records)
            if (rec.sourceFile == fileA) ++kept;

        QCOMPARE(total, size_t(3));   // 无效记录计入 total
        QCOMPARE(kept, size_t(2));    // 无效记录不计入 kept
        QCOMPARE(total - kept, size_t(1));
    }
};

QTEST_MAIN(TestMerger)
#include "test_merger.moc"