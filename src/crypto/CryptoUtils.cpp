#include "CryptoUtils.h"

#include <algorithm>
#include <cstring>

namespace wifitools {

namespace {

// ---------------------------------------------------------------------------
// SHA-1 实现（RFC 3174）
// ---------------------------------------------------------------------------
struct Sha1Context {
    uint32_t h[5] = {0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u,
                     0xC3D2E1F0u};
    uint64_t bitCount = 0;
    uint8_t  buffer[64]{};
    size_t   bufferLen = 0;
};

inline uint32_t rotl32(uint32_t v, int n)
{
    return (v << n) | (v >> (32 - n));
}

void sha1ProcessBlock(Sha1Context& ctx, const uint8_t* block)
{
    uint32_t w[80];
    for (int i = 0; i < 16; ++i) {
        w[i] = (uint32_t(block[i * 4]) << 24) |
               (uint32_t(block[i * 4 + 1]) << 16) |
               (uint32_t(block[i * 4 + 2]) << 8) |
               uint32_t(block[i * 4 + 3]);
    }
    for (int i = 16; i < 80; ++i)
        w[i] = rotl32(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);

    uint32_t a = ctx.h[0], b = ctx.h[1], c = ctx.h[2];
    uint32_t d = ctx.h[3], e = ctx.h[4];

    for (int i = 0; i < 80; ++i) {
        uint32_t f, k;
        if (i < 20) {
            f = (b & c) | ((~b) & d);
            k = 0x5A827999u;
        } else if (i < 40) {
            f = b ^ c ^ d;
            k = 0x6ED9EBA1u;
        } else if (i < 60) {
            f = (b & c) | (b & d) | (c & d);
            k = 0x8F1BBCDCu;
        } else {
            f = b ^ c ^ d;
            k = 0xCA62C1D6u;
        }
        const uint32_t tmp = rotl32(a, 5) + f + e + k + w[i];
        e = d;
        d = c;
        c = rotl32(b, 30);
        b = a;
        a = tmp;
    }

    ctx.h[0] += a;
    ctx.h[1] += b;
    ctx.h[2] += c;
    ctx.h[3] += d;
    ctx.h[4] += e;
}

void sha1Update(Sha1Context& ctx, std::span<const uint8_t> data)
{
    ctx.bitCount += uint64_t(data.size()) * 8;
    for (const uint8_t byte : data) {
        ctx.buffer[ctx.bufferLen++] = byte;
        if (ctx.bufferLen == 64) {
            sha1ProcessBlock(ctx, ctx.buffer);
            ctx.bufferLen = 0;
        }
    }
}

CryptoUtils::Byte20 sha1Final(Sha1Context& ctx)
{
    // 填充: 0x80 + 0x00... + 64-bit 位长度（大端）
    const uint64_t bitLen = ctx.bitCount;
    const uint8_t  pad0   = 0x80;
    sha1Update(ctx, std::span<const uint8_t>(&pad0, 1));
    uint8_t zeros[64]{};
    while (ctx.bufferLen != 56)
        sha1Update(ctx, std::span<const uint8_t>(zeros, 1));

    uint8_t lenBytes[8];
    for (int i = 0; i < 8; ++i)
        lenBytes[i] = uint8_t(bitLen >> (56 - i * 8));
    sha1Update(ctx, std::span<const uint8_t>(lenBytes, 8));

    CryptoUtils::Byte20 out;
    for (int i = 0; i < 5; ++i) {
        out[i * 4]     = uint8_t(ctx.h[i] >> 24);
        out[i * 4 + 1] = uint8_t(ctx.h[i] >> 16);
        out[i * 4 + 2] = uint8_t(ctx.h[i] >> 8);
        out[i * 4 + 3] = uint8_t(ctx.h[i]);
    }
    return out;
}

// ---------------------------------------------------------------------------
// 工具函数
// ---------------------------------------------------------------------------
constexpr char kHexDigits[] = "0123456789abcdef";

int hexNibble(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

} // namespace

// ---------------------------------------------------------------------------
// CryptoUtils
// ---------------------------------------------------------------------------
CryptoUtils::Byte20 CryptoUtils::sha1(std::span<const uint8_t> data)
{
    Sha1Context ctx;
    sha1Update(ctx, data);
    return sha1Final(ctx);
}

CryptoUtils::Byte20 CryptoUtils::hmacSha1(std::span<const uint8_t> key,
                                          std::span<const uint8_t> data)
{
    uint8_t k[64]{};
    if (key.size() > 64) {
        const auto digest = sha1(key);
        std::memcpy(k, digest.data(), digest.size());
    } else {
        std::memcpy(k, key.data(), key.size());
    }

    uint8_t ipad[64], opad[64];
    for (int i = 0; i < 64; ++i) {
        ipad[i] = k[i] ^ 0x36;
        opad[i] = k[i] ^ 0x5C;
    }

    Sha1Context inner;
    sha1Update(inner, std::span<const uint8_t>(ipad, 64));
    sha1Update(inner, data);
    const auto innerDigest = sha1Final(inner);

    Sha1Context outer;
    sha1Update(outer, std::span<const uint8_t>(opad, 64));
    sha1Update(outer, innerDigest);
    return sha1Final(outer);
}

CryptoUtils::Byte64 CryptoUtils::prf512(std::span<const uint8_t> key,
                                        std::span<const uint8_t> label,
                                        std::span<const uint8_t> data)
{
    // PRF-512(K, A, B) = HMAC-SHA1(K, A || 0 || B || i) 拼接, i = 0..3
    std::vector<uint8_t> input;
    input.reserve(label.size() + 1 + data.size() + 1);
    input.insert(input.end(), label.begin(), label.end());
    input.push_back(0);
    input.insert(input.end(), data.begin(), data.end());

    Byte64 out;
    for (int i = 0; i < 4; ++i) {
        input.push_back(uint8_t(i));
        const auto digest = hmacSha1(key, input);
        // 4 轮 × 20 字节 = 80 字节，取前 64 字节
        // 最后一轮只拷贝 4 字节（60 + 4 = 64）
        const size_t copyLen = (i == 3) ? 4 : 20;
        std::memcpy(out.data() + i * 20, digest.data(), copyLen);
        input.pop_back();
    }
    return out;
}

CryptoUtils::Byte16 CryptoUtils::calcPmkid(std::span<const uint8_t> pmk,
                                           std::span<const uint8_t> macAp,
                                           std::span<const uint8_t> macSta)
{
    static constexpr uint8_t kPmkName[] = {'P', 'M', 'K', ' ', 'N', 'a',
                                           'm', 'e'};
    std::vector<uint8_t> input;
    input.reserve(8 + 6 + 6);
    input.insert(input.end(), std::begin(kPmkName), std::end(kPmkName));
    input.insert(input.end(), macAp.begin(), macAp.end());
    input.insert(input.end(), macSta.begin(), macSta.end());

    const auto digest = hmacSha1(pmk, input);
    Byte16 out;
    std::memcpy(out.data(), digest.data(), 16);
    return out;
}

CryptoUtils::Byte64 CryptoUtils::calcPtk(std::span<const uint8_t> pmk,
                                         std::span<const uint8_t> macAp,
                                         std::span<const uint8_t> macSta,
                                         std::span<const uint8_t> nonceAp,
                                         std::span<const uint8_t> nonceSta)
{
    static constexpr uint8_t kLabel[] = {'P', 'a', 'i', 'r', 'w', 'i', 's',
                                         'e', ' ', 'k', 'e', 'y', ' ', 'e',
                                         'x', 'p', 'a', 'n', 's', 'i', 'o',
                                         'n'};

    // MinMax(MAC): 按字节序比较，小的在前
    std::array<uint8_t, 12> macs;
    if (std::lexicographical_compare(macAp.begin(), macAp.end(),
                                     macSta.begin(), macSta.end())) {
        std::memcpy(macs.data(), macAp.data(), 6);
        std::memcpy(macs.data() + 6, macSta.data(), 6);
    } else {
        std::memcpy(macs.data(), macSta.data(), 6);
        std::memcpy(macs.data() + 6, macAp.data(), 6);
    }

    // MinMax(Nonce): 按字节序比较，小的在前
    std::array<uint8_t, 64> nonces;
    if (std::lexicographical_compare(nonceAp.begin(), nonceAp.end(),
                                     nonceSta.begin(), nonceSta.end())) {
        std::memcpy(nonces.data(), nonceAp.data(), 32);
        std::memcpy(nonces.data() + 32, nonceSta.data(), 32);
    } else {
        std::memcpy(nonces.data(), nonceSta.data(), 32);
        std::memcpy(nonces.data() + 32, nonceAp.data(), 32);
    }

    std::vector<uint8_t> data;
    data.reserve(12 + 64);
    data.insert(data.end(), macs.begin(), macs.end());
    data.insert(data.end(), nonces.begin(), nonces.end());

    return prf512(pmk, kLabel, data);
}

bool CryptoUtils::verifyEapolMic(std::span<const uint8_t> pmk,
                                 std::span<const uint8_t> mic,
                                 std::span<const uint8_t> macAp,
                                 std::span<const uint8_t> macSta,
                                 std::span<const uint8_t> nonceAp,
                                 std::span<const uint8_t> eapol)
{
    // 1. EAPOL 长度检查（脚本: $eapol.Length -lt 97 返回 false）
    if (eapol.size() < 97)
        return false;

    // 2. keyver 检查: EAPOL[5:6] 大端 & 0x3 == 2 (WPA2/AES)
    const uint16_t keyver =
        (uint16_t(eapol[5]) << 8) | uint16_t(eapol[6]);
    if ((keyver & 0x3) != 2)
        return false;

    // 3. 从 EAPOL[17:48] 提取 NONCE_STA
    const std::span<const uint8_t> nonceSta = eapol.subspan(17, 32);

    // 4. 计算 PTK
    const auto ptk = calcPtk(pmk, macAp, macSta, nonceAp, nonceSta);

    // 5. 清零 EAPOL[81:96] (MIC 字段)
    std::vector<uint8_t> eapolZeroed(eapol.begin(), eapol.end());
    std::fill(eapolZeroed.begin() + 81, eapolZeroed.begin() + 96, 0);

    // 6. 计算 MIC 并比较
    const auto micCalc = hmacSha1(std::span<const uint8_t>(ptk.data(), 16),
                                  eapolZeroed);
    return std::equal(mic.begin(), mic.end(), micCalc.begin(),
                      micCalc.begin() + 16);
}

CryptoUtils::ByteVec CryptoUtils::hexToBytes(std::string_view hex)
{
    if (hex.size() % 2 != 0)
        return {};
    ByteVec out;
    out.reserve(hex.size() / 2);
    for (size_t i = 0; i < hex.size(); i += 2) {
        const int hi = hexNibble(hex[i]);
        const int lo = hexNibble(hex[i + 1]);
        if (hi < 0 || lo < 0)
            return {};
        out.push_back(uint8_t((hi << 4) | lo));
    }
    return out;
}

std::string CryptoUtils::bytesToHex(std::span<const uint8_t> bytes)
{
    std::string out;
    out.reserve(bytes.size() * 2);
    for (const uint8_t b : bytes) {
        out.push_back(kHexDigits[b >> 4]);
        out.push_back(kHexDigits[b & 0xF]);
    }
    return out;
}

} // namespace wifitools