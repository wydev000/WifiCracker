#pragma once
#include "../model/Hc22000Record.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace wifitools {

/// 已破解清单 5 字段条目（与 hashcat `-o` password.txt 同行格式一致）
/// 行格式: <field1>:<macAp12hex>:<macClient12hex>:<essid>:<password>
/// - field1 = hc22000 记录的 PMKID/MIC（密码学证据字段，逐字符一致；非 hashcat 行 ID）
/// - essid 单字符可打印 ASCII 且不为 ':' 时写文本，否则 $HEX[<hex>]（镜像 hashcat 惯例）
/// - password 为第 4 个冒号后的整段剩余（密码自身可含 ':'）
struct CrackedEntry {
    std::string hashField;    // field1 = mic/pmkid
    std::string macAp;        // AP MAC (12 hex，无分隔符)
    std::string macClient;    // Client MAC (12 hex，无分隔符)
    std::string essidRaw;     // ESSID 原样（可含 $HEX[...]，也可能为空=隐藏 ESSID）
    std::string password;     // 明文密码
};

/// 已破解清单 5 字段格式解析/序列化（v0.2：cracked.txt 取代 9 字段 cracked.hc22000）
class CrackedListParser {
public:
    /// 解析一行 5 字段格式，失败返回 std::nullopt（冒号不足/MAC 非 12 位 hex）。
    /// 密码取第 4 个冒号后的整段剩余（可含 ':'）；ESSID 由序列化侧保证不含 ':'。
    static std::optional<CrackedEntry> parse(std::string_view line);

    /// 解析整个文件（UTF-8；跳过空行/无效行）
    static std::vector<CrackedEntry> parseFile(const std::filesystem::path& path);

    /// 从一条 hc22000 记录转换（hashField = mic/pmkid；ESSID 按可打印性决定文本或 $HEX）
    static CrackedEntry fromHcRecord(const Hc22000Record& rec,
                                     std::string_view password);

    /// 兼容读取 hc22000 行（9 字段无密码，迁移/旧数据用），失败返回 std::nullopt
    static std::optional<CrackedEntry> parseHcLine(std::string_view line);

    /// 解码 ESSID：$HEX[...] 还原为 UTF-8/GBK 文本，普通文本原样返回
    static std::string essidText(const CrackedEntry& entry);

    /// 去重/过滤复合键（规范化MAC + '\x1F' + essidText），与 RanApExcluder::apKey 一致
    static std::string apKey(const CrackedEntry& entry);

    /// 重新拼 5 字段行（与 hashcat -o 输出逐字节可读回来）
    static std::string serialize(const CrackedEntry& entry);

    /// ESSID hex → 行内 ESSID 字段：可打印 ASCII 且不含 ':'、不误似 $HEX 外壳才算文本，
    /// 否则一律 $HEX[<小写hex>]（$HEX 包裹保证第 4 字段永不含 ':'，解析无歧义）
    static std::string essidFieldFromHex(std::string_view hexEssid);
};

} // namespace wifitools