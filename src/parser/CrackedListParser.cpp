#include "CrackedListParser.h"

#include "../decoder/EssidDecoder.h"

#include <array>
#include <cctype>
#include <fstream>

namespace wifitools {

namespace {

/// 小写化字符串
std::string toLower(std::string_view s)
{
    std::string out;
    out.reserve(s.size());
    for (const char c : s)
        out.push_back(char(std::tolower(static_cast<unsigned char>(c))));
    return out;
}

/// 去掉 ':'/'-' 并小写（与 RanApExcluder::normalizeMac 保持一致）
std::string normalizeMac(std::string_view mac)
{
    std::string out;
    out.reserve(mac.size());
    for (const char c : mac) {
        const char lc = char(std::tolower(static_cast<unsigned char>(c)));
        if (lc == ':' || lc == '-')
            continue;
        out.push_back(lc);
    }
    return out;
}

bool isHexDigit(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
           (c >= 'A' && c <= 'F');
}

/// 是否为「12 位 hex」形式的 MAC
bool isMac12Hex(std::string_view s)
{
    if (s.size() != 12)
        return false;
    for (const char c : s)
        if (!isHexDigit(c))
            return false;
    return true;
}

/// hex 字符串 → 字节序列；非法输入返回空
std::string hexToBytes(std::string_view hex)
{
    if (hex.size() % 2 != 0)
        return {};
    std::string bytes;
    bytes.reserve(hex.size() / 2);
    for (size_t i = 0; i + 1 < hex.size(); i += 2) {
        int hi = -1, lo = -1;
        for (int k = 0; k < 2; ++k) {
            const char c = hex[i + size_t(k)];
            int v = -1;
            if (c >= '0' && c <= '9')
                v = c - '0';
            else if (c >= 'a' && c <= 'f')
                v = c - 'a' + 10;
            else if (c >= 'A' && c <= 'F')
                v = c - 'A' + 10;
            (k == 0 ? hi : lo) = v;
        }
        if (hi < 0 || lo < 0)
            return {};
        bytes.push_back(char((hi << 4) | lo));
    }
    return bytes;
}

} // namespace

std::optional<CrackedEntry> CrackedListParser::parse(std::string_view line)
{
    // 至少需要 4 个冒号才能构成 5 段。字段不变量：
    //  field1..4（hash/两个 MAC/ESSID）在序列化时保证不含 ':'（ESSID 带 ':' 一律
    //  写成 $HEX[...]），故第 4 个冒号之后的剩余整段必为密码——密码本身可以含 ':'，
    //  不截断、不拒绝。
    std::array<std::string_view, 4> seps{};
    size_t count = 0;
    size_t prev = 0;
    while (count < 4) {
        const size_t pos = line.find(':', prev);
        if (pos == std::string_view::npos)
            return std::nullopt;
        seps[count++] = std::string_view(line.data() + prev, pos - prev);
        prev = pos + 1;
    }

    CrackedEntry e;
    e.hashField   = std::string(seps[0]);
    e.macAp       = std::string(seps[1]);
    e.macClient   = std::string(seps[2]);
    e.essidRaw    = std::string(seps[3]);
    e.password    = std::string(line.substr(prev)); // 剩余整段（允许含 ':'）

    if (e.hashField.empty())
        return std::nullopt;
    if (!isMac12Hex(e.macAp) || !isMac12Hex(e.macClient))
        return std::nullopt;
    return e;
}

std::vector<CrackedEntry> CrackedListParser::parseFile(
    const std::filesystem::path& path)
{
    std::vector<CrackedEntry> entries;
    std::ifstream in(path, std::ios::binary);
    if (!in)
        return entries;

    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.empty())
            continue;
        if (const auto e = parse(line))
            entries.push_back(std::move(*e));
    }
    return entries;
}

CrackedEntry CrackedListParser::fromHcRecord(const Hc22000Record& rec,
                                             std::string_view password)
{
    CrackedEntry e;
    e.hashField   = rec.type == 1 ? rec.pmkid : rec.mic;
    e.macAp       = normalizeMac(rec.macAp);
    e.macClient   = normalizeMac(rec.macClient);
    e.essidRaw    = essidFieldFromHex(rec.essidHex);
    e.password    = std::string(password);
    return e;
}

std::optional<CrackedEntry> CrackedListParser::parseHcLine(std::string_view line)
{
    const auto rec = Hc22000Record::parse(line);
    if (!rec)
        return std::nullopt;
    return fromHcRecord(*rec, {});
}

std::string CrackedListParser::essidText(const CrackedEntry& entry)
{
    const auto& raw = entry.essidRaw;
    if (raw.size() >= 6 && raw.rfind("$HEX[", 0) == 0 && raw.back() == ']') {
        const std::string_view inner(raw.data() + 5, raw.size() - 6);
        const std::string decoded = EssidDecoder::decode(inner);
        if (!decoded.empty())
            return decoded;
        // 解码为空（$HEX 内非法 hex / 奇数长度）不能当隐藏 ESSID（空）：
        // 回退返回 $HEX 内部原始 hex 文本，避免与空 ESSID 的隐藏 SSID AP
        // 误判成同键而错误去重/误标绿（I2）。仅真正空的 $HEX[] 视为隐藏 ESSID。
        if (!inner.empty())
            return std::string(inner);
        return {};
    }
    return raw;
}

std::string CrackedListParser::apKey(const CrackedEntry& entry)
{
    return normalizeMac(entry.macAp) + std::string(1, '\x1F') +
           essidText(entry);
}

std::string CrackedListParser::serialize(const CrackedEntry& entry)
{
    std::string out;
    out.reserve(entry.hashField.size() + entry.macAp.size() +
                entry.macClient.size() + entry.essidRaw.size() +
                entry.password.size() + 4);
    out += entry.hashField;      out += ':';
    out += entry.macAp;          out += ':';
    out += entry.macClient;      out += ':';
    out += entry.essidRaw;       out += ':';
    out += entry.password;
    return out;
}

std::string CrackedListParser::essidFieldFromHex(std::string_view hexEssid)
{
    if (hexEssid.empty())
        return {};

    const auto bytes = hexToBytes(hexEssid);
    if (bytes.empty())
        return {};

    // 只有「可打印 ASCII 且不含分隔符 ':'、且不误似 $HEX[...] 外壳」的 ESSID
    // 才以纯文本写入（保证 5 字段里第 4 段永不含 ':'，解析不产生歧义）；
    // SSID 带 ':' 的情况合法但少见，其余一律 $HEX[...] 转义。
    bool allSafe = true;
    for (const unsigned char c : bytes) {
        if (c < 0x20 || c > 0x7E || c == ':') {
            allSafe = false;
            break;
        }
    }
    if (allSafe && bytes.size() >= 6 &&
        bytes.rfind("$HEX[", 0) == 0 && bytes.back() == ']')
        allSafe = false; // 真实文本恰好形如 "$HEX[..]" → 强制 $HEX，避免 essidText 误判

    if (allSafe)
        return bytes;
    return "$HEX[" + toLower(hexEssid) + "]";
}

} // namespace wifitools