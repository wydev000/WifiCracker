#include "Hc22000Record.h"

#include "../decoder/EssidDecoder.h"

#include <charconv>
#include <cstdlib>
#include <vector>

namespace wifitools {

namespace {

/// 按 '*' 分割字符串（保留空字段）
std::vector<std::string_view> splitStar(std::string_view line)
{
    std::vector<std::string_view> parts;
    size_t start = 0;
    while (true) {
        const size_t pos = line.find('*', start);
        if (pos == std::string_view::npos) {
            parts.push_back(line.substr(start));
            break;
        }
        parts.push_back(line.substr(start, pos - start));
        start = pos + 1;
    }
    return parts;
}

/// 解析十六进制字符串为 uint32_t（与脚本 [Convert]::ToUInt32($_, 16) 一致）
bool parseHexU32(std::string_view s, uint32_t& out)
{
    if (s.empty())
        return false;
    uint32_t v = 0;
    for (const char c : s) {
        int nibble;
        if (c >= '0' && c <= '9')
            nibble = c - '0';
        else if (c >= 'a' && c <= 'f')
            nibble = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F')
            nibble = c - 'A' + 10;
        else
            return false;
        v = (v << 4) | uint32_t(nibble);
    }
    out = v;
    return true;
}

} // namespace

std::optional<Hc22000Record> Hc22000Record::parse(std::string_view line)
{
    if (line.empty())
        return std::nullopt;

    const auto parts = splitStar(line);
    // 需要至少 9 个字段: WPA*type*field2*macAp*macClient*essid*nonce*eapol*msgPair
    if (parts.size() < 9)
        return std::nullopt;
    if (parts[0] != "WPA")
        return std::nullopt;

    Hc22000Record rec;
    rec.rawLine = std::string(line);

    // type 字段（十六进制，如 01 / 02）
    uint32_t type = 0;
    if (!parseHexU32(parts[1], type))
        return std::nullopt;
    rec.type = uint8_t(type);

    if (rec.type == 1) {
        rec.pmkid = std::string(parts[2]);
    } else if (rec.type == 2) {
        rec.mic = std::string(parts[2]);
    } else {
        return std::nullopt; // 未知类型
    }

    rec.macAp      = std::string(parts[3]);
    rec.macClient  = std::string(parts[4]);
    rec.essidHex   = std::string(parts[5]);
    rec.nonce      = std::string(parts[6]);
    rec.eapol      = std::string(parts[7]);

    // MESSAGEPAIR（末字段）。type 01 = 纯 PMKID 记录，hcxpcapngtool/hashcat 产出的
    // 规范形态就是 WPA*01*<pmkid>*<ap>*<sta>*<essid>*** —— 末三段（nonce/eapol/
    // msgpair）全空（见 hashcat --example-hashes -m 22000）。故此处允许 type 01 的
    // msgpair 为空按 0 处理；否则这种合法行会被整条丢弃，跑包时合并出 0 字节的
    // hc22000，hashcat 直接报 "hashfile is empty or corrupt" 一个都跑不了。
    // type 02（握手）必须带 msgpair。
    if (parts[8].empty()) {
        if (rec.type != 1)
            return std::nullopt;
        rec.messagePair = 0;
    } else if (!parseHexU32(parts[8], rec.messagePair)) {
        return std::nullopt;
    }

    return rec;
}

std::string Hc22000Record::serialize() const
{
    if (!rawLine.empty())
        return rawLine;

    std::string out = "WPA*";
    if (type == 1) {
        out += "01*";
        out += pmkid;
    } else if (type == 2) {
        out += "02*";
        out += mic;
    } else {
        return {};
    }
    out += '*';
    out += macAp;
    out += '*';
    out += macClient;
    out += '*';
    out += essidHex;
    out += '*';
    out += nonce;
    out += '*';
    out += eapol;
    out += '*';

    // MESSAGEPAIR 按十六进制输出（与脚本一致）
    char buf[16];
    const auto [ptr, ec] =
        std::to_chars(buf, buf + sizeof(buf), messagePair, 16);
    if (ec != std::errc())
        return {};
    out.append(buf, ptr);
    return out;
}

std::string Hc22000Record::essidText() const
{
    return EssidDecoder::decode(essidHex);
}

} // namespace wifitools