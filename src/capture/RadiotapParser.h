#pragma once

// radiotap 解析（header-only）：只取 antenna signal dBm + channel 频率。
//
// 输入 = 去掉 pcap 包头后的整包（含 radiotap 头 + 802.11 帧）。
// 约束：radiotap 版本非 0 / 长度越界 / 字段缺失 → 返回空（无信号），不丢整文件。
// 对齐 PLAN §八：越界一律按无信号保留，由调用方计数。

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace wifitools::capture {

struct RadiotapInfo {
    std::optional<int> rssiDbm; ///< antenna signal（dBm，有符号）
    std::optional<int> freqMhz; ///< channel 频率（MHz）
    std::size_t headerLen = 0;  ///< radiotap 头总长（802.11 帧从此偏移开始）
};

/// 解析 radiotap 头。data 为整包，linktype 必须为 DLT_IEEE80211_RADIOTAP(127)。
/// 非 radiotap / 版本非 0 / 越界 → 返回 nullopt（调用方按无信号保留）。
std::optional<RadiotapInfo> parseRadiotap(const std::vector<std::uint8_t>& data);

namespace radiotap_detail {

// present 标志位（仅解析用到的几位，其余按长度表跳过）。
inline constexpr std::uint32_t kFlags = 1u << 1;
inline constexpr std::uint32_t kRate = 1u << 2;
inline constexpr std::uint32_t kChannel = 1u << 3;
inline constexpr std::uint32_t kAntennaSignal = 1u << 5;
inline constexpr std::uint32_t kAntenna = 1u << 11;
inline constexpr std::uint32_t kDbAntennaSignal = 1u << 12;
inline constexpr std::uint32_t kRxFlags = 1u << 14;
inline constexpr std::uint32_t kMcs = 1u << 19;
inline constexpr std::uint32_t kVht = 1u << 21;

/// 各字段 (size, align)：按 radiotap 规范；TSFT/RX_FLAGS 等变长字段取最大对齐保守跳过。
inline bool fieldLayout(std::uint32_t bit, std::size_t& size, std::size_t& align)
{
    switch (bit) {
    case 0: size = 8; align = 8; return true;  // TSFT
    case 1: size = 1; align = 1; return true;   // FLAGS
    case 2: size = 1; align = 1; return true;  // RATE
    case 3: size = 4; align = 2; return true;   // CHANNEL (u16 freq + u16 flags)
    case 4: size = 2; align = 2; return true;   // FHSS
    case 5: size = 1; align = 1; return true;   // ANTENNA_SIGNAL (dBm)
    case 6: size = 1; align = 1; return true;   // ANTENNA_NOISE (dBm)
    case 7: size = 2; align = 2; return true;   // LOCK_QUALITY
    case 8: size = 2; align = 2; return true;   // TX_ATTENUATION
    case 9: size = 2; align = 2; return true;   // TX_ATTENUATION_DB
    case 10: size = 1; align = 1; return true;  // DB_TX_POWER
    case 11: size = 1; align = 1; return true;  // ANTENNA
    case 12: size = 1; align = 1; return true;  // DB_SIGNAL
    case 13: size = 1; align = 1; return true;  // DB_NOISE
    case 14: size = 2; align = 2; return true;  // RX_FLAGS
    case 15: size = 2; align = 2; return true;  // TX_FLAGS
    case 16: size = 2; align = 2; return true;  // DATA_RETRIES
    case 17: size = 3; align = 1; return true;  // XCHANNEL (已废弃，按 7 保守跳过)
    case 18: size = 3; align = 1; return true;  // MSS (废弃，同上)
    case 19: size = 3; align = 1; return true;  // MCS (known+flags+mcs)
    case 20: size = 8; align = 4; return true;  // A-MPDU
    case 21: size = 12; align = 2; return true; // VHT (known+flags+bw+mcs+nss...)
    case 22: size = 8; align = 8; return true;  // TIMESTAMP (u64 + accuracy u16)
    case 23: size = 16; align = 2; return true; // HE (data1/2 + ... 保守)
    case 24: size = 12; align = 2; return true; // HE_MU
    case 25: size = 3; align = 1; return true;  // HE_MU_OTHER_USER
    case 26: size = 1; align = 1; return true;  // ZERO_LENGTH_PS
    case 27: size = 10; align = 2; return true; // L-SIG
    case 28: size = 4; align = 4; return true;  // TLV (动态，保守跳过 4 头)
    case 29: size = 1; align = 1; return true;  // RADIOTAP_NAMESPACE
    case 30: size = 1; align = 1; return true;  // VENDOR_NAMESPACE (动态，保守跳 3+len)
    default: return false;
    }
}

} // namespace radiotap_detail

inline std::optional<RadiotapInfo> parseRadiotap(const std::vector<std::uint8_t>& data)
{
    constexpr std::size_t kMinHeader = 4;
    if (data.size() < kMinHeader)
        return std::nullopt;
    // 版本非 0 → 不认识，按无信号处理（不丢包）。
    if (data[0] != 0)
        return std::nullopt;
    const std::size_t totalLen = static_cast<std::size_t>(data[2])
        | (static_cast<std::size_t>(data[3]) << 8);
    if (totalLen < kMinHeader || totalLen > data.size())
        return std::nullopt;

    // present 字链：bit31 置位表示还有下一个 u32。
    std::size_t off = 4;
    std::uint64_t presentBits[3] = {0, 0, 0};
    int words = 0;
    for (; words < 3; ++words) {
        if (off + 4 > totalLen || off + 4 > data.size())
            return std::nullopt;
        const std::uint32_t w = static_cast<std::uint32_t>(data[off])
            | (static_cast<std::uint32_t>(data[off + 1]) << 8)
            | (static_cast<std::uint32_t>(data[off + 2]) << 16)
            | (static_cast<std::uint32_t>(data[off + 3]) << 24);
        presentBits[words] = w;
        off += 4;
        if ((w & 0x80000000u) == 0)
            break;
        // bit31 本身是扩展标志，不对应字段（fieldLayout(31) 会失败，跳过即可）。
        presentBits[words] &= ~0x80000000ull;
    }
    if (words == 3)
        return std::nullopt; // present 链过长，不认识

    RadiotapInfo info;
    info.headerLen = totalLen;
    std::size_t pos = off;

    const auto alignUp = [](std::size_t p, std::size_t a) {
        return (p + a - 1) & ~(a - 1);
    };

    for (int wi = 0; wi <= words; ++wi) {
        for (int bit = 0; bit < 31; ++bit) {
            if ((presentBits[wi] & (1ull << bit)) == 0)
                continue;
            const int globalBit = wi * 32 + bit;
            std::size_t fsize = 0, falign = 1;
            if (!radiotap_detail::fieldLayout(static_cast<std::uint32_t>(globalBit), fsize, falign)) {
                // 不认识的字段：无法定长跳过 → 保守按无信号返回（头长仍可信）。
                return info.headerLen <= data.size() ? std::optional<RadiotapInfo>(info) : std::nullopt;
            }
            // 注意：对齐基准是 radiotap 头起始（data[0]），不是 pos。
            pos = alignUp(pos, falign);
            if (pos + fsize > totalLen || pos + fsize > data.size())
                return std::nullopt;
            const std::uint32_t b = static_cast<std::uint32_t>(globalBit);
            if (b == 5) { // ANTENNA_SIGNAL：有符号 dBm
                info.rssiDbm = static_cast<int>(static_cast<std::int8_t>(data[pos]));
            } else if (b == 3) { // CHANNEL：前 u16 = 频率
                info.freqMhz = static_cast<int>(data[pos])
                    | (static_cast<int>(data[pos + 1]) << 8);
            }
            pos += fsize;
        }
    }
    return info;
}

} // namespace wifitools::capture
