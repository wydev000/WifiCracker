#pragma once
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace wifitools {

/// potfile 中的一条记录: PMK + ESSID hex + 密码
/// 格式: <PMK>*<ESSID_hex>:<密码>
struct PotfileEntry {
    std::string pmk;        // 64 位 hex (256 bit)
    std::string essidHex;   // ESSID 的 hex 编码（冒号前部分）
    std::string password;   // 破解出的密码（冒号后部分）
};

/// hashcat potfile 解析器
/// 对应源脚本 Export-CrackedToRanAP.ps1 中读取 potfile 并按 ESSID 分组的部分。
class PotfileParser {
public:
    /// 解析 potfile，返回按 ESSID hex 分组的 PMK 列表
    static std::map<std::string, std::vector<std::string>>
    parseByEssid(const std::filesystem::path& potfilePath);

    /// 解析 potfile，返回所有条目
    static std::vector<PotfileEntry> parse(const std::filesystem::path& potfilePath);
};

} // namespace wifitools