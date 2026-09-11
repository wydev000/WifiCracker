#include <QTest>
#include <QTemporaryDir>
#include <fstream>
#include "../src/crypto/CryptoUtils.h"

using namespace wifitools;

class TestCrypto : public QObject {
    Q_OBJECT

private:
    // 辅助：hex string → byte vector
    static CryptoUtils::ByteVec hexToBytes(std::string_view hex) {
        CryptoUtils::ByteVec v;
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

private slots:
    void testSha1() {
        // SHA-1("") = da39a3ee5e6b4b0d3255bfef95601890afd80709
        CryptoUtils::ByteVec empty;
        auto hash = CryptoUtils::sha1(empty);
        QCOMPARE(bytesToHex(hash), std::string("da39a3ee5e6b4b0d3255bfef95601890afd80709"));

        // SHA-1("abc") = a9993e364706816aba3e25717850c26c9cd0d89d
        CryptoUtils::ByteVec abc = {'a', 'b', 'c'};
        auto hash2 = CryptoUtils::sha1(abc);
        QCOMPARE(bytesToHex(hash2), std::string("a9993e364706816aba3e25717850c26c9cd0d89d"));
    }

    void testHmacSha1() {
        // HMAC-SHA1(key="key", data="The quick brown fox") 已知向量
        CryptoUtils::ByteVec key = {'k', 'e', 'y'};
        CryptoUtils::ByteVec data = {'T', 'h', 'e', ' ', 'q', 'u', 'i', 'c', 'k', ' ',
                        'b', 'r', 'o', 'w', 'n', ' ', 'f', 'o', 'x'};
        auto mac = CryptoUtils::hmacSha1(key, data);
        // HMAC-SHA1("key", "The quick brown fox") = 208945f60b2c7ec5803a505c...
        std::string hexMac = bytesToHex(mac);
        QCOMPARE(hexMac.size(), size_t(40)); // 20 bytes = 40 hex chars
        // 基本一致性验证：同一输入应得到同一结果
        auto mac2 = CryptoUtils::hmacSha1(key, data);
        QCOMPARE(mac, mac2);
    }

    void testPrf512() {
        // PRF-512 输出应为 64 字节
        CryptoUtils::ByteVec pmk(32, 0x41); // 32 字节假 PMK
        std::string label = "pairwise key expansion";
        CryptoUtils::ByteVec labelBytes(label.begin(), label.end());
        CryptoUtils::ByteVec data(12, 0x00);

        auto result = CryptoUtils::prf512(pmk, labelBytes, data);
        QCOMPARE(result.size(), size_t(64));

        // 同一输入应得到相同结果
        auto result2 = CryptoUtils::prf512(pmk, labelBytes, data);
        QCOMPARE(result, result2);
    }

    void testCalcPmkid() {
        // PMKID = HMAC-SHA1(PMK, "PMK Name" || MAC_AP || MAC_STA)[0:16]
        CryptoUtils::ByteVec pmk(32, 0x00);
        CryptoUtils::ByteVec macAp = hexToBytes("001122334455");
        CryptoUtils::ByteVec macSta = hexToBytes("aabbccddeeff");

        auto pmkid = CryptoUtils::calcPmkid(pmk, macAp, macSta);
        QCOMPARE(pmkid.size(), size_t(16));

        // 同一输入应得到相同结果
        auto pmkid2 = CryptoUtils::calcPmkid(pmk, macAp, macSta);
        QCOMPARE(pmkid, pmkid2);

        // 不同输入应得到不同结果
        CryptoUtils::ByteVec pmk2(32, 0x01);
        auto pmkid3 = CryptoUtils::calcPmkid(pmk2, macAp, macSta);
        QVERIFY(pmkid != pmkid3);
    }

    void testCalcPtk() {
        CryptoUtils::ByteVec pmk(32, 0x42);
        CryptoUtils::ByteVec macAp = hexToBytes("001122334455");
        CryptoUtils::ByteVec macSta = hexToBytes("aabbccddeeff");
        CryptoUtils::ByteVec nonceAp(32, 0xAA);
        CryptoUtils::ByteVec nonceSta(32, 0xBB);

        auto ptk = CryptoUtils::calcPtk(pmk, macAp, macSta, nonceAp, nonceSta);
        QCOMPARE(ptk.size(), size_t(64));

        // 同一输入应得到相同结果
        auto ptk2 = CryptoUtils::calcPtk(pmk, macAp, macSta, nonceAp, nonceSta);
        QCOMPARE(ptk, ptk2);
    }

    void testVerifyEapolMic() {
        // 测试 EAPOL 验证的基本一致性
        // 构造一个最小 EAPOL 帧 (>= 97 字节)
        std::vector<uint8_t> eapol(120, 0);
        eapol[0] = 0xAA;  // descriptor
        eapol[1] = 0x03;  // type
        // key info at [5:6] → keyver=2 (WPA2/AES): bit mask 0x0002
        eapol[5] = 0x00;
        eapol[6] = 0x02;

        CryptoUtils::ByteVec pmk(32, 0x55);
        CryptoUtils::ByteVec macAp = hexToBytes("001122334455");
        CryptoUtils::ByteVec macSta = hexToBytes("aabbccddeeff");
        CryptoUtils::ByteVec nonceAp(32, 0xAA);

        // 从 EAPOL[17:49] 提取 nonceSta (32 字节，与 verifyEapolMic 的 subspan(17,32) 一致)
        CryptoUtils::ByteVec nonceSta(eapol.begin() + 17, eapol.begin() + 49);

        // 计算 PTK
        auto ptk = CryptoUtils::calcPtk(pmk, macAp, macSta, nonceAp, nonceSta);

        // 清零 MIC 字段 [81:96]
        auto eapolCopy = eapol;
        std::fill(eapolCopy.begin() + 81, eapolCopy.begin() + 96, 0);

        // 计算 MIC
        auto micCalc = CryptoUtils::hmacSha1(
            std::span<const uint8_t>(ptk.data(), 16),
            eapolCopy);
        CryptoUtils::Byte16 mic16;
        std::copy(micCalc.begin(), micCalc.begin() + 16, mic16.begin());

        // 验证应成功
        QVERIFY(CryptoUtils::verifyEapolMic(pmk, mic16, macAp, macSta, nonceAp, eapol));

        // 错误的 MIC 应失败
        mic16[0] ^= 0xFF;
        QVERIFY(!CryptoUtils::verifyEapolMic(pmk, mic16, macAp, macSta, nonceAp, eapol));
    }

    void testVerifyEapolMicTooShort() {
        // EAPOL 长度 < 97 → 应返回 false
        CryptoUtils::ByteVec pmk(32, 0);
        CryptoUtils::ByteVec mic(16, 0);
        CryptoUtils::ByteVec macAp(6, 0), macSta(6, 0), nonceAp(32, 0);
        CryptoUtils::ByteVec eapol(50, 0); // 太短
        QVERIFY(!CryptoUtils::verifyEapolMic(pmk, mic, macAp, macSta, nonceAp, eapol));
    }
};

QTEST_MAIN(TestCrypto)
#include "test_crypto.moc"
