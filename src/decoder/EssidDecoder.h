#pragma once
#include <QByteArray>
#include <QString>
#include <QStringDecoder>

#include <string>
#include <string_view>

namespace wifitools {

/// ESSID hex 编码 ↔ UTF-8 文本解码
/// 对应源脚本 extract_essid.ps1 中的 hex → bytes → UTF-8/ASCII 解码。
class EssidDecoder {
public:
    /// hex 字符串 → UTF-8 ESSID
    /// 解码顺序：UTF-8 → 本地代码页（Windows 中文 = GBK/CP936）→ ASCII 兜底（'?'）
    /// 非法输入（长度非偶数、含非 hex 字符）返回空字符串
    static std::string decode(std::string_view hexEssid)
    {
        if (hexEssid.empty())
            return {};

        // hex → bytes
        std::string bytes;
        bytes.reserve(hexEssid.size() / 2);
        for (size_t i = 0; i + 1 < hexEssid.size(); i += 2) {
            const int hi = nibble(hexEssid[i]);
            const int lo = nibble(hexEssid[i + 1]);
            if (hi < 0 || lo < 0)
                return {};
            bytes.push_back(char((hi << 4) | lo));
        }
        if (hexEssid.size() % 2 != 0)
            return {};

        // 尝试 UTF-8 解码
        if (isValidUtf8(bytes))
            return bytes;

        // 回退本地代码页：国产路由器/热点常按 GBK(CP936) 广播中文 SSID，
        // 严格 UTF-8 校验会判非法并退化成 '?'。解码结果统一转回 UTF-8 返回。
        // （仅保证「不再出现 ?」；若宿主本地代码页不是 GBK，可能为乱码但不丢字。）
        {
            QStringDecoder dec(QStringConverter::System);
            const QString local =
                dec.decode(QByteArray(bytes.data(), int(bytes.size())));
            if (!dec.hasError() && !local.contains(QChar(0xFFFD)))
                return local.toUtf8().toStdString();
        }

        // 回退 ASCII：非 ASCII 字节替换为 '?'
        std::string ascii;
        ascii.reserve(bytes.size());
        for (const unsigned char c : bytes) {
            if (c < 0x80)
                ascii.push_back(char(c));
            else
                ascii.push_back('?');
        }
        return ascii;
    }

    /// ESSID → hex 字符串（编码方向）
    static std::string encode(std::string_view essid)
    {
        static constexpr char kHex[] = "0123456789abcdef";
        std::string out;
        out.reserve(essid.size() * 2);
        for (const unsigned char c : essid) {
            out.push_back(kHex[c >> 4]);
            out.push_back(kHex[c & 0xF]);
        }
        return out;
    }

private:
    static int nibble(char c)
    {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }

    /// 严格 UTF-8 校验（RFC 3629）
    static bool isValidUtf8(std::string_view s)
    {
        size_t i = 0;
        const size_t n = s.size();
        while (i < n) {
            const unsigned char c = static_cast<unsigned char>(s[i]);
            if (c < 0x80) {
                ++i;
            } else if ((c & 0xE0) == 0xC0) {
                if (i + 1 >= n || (s[i + 1] & 0xC0) != 0x80) return false;
                if (c < 0xC2) return false; // 过长编码
                i += 2;
            } else if ((c & 0xF0) == 0xE0) {
                if (i + 2 >= n) return false;
                const unsigned char c1 = static_cast<unsigned char>(s[i + 1]);
                const unsigned char c2 = static_cast<unsigned char>(s[i + 2]);
                if ((c1 & 0xC0) != 0x80 || (c2 & 0xC0) != 0x80) return false;
                if (c == 0xE0 && c1 < 0xA0) return false; // 过长编码
                if (c == 0xED && c1 >= 0xA0) return false; // 代理区
                i += 3;
            } else if ((c & 0xF8) == 0xF0) {
                if (i + 3 >= n) return false;
                const unsigned char c1 = static_cast<unsigned char>(s[i + 1]);
                const unsigned char c2 = static_cast<unsigned char>(s[i + 2]);
                const unsigned char c3 = static_cast<unsigned char>(s[i + 3]);
                if ((c1 & 0xC0) != 0x80 || (c2 & 0xC0) != 0x80 ||
                    (c3 & 0xC0) != 0x80)
                    return false;
                if (c == 0xF0 && c1 < 0x90) return false; // 过长编码
                if (c > 0xF4) return false;               // 超出 U+10FFFF
                i += 4;
            } else {
                return false;
            }
        }
        return true;
    }
};

} // namespace wifitools