#pragma once

// 802.11 解析（header-only）：取 BSSID / STA / 帧类型 / ESSID（beacon/probe-resp）。
// EAPOL 仅标记（isEapol），不做 MIC 验证（与 Dot11Parser 职责边界一致）。

#include "CaptureTypes.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace wifitools::capture {

// DLT（pcap linktype）
inline constexpr std::uint32_t kDltNull = 0;
inline constexpr std::uint32_t kDltEn10mb = 1;
inline constexpr std::uint32_t kDltIeee80211 = 105;
inline constexpr std::uint32_t kDltIeee80211Radio = 127;

/// 解析一包 802.11（data = 去 radiotap 头后的 802.11 帧起始）。
/// 非 802.11 linktype / 过短 → type="Unknown"，BSSID 为空。
PacketInfo parseDot11(const std::uint8_t* frame, std::size_t len, std::uint32_t linktype);

namespace dot11_detail {

inline bool isBeaconBody(const std::uint8_t* body, std::size_t len, std::string& essidOut)
{
    // beacon body: 8 timestamp + 2 interval + 2 cap + IEs
    if (len < 12)
        return false;
    std::size_t pos = 12;
    while (pos + 2 <= len) {
        const std::uint8_t id = body[pos];
        const std::uint8_t elen = body[pos + 1];
        if (pos + 2 + elen > len)
            break;
        if (id == 0) { // SSID
            essidOut.assign(reinterpret_cast<const char*>(body + pos + 2), elen);
            return true;
        }
        pos += 2 + elen;
    }
    return false;
}

} // namespace dot11_detail

inline PacketInfo parseDot11(const std::uint8_t* frame, std::size_t len, std::uint32_t linktype)
{
    PacketInfo info;
    info.len = static_cast<std::uint32_t>(len);
    if (linktype != kDltIeee80211 && linktype != kDltIeee80211Radio) {
        info.frameType = "Unknown";
        return info;
    }
    if (len < 24) {
        info.frameType = "Unknown";
        return info;
    }
    const std::uint8_t fc0 = frame[0];
    const std::uint8_t fc1 = frame[1];
    const int type = (fc0 >> 2) & 0x3;
    const int subtype = (fc0 >> 4) & 0xF;
    const bool toDs = (fc1 & 0x01) != 0;
    const bool fromDs = (fc1 & 0x02) != 0;

    const std::uint8_t* addr1 = frame + 4;
    const std::uint8_t* addr2 = frame + 10;
    const std::uint8_t* addr3 = frame + 16;

    if (type == 0) { // 管理帧
        switch (subtype) {
        case 8: info.frameType = "Beacon"; info.isBeacon = true; break;
        case 4: info.frameType = "Probe Req"; break;
        case 5: info.frameType = "Probe Resp"; info.isBeacon = true; break;
        case 11: info.frameType = "Auth"; break;
        case 0: info.frameType = "Assoc Req"; break;
        case 1: info.frameType = "Assoc Resp"; break;
        case 2: info.frameType = "Reassoc Req"; break;
        default: info.frameType = "Mgmt"; break;
        }
        // 管理帧：addr3 = BSSID，addr2 = STA（发送方）
        info.bssid = macToString(addr3);
        info.sta = macToString(addr2);
        info.handshakeRelated = (info.isBeacon || info.frameType == "Probe Req"
                                 || info.frameType == "Probe Resp");
        if (info.isBeacon && len > 24) {
            std::string essid;
            if (dot11_detail::isBeaconBody(frame + 24, len - 24, essid))
                info.essid = essid;
        }
        (void)addr1;
    } else if (type == 1) { // 控制帧
        info.frameType = "Control";
        info.sta = macToString(addr1);
    } else { // 数据帧
        if (toDs && !fromDs) { // STA → AP：addr1=BSSID，addr2=STA
            info.bssid = macToString(addr1);
            info.sta = macToString(addr2);
        } else if (!toDs && fromDs) { // AP → STA：addr2=BSSID，addr1=STA
            info.bssid = macToString(addr2);
            info.sta = macToString(addr1);
        } else if (toDs && fromDs) { // WDS：addr3 兜底
            info.bssid = macToString(addr3);
            info.sta = macToString(addr2);
        } else { // IBSS：addr3 兜底
            info.bssid = macToString(addr3);
            info.sta = macToString(addr2);
        }
        // EAPOL 判定：LLC(8) + type 0x888E（需 len ≥ 24+8，且未被 snaplen 截断）
        if (len >= 32 && frame[24] == 0xAA && frame[25] == 0xAA && frame[26] == 0x03
            && frame[30] == 0x88 && frame[31] == 0x8E) {
            info.frameType = "EAPOL";
            info.isEapol = true;
            info.handshakeRelated = true;
        } else {
            info.frameType = "Data";
        }
    }
    return info;
}

} // namespace wifitools::capture
