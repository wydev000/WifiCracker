#pragma once
#include "../model/Hc22000Record.h"
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace wifitools {

/// 单个文件的转换结果
struct ConvertResult {
    std::filesystem::path inputFile;
    bool success = false;
    int exitCode = -1;                    // 工具进程退出码（-1 表示未启动/超时，0 且 records 为空表示无握手包）
    std::string message;                  // 成功/失败信息
    size_t pairsWritten = 0;              // EAPOL pairs 数量
    std::vector<Hc22000Record> records;   // 解析出的握手记录（直接进 WIFI 列表模型）
};

/// 转换进度回调
using ConvertProgressCallback = std::function<void(const ConvertResult&)>;

/// hcxpcapngtool 调用封装（对应源脚本 Convert-And-Merge.ps1 调用部分）
class PcapConverter {
public:
    /// 设置 hcxpcapngtool 可执行文件路径
    static void setToolPath(const std::filesystem::path& toolPath);
    static std::filesystem::path toolPath();

    /// 转换单个 pcap/pcapng/cap 文件为 hc22000 记录
    /// 内部先删除旧输出文件再转换（避免 hcxpcapngtool -o 追加导致重复）
    /// @param output 中间 .hc22000 文件（工作目录/.converted/ 下，合并后清理）
    /// @return 转换结果（含解析出的握手记录）
    static ConvertResult convert(const std::filesystem::path& input,
                                 const std::filesystem::path& output);

    /// 转换单个抓包文件为 hccapx（hcxpcapngtool --hccapx）。
    /// 注意与 convert 的区别：hccapx 是二进制定长记录，**跳过 Hc22000Parser 解析**
    /// （records 为空，pairsWritten 为输出文件大小/393 估算的记录数），
    /// 调用方用二进制口径计数。内部同样先删旧输出（防 --hccapx 追加重复）。
    static ConvertResult convertHccapx(const std::filesystem::path& input,
                                       const std::filesystem::path& output);

    /// 批量转换多个抓包文件
    /// @param inputs    抓包文件列表（来自 HandshakeListModel）
    /// @param outputDir 中间 .hc22000 输出目录（默认 工作目录/.converted/，
    ///                  由 PipelineRunner 创建，合并完成后清理）
    /// @param progress  每完成一个文件回调一次
    static std::vector<ConvertResult>
    convertFiles(const std::vector<std::filesystem::path>& inputs,
                 const std::filesystem::path& outputDir,
                 ConvertProgressCallback progress = nullptr);

    /// 收集目录下的 pcap/pcapng/cap 文件
    static std::vector<std::filesystem::path>
    scanPcapFiles(const std::filesystem::path& dir);
};

} // namespace wifitools