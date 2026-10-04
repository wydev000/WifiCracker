#pragma once

#include <string_view>
#include <string>
#include <cstdint>

namespace wifitools {

struct Fingerprint {
    std::uint64_t hi = 0;
    std::uint64_t lo = 0;
    bool operator==(const Fingerprint&) const = default;
    bool operator!=(const Fingerprint&) const = default;
    bool operator<(const Fingerprint& other) const
    {
        if (hi != other.hi)
            return hi < other.hi;
        return lo < other.lo;
    }
};

inline std::uint64_t fnv1a64(std::string_view s, std::uint64_t seed) noexcept
{
    std::uint64_t h = seed;
    for (unsigned char c : s) {
        h ^= static_cast<std::uint64_t>(c);
        h *= 1099511628211ULL; // FNV prime
    }
    // 最终混合：让单比特差异充分扩散，避免短行聚集
    h ^= h >> 29;
    h *= 0xbf58476d1ce4e5b9ULL;
    h ^= h >> 32;
    return h;
}

inline Fingerprint hashLine(std::string_view line) noexcept
{
    Fingerprint fp;
    fp.hi = fnv1a64(line, 1469598103934665603ULL);
    fp.lo = fnv1a64(line, 0x9e3779b97f4a7c15ULL);
    // {0,0} 是 FingerprintSet 的空槽标记，永远避开它
    if (fp.hi == 0 && fp.lo == 0)
        fp.lo = 1;
    return fp;
}

/// 规范化：只动 ASCII（非 ASCII 字节原样保留）
/// @param trimBlank 去首尾 ASCII 空白
/// @param lowerCase ASCII A-Z 转小写
inline std::string normalizeLine(std::string_view line, bool trimBlank, bool lowerCase)
{
    std::size_t begin = 0;
    std::size_t end = line.size();
    if (trimBlank) {
        while (begin < end) {
            const unsigned char c = static_cast<unsigned char>(line[begin]);
            if (c == ' ' || c == '\t' || c == '\v' || c == '\f')
                ++begin;
            else
                break;
        }
        while (end > begin) {
            const unsigned char c = static_cast<unsigned char>(line[end - 1]);
            if (c == ' ' || c == '\t' || c == '\v' || c == '\f')
                --end;
            else
                break;
        }
    }
    std::string out;
    out.reserve(end - begin);
    for (std::size_t i = begin; i < end; ++i) {
        unsigned char c = static_cast<unsigned char>(line[i]);
        if (lowerCase && c >= 'A' && c <= 'Z')
            c = static_cast<unsigned char>(c - 'A' + 'a');
        out.push_back(static_cast<char>(c));
    }
    return out;
}

} // namespace wifitools
