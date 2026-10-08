#pragma once

// hcxhashtool 薄封装：hc22000 ↔ hccapx 互转（QProcess，不自研哈希编解码）。
//
// 工具路径由调用方经 setToolPath 注入（对齐 PcapConverter::setToolPath），
// main.cpp 按 AppConfig.hcxTool 同目录推导传入。hcx* 为追加语义，调用前先删旧输出。

#include <filesystem>
#include <string>

namespace wifitools {

/// hcxhashtool 单次转换结果
struct HcxHashConvertResult {
    std::filesystem::path inputFile;
    std::filesystem::path outputFile;
    bool success = false;
    std::string message;
};

class HcxHashTool {
public:
    static void setToolPath(const std::filesystem::path& toolPath);
    static std::filesystem::path toolPath();

    /// hc22000 → hccapx（-i + --hccapx-out）。MESSAGEPAIR 缺失时按最坏值估算（降级）。
    static HcxHashConvertResult toHccapx(const std::filesystem::path& input,
                                         const std::filesystem::path& output);
    /// hccapx → hc22000（--hccapx-in + -o）。部分字段可能丢失（升级/部分有损）。
    static HcxHashConvertResult toHc22000(const std::filesystem::path& input,
                                          const std::filesystem::path& output);
};

} // namespace wifitools
