#include <QTest>
#include "../src/decoder/EssidDecoder.h"

using namespace wifitools;

class TestEssidDecoder : public QObject {
    Q_OBJECT

private slots:
    void testDecodeSimpleAscii() {
        // "Hello" = 48656c6c6f
        QCOMPARE(EssidDecoder::decode("48656c6c6f"), std::string("Hello"));
    }

    void testDecodeEmpty() {
        QCOMPARE(EssidDecoder::decode(""), std::string(""));
    }

    void testDecodeOddLength() {
        // 奇数长度 hex 应返回空
        QCOMPARE(EssidDecoder::decode("486"), std::string(""));
    }

    void testDecodeInvalidHex() {
        // 非 hex 字符应返回空
        QCOMPARE(EssidDecoder::decode("zzzz"), std::string(""));
    }

    void testDecodeChineseUtf8() {
        // "测试" UTF-8: e6b58b e8af95
        std::string result = EssidDecoder::decode("e6b58be8af95");
        QCOMPARE(result, std::string("\xe6\xb5\x8b\xe8\xaf\x95"));
    }

    void testDecodeGbkNoQuestionMark() {
        // 真实抓包产生：国产路由器按 GBK 广播中文 SSID，严格 UTF-8 校验失败。
        // 回退本地代码页解码后不再出现 '?'，且 ASCII 片段原样保留。
        // ChinaNet-二楼-5G = ChinaNet- + b6fe(二) + c2a5(楼) + -5G
        std::string r1 = EssidDecoder::decode("4368696e614e65742db6fec2a52d3547");
        QVERIFY(r1.find('?') == std::string::npos);
        QVERIFY(r1.compare(0, 9, "ChinaNet-") == 0);
        QVERIFY(r1.size() >= 14 && r1.compare(r1.size() - 3, 3, "-5G") == 0);

        // 自客酒店_5G = d5e9(自) bfcd(客) bec6(酒) b5ea(店) _5G
        std::string r2 = EssidDecoder::decode("d5e9bfcdbec6b5ea5f3547");
        QVERIFY(r2.find('?') == std::string::npos);
        QVERIFY(r2.compare(r2.size() - 3, 3, "_5G") == 0);
    }

    void testDecodeGbkChineseExactOnGbk() {
        // 仅当宿主机本地代码页为 GBK（中文 Windows）时才断言精确汉字
        if (QString::fromLocal8Bit("\xb6\xfe") != QString(QChar(0x4E8C)))
            QSKIP("当前系统本地代码页不是 GBK/CP936，跳过汉字精确断言");
        std::string result = EssidDecoder::decode("4368696e614e65742db6fec2a52d3547");
        QCOMPARE(QString::fromUtf8(result.c_str(), result.size()),
                 QStringLiteral("ChinaNet-二楼-5G"));
    }

    void testEncodeSimple() {
        // "Hello" → "48656c6c6f"
        std::string encoded = EssidDecoder::encode("Hello");
        QCOMPARE(encoded, std::string("48656c6c6f"));
    }

    void testEncodeEmpty() {
        QCOMPARE(EssidDecoder::encode(""), std::string(""));
    }

    void testEncodeChineseUtf8() {
        std::string encoded = EssidDecoder::encode("\xe6\xb5\x8b\xe8\xaf\x95");
        QCOMPARE(encoded, std::string("e6b58be8af95"));
    }

    void testRoundtrip() {
        // encode → decode 往返应一致
        std::string original = "MyWiFi_2.4G";
        std::string encoded = EssidDecoder::encode(original);
        std::string decoded = EssidDecoder::decode(encoded);
        QCOMPARE(decoded, original);
    }

    void testRoundtripChinese() {
        std::string original = "\xe6\xb5\x8b\xe8\xaf\x95WiFi";
        std::string encoded = EssidDecoder::encode(original);
        std::string decoded = EssidDecoder::decode(encoded);
        QCOMPARE(decoded, original);
    }
};

QTEST_MAIN(TestEssidDecoder)
#include "test_essid_decoder.moc"
