#pragma once

// 抓包转换引擎：抓包三件套互转（自研 PcapReader/PcapWriter）+ 经 hcx* 薄封装的
// 哈希相关转换（抓包→哈希 / 哈希→哈希 / 哈希→抓包）。
//
// 与 DictFilter/DictMerge/DictSplit 同构：validate 返回 QString（空=通过），
// estimate 按前 sampleBytesPerFile 字节抽样（默认 1MiB/最多 20 文件，与字典口径一致），
// run 单遍流式 + 取消。包序/行序一律保序。
// Qt 依赖仅 QString/QVariant（引擎本身不碰 QML，由 PacketToolRunner 间接调用）。

#include "../dict/DictTypes.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <QString>

#include "../capture/CaptureTypes.h"

namespace wifitools::packet {

/// 转换输出目标（UI 五个复选框；输入为空时全禁用，由 QML 按矩阵控制）。
enum class ConvertTarget : int {
    Pcap = 0,
    Pcapng = 1,
    Cap = 2,
    Hc22000 = 3,
    Hccapx = 4,
};

/// 转换选项：inputs 必须全同格式（后缀主规则），outputs 至少选一。
struct PacketConvertOptions {
    std::vector<std::string> inputs; ///< UTF-8 路径串
    std::vector<ConvertTarget> outputs;
    std::filesystem::path outputDir;
};

/// 单个"源 × 输出"的结果行（QML 结果表 {源文件，输出文件，状态，说明}）。
struct PacketFileResult {
    QString sourcePath;
    QString outputPath;
    QString status; ///< "完成"/"失败"/"已取消"/"跳过"
    std::uint64_t total = 0;     ///< 读到包数/哈希行数
    std::uint64_t kept = 0;      ///< 写出包数/哈希行数
    std::uint64_t withSignal = 0; ///< 含 radiotap 信号的包数：抓包互转=输出包信号数；
                                  ///< 抓包→哈希=输入信号包数（输出无 radiotap）；哈希输入恒 0
    QString note;                ///< 说明列（有损/截断/跳过计数，如 "truncated=2 skipped=1"）
};

struct PacketConvertEstimate {
    std::uint64_t fileCount = 0;   ///< 笛卡尔积展开后的输出文件数
    std::uint64_t totalBytes = 0;  ///< 输入字节总数
    std::uint64_t packets = 0;     ///< 抽样估算包数（抓包输入时）
    bool hasLossy = false;         ///< 任一输出有损（运行前汇总标警告色用）
};

struct PacketConvertReport {
    bool ok = false;
    QString error;
    std::vector<PacketFileResult> results;
    std::vector<QString> warnings;
    bool cancelled = false;
};

/// 动态启用矩阵：输入格式 × 输出目标是否允许。
/// 哈希无链路层帧 → pcap/pcapng 恒禁（提示"请用 cap"）；输入为空 caller 不应调到此。
bool convertTargetAllowed(capture::CaptureFormat input, ConvertTarget output);

/// 该输出是否为有损/降级（运行前汇总 + 说明列标警告用）。
bool convertTargetLossy(capture::CaptureFormat input, ConvertTarget output);

/// 有损文案（三处一致：勾选副标题+ToolTip、运行前汇总、日志/结果表说明列）。
/// 以各工具 --help 实测为准（7.1.2），文案见 PLAN §4.2。
QString convertLossyNote(capture::CaptureFormat input, ConvertTarget output);

class PacketConvertEngine {
public:
    /// 入口校验：空输入 / 空输出 / 混合后缀 / 坏魔数（只拦整批混合，单坏文件由 run 逐个记失败）。
    /// 返回空串表示通过。
    static QString validate(const PacketConvertOptions& opts);

    static PacketConvertEstimate estimate(const PacketConvertOptions& opts,
                                          std::size_t sampleBytesPerFile = 1u << 20,
                                          std::size_t maxSampledFiles = 20);

    static PacketConvertReport run(
        const PacketConvertOptions& opts,
        const std::function<void(int, std::uint64_t, std::uint64_t)>& progress = {},
        const std::function<bool()>& isCancelled = {});
};

} // namespace wifitools::packet
