#pragma once
#include "../model/Hc22000Record.h"
#include <filesystem>
#include <optional>
#include <string_view>
#include <vector>

namespace wifitools {

/// hc22000 文件解析器
/// 对应源脚本 Extract-CrackedToRanAP.ps1 和 Exclude-RanAP.ps1 中的逐行读取。
class Hc22000Parser {
public:
    /// 解析单个 hc22000 文件，返回有效记录
    static std::vector<Hc22000Record> parseFile(const std::filesystem::path& file);

    /// 解析目录下所有 *.hc22000 文件（非递归，与脚本一致）
    static std::vector<Hc22000Record> parseDirectory(const std::filesystem::path& dir);

    /// 解析单行文本
    static std::optional<Hc22000Record> parseLine(std::string_view line);
};

} // namespace wifitools