#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace wifitools {

/// WPA/WPA2 密码学原语（纯函数，零业务逻辑）
/// 对应源脚本 Export-CrackedToRanAP.ps1 中的 Get-HmacSha1 / Get-PRF512 /
/// Get-PMKID / Test-EapolMic 函数。
class CryptoUtils {
public:
    using ByteVec = std::vector<uint8_t>;
    using Byte16  = std::array<uint8_t, 16>;
    using Byte20  = std::array<uint8_t, 20>;
    using Byte64  = std::array<uint8_t, 64>;

    /// SHA-1 摘要（20 字节）
    static Byte20 sha1(std::span<const uint8_t> data);

    /// HMAC-SHA1(key, data) → 20 字节
    static Byte20 hmacSha1(std::span<const uint8_t> key,
                           std::span<const uint8_t> data);

    /// PRF-512: 4 轮 HMAC-SHA1 拼接取前 64 字节
    /// PRF-512(PMK, label, data) = HMAC-SHA1(PMK, label||0||data||i) [i=0..3]
    static Byte64 prf512(std::span<const uint8_t> key,
                         std::span<const uint8_t> label,
                         std::span<const uint8_t> data);

    /// PMKID = HMAC-SHA1(PMK, "PMK Name" || MAC_AP || MAC_STA)[0:16]
    static Byte16 calcPmkid(std::span<const uint8_t> pmk,
                            std::span<const uint8_t> macAp,
                            std::span<const uint8_t> macSta);

    /// 用 PMK 计算 PTK（WPA2/AES），返回 64 字节
    /// PTK = PRF-512(PMK, "Pairwise key expansion", MinMax(MAC) + MinMax(Nonce))
    static Byte64 calcPtk(std::span<const uint8_t> pmk,
                          std::span<const uint8_t> macAp,
                          std::span<const uint8_t> macSta,
                          std::span<const uint8_t> nonceAp,
                          std::span<const uint8_t> nonceSta);

    /// 验证 EAPOL MIC：MIC = HMAC-SHA1(PTK[0:16], EAPOL_zeroed_mic)[0:16]
    /// 内部逻辑（与脚本 Test-EapolMic 一致）：
    ///   1. 检查 EAPOL 长度 >= 97 字节
    ///   2. 检查 keyver (EAPOL[5:6] 大端 & 0x3) == 2 (WPA2/AES)
    ///   3. 从 EAPOL[17:48] 提取 NONCE_STA
    ///   4. 计算 PTK = PRF-512(PMK, "Pairwise key expansion", MinMax(MAC)+MinMax(Nonce))
    ///   5. 清零 EAPOL[81:96] (MIC 字段)
    ///   6. 计算 MIC = HMAC-SHA1(PTK[0:16], EAPOL_zeroed)[0:16]，与 mic 比较
    static bool verifyEapolMic(std::span<const uint8_t> pmk,
                               std::span<const uint8_t> mic,
                               std::span<const uint8_t> macAp,
                               std::span<const uint8_t> macSta,
                               std::span<const uint8_t> nonceAp,
                               std::span<const uint8_t> eapol);

    /// hex 字符串 → 字节数组（非法输入返回空）
    static ByteVec hexToBytes(std::string_view hex);

    /// 字节数组 → 小写 hex 字符串
    static std::string bytesToHex(std::span<const uint8_t> bytes);
};

} // namespace wifitools