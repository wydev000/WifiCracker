#include <QTest>
#include "../src/quality/HandshakeQuality.h"

using namespace wifitools;

class TestQuality : public QObject {
    Q_OBJECT

private:
    Hc22000Record makePmkid(uint8_t msgPair = 0) {
        Hc22000Record rec;
        rec.type = 1; // PMKID
        rec.messagePair = msgPair;
        rec.macAp = "001122334455";
        return rec;
    }

    Hc22000Record makeEapol(uint32_t messagePair) {
        Hc22000Record rec;
        rec.type = 2; // EAPOL
        rec.messagePair = messagePair;
        rec.macAp = "001122334455";
        rec.eapol = std::string(120, '0'); // 假 EAPOL
        return rec;
    }

private slots:
    void testPmkidScore() {
        auto q = HandshakeQuality::score(makePmkid(0));
        QVERIFY(q.valid);
        QVERIFY(q.isPmkid);
        QCOMPARE(q.score, 50);
    }

    void testEapolValidMsgPair1() {
        auto q = HandshakeQuality::score(makeEapol(1));
        QVERIFY(q.valid);
        QCOMPARE(q.score, 30);
    }

    void testEapolValidMsgPair2() {
        auto q = HandshakeQuality::score(makeEapol(2));
        QVERIFY(q.valid);
        QCOMPARE(q.score, 30);
    }

    void testEapolValidMsgPair5() {
        auto q = HandshakeQuality::score(makeEapol(5));
        QVERIFY(q.valid);
        QCOMPARE(q.score, 30);
    }

    void testEapolChallengeMsgPair0() {
        auto q = HandshakeQuality::score(makeEapol(0));
        QVERIFY(q.valid);
        QCOMPARE(q.score, 0);
    }

    void testEapolInvalidMsgPair3() {
        auto q = HandshakeQuality::score(makeEapol(3));
        QVERIFY(!q.valid);
        QCOMPARE(q.score, -1);
    }

    void testEapolInvalidMsgPair4() {
        auto q = HandshakeQuality::score(makeEapol(4));
        QVERIFY(!q.valid);
        QCOMPARE(q.score, -1);
    }

    void testBit5Deduction() {
        // bit5 (0x20) → hasLeRouter → 扣 10 分
        auto q = HandshakeQuality::score(makeEapol(1 | 0x20));
        QVERIFY(q.valid);
        QVERIFY(q.hasLeRouter);
        QCOMPARE(q.score, 20); // 30 - 10
    }

    void testBit6Deduction() {
        // bit6 (0x40) → hasBeRouter → 扣 10 分
        auto q = HandshakeQuality::score(makeEapol(2 | 0x40));
        QVERIFY(q.valid);
        QVERIFY(q.hasBeRouter);
        QCOMPARE(q.score, 20); // 30 - 10
    }

    void testBit7Deduction() {
        // bit7 (0x80) → hasReplayIssue → 扣 10 分
        auto q = HandshakeQuality::score(makeEapol(5 | 0x80));
        QVERIFY(q.valid);
        QVERIFY(q.hasReplayIssue);
        QCOMPARE(q.score, 20); // 30 - 10
    }

    void testAllBitsDeduction() {
        // bit5+6+7 同时设置 → 扣 30 分
        auto q = HandshakeQuality::score(makeEapol(1 | 0x20 | 0x40 | 0x80));
        QVERIFY(q.valid);
        QCOMPARE(q.score, 0); // 30 - 30
    }

    void testScoreOnly() {
        QCOMPARE(HandshakeQuality::scoreOnly(makePmkid()), 50);
        QCOMPARE(HandshakeQuality::scoreOnly(makeEapol(1)), 30);
        QCOMPARE(HandshakeQuality::scoreOnly(makeEapol(3)), -1);
    }

    void testUnknownType() {
        Hc22000Record rec;
        rec.type = 99;
        auto q = HandshakeQuality::score(rec);
        QVERIFY(!q.valid);
        QCOMPARE(q.score, -1);
    }
};

QTEST_MAIN(TestQuality)
#include "test_quality.moc"
