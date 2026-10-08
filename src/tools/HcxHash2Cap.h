#pragma once

// hcxhash2cap 薄封装：哈希 → cap 应急导出（QProcess，不自研哈希编解码）。
//
// 有损：含 EAPOL M3 的记录无法转回；无 radiotap、无真实时序；仅供回灌验证。
// 工具路径注入与追加语义注意事项同 HcxHashTool。

#include <filesystem>
#include <string>

namespace wifitools {

/// hcxhash2cap 单次转换结果（skippedM3 供结果表说明列逐条记 skipped(M3)）。
struct HcxHash2CapResult {
    std::filesystem::path inputFile;
    std::filesystem::path outputFile;
    bool success = false;
    std::string message;
    std::size_t skippedM3 = 0; ///< 含 EAPOL M3、无法转回的记录数
};

class HcxHash2Cap {
public:
    static void setToolPath(const std::filesystem::path& toolPath);
    static std::filesystem::path toolPath();

    /// hc22000 → cap（--pmkid-eapol + -c）。M3 记录逐条跳过，不判整任务失败。
    static HcxHash2CapResult fromHc22000(const std::filesystem::path& input,
                                         const std::filesystem::path& output);
    /// hccapx → cap（--hccapx + -c）。M3 记录逐条跳过，不判整任务失败。
    static HcxHash2CapResult fromHccapx(const std::filesystem::path& input,
                                        const std::filesystem::path& output);
};

} // namespace wifitools
