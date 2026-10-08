#pragma once

// 抓包底座共用类型（src/capture 纯 C++，无 Qt 依赖；Qt 侧经 PacketToolRunner 间接使用）。
//
// 约定：包序/行序一律保序（只删/只搬/只拼，不重排），与字典工具"只删不排"硬约定一致。

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace wifitools::capture {

// 抓包容器 / 哈希格式（后缀主规则，大小写不敏感；.cap 即 libpcap 同容器）。
enum class CaptureFormat {
    Unknown = 0,
    Pcap = 1,
    Pcapng = 2,
    Cap = 3,      // 容器与 Pcap 相同，仅后缀不同（矩阵按后缀区分）
    Hc22000 = 4,  // 文本 WPA* 9 段
    Hccapx = 5,   // 二进制定长 393 字节记录拼接
};

// 后缀 → 格式（不含点，大小写不敏感；未知返回 Unknown）。
CaptureFormat formatFromSuffix(const std::string& suffixLower);
CaptureFormat formatFromPath(const std::string& pathUtf8);

// 格式 → 标准后缀（含点，小写）。
std::string suffixFor(CaptureFormat fmt);

// 是否抓包三件套（可进过滤页 / 有帧结构）。
bool isCapture(CaptureFormat fmt);
// 是否哈希（无链路层帧，不可进过滤页）。
bool isHash(CaptureFormat fmt);

/// 原始一包（流式读写共用）。
struct RawPacket {
    std::uint64_t timestampUs = 0; ///< 统一微秒
    std::uint32_t caplen = 0;      ///< 实际保存字节
    std::uint32_t origlen = 0;     ///< 线上字节
    std::uint32_t linktype = 0;    ///< DLT_*（127 = RADIOTAP）
    std::vector<std::uint8_t> data;
    std::optional<int> rssiDbm;    ///< radiotap antenna signal，无则 nullopt
    std::optional<int> freqMhz;    ///< radiotap channel 频率，无则 nullopt
    bool truncated = false;        ///< caplen < origlen（snaplen 截断）
};

/// 读统计（截断/跳过计数供结果表说明列）。
struct PcapStats {
    std::uint64_t packets = 0;
    std::uint64_t withSignal = 0;
    std::uint64_t truncated = 0;
    std::uint64_t skipped = 0; ///< 非 EPB 块 / 不支持 linktype 等跳过计数
    std::uint32_t linktype = 0;
    bool hasRadiotap = false;
};

/// 解析后的 802.11 视图（过滤页包表 / 过滤条件用）。
struct PacketInfo {
    std::string bssid;   ///< "aa:bb:cc:dd:ee:ff" 小写，无则空
    std::string sta;
    std::string frameType; ///< "Beacon"/"Probe Req"/"Probe Resp"/"Auth"/"Assoc"/"EAPOL"/"Data"/"Control"/"Unknown"
    std::optional<int> rssiDbm;
    int freqMhz = 0;     ///< 0 = 未知
    int channel = 0;     ///< 0 = 未知
    std::string essid;   ///< beacon/probe-resp 解析出，无则空
    std::uint64_t timestampUs = 0;
    std::uint32_t len = 0;
    bool handshakeRelated = false; ///< EAPOL / beacon / probe
    bool isEapol = false;
    bool isBeacon = false;
};

/// 频率 → 信道（不出显示频率原文；换算不出返回 0）。
int freqToChannel(int freqMhz);

/// MAC 字节 → "aa:bb:cc:dd:ee:ff" 小写串。
std::string macToString(const std::uint8_t* mac);

} // namespace wifitools::capture
