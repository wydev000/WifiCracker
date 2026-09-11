#pragma once
#include "../model/Hc22000Record.h"
#include <filesystem>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace wifitools {

/// 导出结果统计
struct ExportResult {
    size_t checkedCount  = 0;   // 检查的 hc22000 行数
    size_t matchedCount  = 0;   // 匹配的行数
    size_t uniqueCount   = 0;   // 去重后的唯一行数
    std::vector<std::string> matchedLines;  // 匹配的原始行
    /// 匹配记录及其密码 (rawLine, password)，供 UI 把已破解状态刷进 WIFI 列表
    std::vector<std::pair<std::string, std::string>> matchedPasswords;
};

/// 已破解握手导出（对应源脚本 Export-CrackedToRanAP.ps1）
class PotfileExporter {
public:
    /// 从 potfile 提取 PMK，匹配 hc22000 记录
    /// @param potfilePath  hashcat.potfile 路径
    /// @param hcRecords    要匹配的 hc22000 记录
    /// @return 匹配结果（matchedLines 可直接写入文件）
    static ExportResult match(const std::filesystem::path& potfilePath,
                              std::span<const Hc22000Record> hcRecords);

    /// 匹配并把已破解记录以「已破解清单」5 字段格式合并附加到 cracked.txt
    /// （按 (MAC, ESSID) 复合键去重，文件不存在则新建），返回新增条数。
    static size_t appendCrackedList(const std::filesystem::path& potfilePath,
                                    std::span<const Hc22000Record> hcRecords,
                                    const std::filesystem::path& crackedTxtFile);
};

} // namespace wifitools