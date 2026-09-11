#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace wifitools {

/// hc22000 单条记录
/// 格式: WPA*<type>*<field2>*<macAp>*<macClient>*<essidHex>*<nonce>*<eapol>*<messagePair>
struct Hc22000Record {
    std::string rawLine;            // 原始行文本（保留原样，供 PotfileExporter 输出）
    uint8_t  type        = 0;       // 01=PMKID, 02=EAPOL
    std::string pmkid;              // type 01: PMKID hex
    std::string mic;                // type 02: MIC hex
    std::string macAp;              // AP MAC (hex, 无冒号)
    std::string macClient;          // Client MAC (hex, 无冒号)
    std::string essidHex;           // ESSID 的 hex 编码
    std::string nonce;              // type 02: AP Nonce hex
    std::string eapol;              // type 02: EAPOL hex
    uint32_t    messagePair = 0;    // MESSAGEPAIR 字段（按十六进制解析后存储）
    std::filesystem::path sourceFile; // 来源抓包文件（仅内存标记，不参与序列化）

    /// 从一行文本解析，失败返回 std::nullopt
    /// 注意：MESSAGEPAIR 字段按十六进制解析（与脚本一致）
    static std::optional<Hc22000Record> parse(std::string_view line);

    /// 序列化为 hc22000 行文本（优先返回 rawLine，否则按字段重建）
    std::string serialize() const;

    /// 获取纯 ESSID 文本 (hex → UTF-8)
    std::string essidText() const;
};

} // namespace wifitools