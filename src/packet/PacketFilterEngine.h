#pragma once

// 包过滤引擎：按 BSSID 白名单 / ESSID 关键字 / 最小信号 dBm / 只留握手相关帧 /
// 时间窗口筛包；全关 = 原样拷贝。与 DictFilter 四条件同构（全部可关）。
//
// 单遍流式 O(1) 内存，包序不变（只删不排）。ESSID 映射（BSSID→ESSID）在 run 内
// 第一遍建（beacon/probe-resp），第二遍按映射判定（两遍同文件流式，不驻留全包）。
// inspect（包表预览）只解析前 N 包，全量只在 run 时流式过。

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include <QString>

#include "../capture/CaptureTypes.h"
#include "PacketConvertEngine.h"

namespace wifitools::packet {

/// 过滤选项（全部可关，全关 = 原样拷贝）。
struct PacketFilterOptions {
    std::vector<std::string> inputs; ///< UTF-8 路径串（只收抓包三件套）
    std::filesystem::path outputDir;
    std::vector<std::string> bssids; ///< BSSID 白名单（空=不过滤；大小写/冒号不敏感）
    QString essidKey;                ///< ESSID 关键字（空=不过滤；大小写敏感子串）
    std::optional<int> minDbm;       ///< 最小信号 dBm（空=不过滤；只丢"有信号且弱于阈值"的包）
    QString frameType;               ///< 帧类型过滤（空=不过滤；如 Beacon, EAPOL 等）
    QString channelFilter;           ///< 信道过滤（空=不过滤；逗号/空格分隔，如 1, 6, 11）
    bool handshakeOnly = false;      ///< 只留握手相关帧（EAPOL + beacon/probe，默认关）
    bool timeWindow = false;         ///< 时间窗口开关（默认关）
    std::uint64_t timeBeginUs = 0;   ///< 窗口起点（含）
    std::uint64_t timeEndUs = 0;     ///< 窗口终点（含）
};

/// inspect 单包行（包表模型直接承载）。
struct PacketRow {
    std::uint64_t index = 0;
    QString bssid;
    QString sta;
    QString frameType;
    QString essid;              ///< 解析出的 SSID / 网络名称
    std::optional<int> rssiDbm; ///< 无信号 = nullopt（QML 显示 —）
    int channel = 0;
    int freqMhz = 0;
    std::uint64_t timestampUs = 0;
    std::uint32_t len = 0;
};

struct PacketInspectResult {
    bool ok = false;
    QString error;
    std::vector<PacketRow> rows; ///< 最多 previewLimit 行
    std::uint64_t totalPackets = 0; ///< 文件总包数（预览截断提示条 "共 M 包" 用）
    std::uint64_t withSignal = 0;
    std::optional<int> strongestDbm;
    std::optional<int> weakestDbm;
    QString strongestBssid;
    bool truncated = false; ///< rows 被 previewLimit 截断
};

struct PacketFilterEstimate {
    std::uint64_t estimatedPackets = 0;
    std::uint64_t estimatedKept = 0;
    double passRate = 1.0;
};

struct PacketFilterReport {
    bool ok = false;
    QString error;
    std::uint64_t totalPackets = 0;
    std::uint64_t keptPackets = 0;
    std::uint64_t removedPackets = 0;
    std::uint64_t unknownEssidKept = 0; ///< 建不出 ESSID 映射、默认保留的包数
    std::uint64_t noSignalKept = 0;     ///< 无信号包因阈值保留的包数
    std::vector<PacketFileResult> results;
    std::vector<QString> warnings;
    bool cancelled = false;
};

class PacketFilterEngine {
public:
    /// 入口校验：空输入 / 非抓包输入（哈希提示"请用转换页"）/ 输出目录空 /
    /// 时间窗口起止颠倒。返回空串表示通过。
    static QString validate(const PacketFilterOptions& opts);

    /// 预览当前文件前 N 包（N=previewLimit；0=全量）。只读不写。
    static PacketInspectResult inspect(const std::string& inputUtf8,
                                       std::size_t previewLimit = 5000);

    static PacketFilterEstimate estimate(const PacketFilterOptions& opts,
                                         std::size_t samplePacketsPerFile = 2000,
                                         std::size_t maxSampledFiles = 20);

    static PacketFilterReport run(
        const PacketFilterOptions& opts,
        const std::function<void(int, std::uint64_t, std::uint64_t)>& progress = {},
        const std::function<bool()>& isCancelled = {});

    /// 单包判定（供 run/inspect 共用；essidByBssid 为第一遍建的映射）。
    /// 无信号包遇 minDbm 保留（noSignalKept 由调用方计数）；ESSID 建不出默认保留。
    static bool pass(const capture::PacketInfo& info,
                     const PacketFilterOptions& opts,
                     const std::unordered_map<std::string, std::string>& essidByBssid,
                     bool& noSignalKeptOut,
                     bool& unknownEssidKeptOut);
};

} // namespace wifitools::packet
