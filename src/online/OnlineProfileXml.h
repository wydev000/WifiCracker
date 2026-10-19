#pragma once

// 在线猜密码 WLANProfile XML 构建 + 认证类型预检（header-only 纯函数）。
//
// 与 NeTools（xml_builder.py）的刻意差异：
//   1) **预检先于映射**：`classify()` 把认证串归成 Open / Psk / Unsupported，
//      Unsupported（企业级、OWE、WPA-NONE、**空/未知**）由 Runner 直接跳过，一次连接都不发起。
//      NeTools 没有预检：WPA-Enterprise 含 "WPA" 会滑进 WPAPSK、OWE 落进缺省 WPA2PSK，
//      对着这类网络把整本字典跑完，最后给出「没试出来」这个**错误结论**。
//   2) **profile 名与 SSID 解耦**：profile 的 `<name>` 用调用方给的唯一名
//      （WiFiTools-<20 hex>），SSID 只写进 `<SSIDConfig><SSID><name>`。
//      这样 `netsh wlan delete profile name=<唯一名>` 清的是**我们自己的**临时配置，
//      绝不会像旧实现那样（profile 名 = SSID）先删掉用户机器上该 WiFi 的既有配置。
//   3) 64 位十六进制原始密钥用 `keyType=networkKey`，其余用 `passPhrase`
//      （旧实现恒用 passPhrase，PSK 的 64 hex 形态永远连不上）。
//
// 注意：`connect` 时 `netsh wlan connect name=<profile 名> ssid=<真实 SSID>` 两个参数
// **必须分开传**，混用会让 Windows 找不到 profile（见 NetshClient::connectArgs）。

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>

namespace wifitools {

/// 认证类型预检结果（NeTools 无此概念，是新增的改进）。
enum class AuthClass {
    Open,        ///< 开放网络：单次无密码尝试
    Psk,         ///< 预共享密钥：走字典尝试
    Unsupported, ///< 企业级/EAP/OWE/WPA-NONE/空或未知：跳过，不耗 12s
};

class OnlineProfileXml {
public:
    /// 扫描认证串 → netsh profile 认证名。**仅对 classify()==Psk/Open 有意义**。
    static std::string authFromScan(const std::string& authentication)
    {
        const std::string auth = toUpperAscii(authentication);
        // 开放网络没有 WPA token，必须先判 OPEN / 开放，否则会落到缺省 WPA2PSK。
        if (auth.find("OPEN") != std::string::npos
            || authentication.find("开放") != std::string::npos)
            return "open";
        if (auth.find("WPA3") != std::string::npos)
            return "WPA3SAE";
        if (auth.find("WPA2") != std::string::npos)
            return "WPA2PSK";
        if (auth.find("WPA") != std::string::npos)
            return "WPAPSK";
        return "WPA2PSK";
    }

    /// 扫描加密串 → netsh profile 加密名（auth 取映射后的值）。
    static std::string encFromScan(const std::string& encryption, const std::string& auth)
    {
        if (auth == "open")
            return "none";
        const std::string enc = toUpperAscii(encryption);
        if (enc.find("GCMP") != std::string::npos)
            return "GCMP";
        if (enc.find("TKIP") != std::string::npos)
            return "TKIP";
        if (enc.find("CCMP") != std::string::npos)
            return "AES";
        if (enc.find("AES") != std::string::npos)
            return "AES";
        // 中文 netsh 的加密列常见值：CCMP / TKIP / GCMP / 无
        if (containsUtf8(encryption, "\xe6\x97\xa0")) // "无"
            return "none";
        return "AES";
    }

    /// 认证预检（**必须先于 authFromScan 调用**）。
    ///
    /// 采用**白名单**而不是黑名单：只有明确认识的口令型（PSK / SAE）才放行，
    /// 其余一律 Unsupported。这样新增的认证类型（802.1X 变体、未来的 WPA4、厂商私有串）
    /// 默认被拦下，而不是默默当成 WPA2-PSK 盲猜。
    ///
    /// 中文 token 是必须的：zh-CN 的 netsh 输出是 `WPA2-个人` / `WPA2-企业` / `开放式`，
    /// 只认 ASCII 的话「企业」匹配不上，仍然会落回 Psk（P0-5b）。
    static AuthClass classify(const std::string& authentication, const std::string& /*encryption*/)
    {
        const std::string upper = toUpperAscii(authentication);
        const bool hasCn = hasUtf8(authentication);

        // 1) 明确的口令型（放行）。
        //    "WPA2-Personal" / "WPA3-Personal" / "WPA2-PSK" / "WPA3-SAE" /
        //    zh-CN "WPA2-个人" / "WPA3-个人" / "WPA2-预共享密钥"
        if (upper.find("ENTERPRISE") == std::string::npos
            && upper.find("EAP") == std::string::npos
            && upper.find("OWE") == std::string::npos) {
            if (upper.find("PSK") != std::string::npos
                || upper.find("SAE") != std::string::npos
                || upper.find("PERSONAL") != std::string::npos
                || (hasCn && (containsUtf8(authentication, "\xe4\xb8\xaa\xe4\xba\xba") // 个人
                              || containsUtf8(authentication,
                                              "\xe9\xa2\x84\xe5\x85\xb1\xe4\xba\xab") // 预共享
                              )))
                return AuthClass::Psk;
        }

        // 2) 企业级 / EAP / OWE / WPA-NONE（明确不支持）。
        if (upper.find("ENTERPRISE") != std::string::npos
            || upper.find("EAP") != std::string::npos
            || upper.find("OWE") != std::string::npos
            || upper.find("WPA-NONE") != std::string::npos
            || upper.find("WPANONE") != std::string::npos
            || upper.find("802.1X") != std::string::npos
            || upper.find("8021X") != std::string::npos
            || containsUtf8(authentication, "\xe4\xbc\x81\xe4\xb8\x9a") // 企业
            || containsUtf8(authentication,
                            "\xe8\xba\xab\xe4\xbb\xbd\xe9\xaa\x8c\xe8\xaf\x81")) // 身份验证
            return AuthClass::Unsupported;

        // 3) 开放网络（无口令）。"Open" / "开放式" / "开放"
        if (upper.find("OPEN") != std::string::npos
            || containsUtf8(authentication, "\xe5\xbc\x80\xe6\x94\xbe")) // 开放
            return AuthClass::Open;

        // 4) 空串 / 未知串：不猜。空认证通常是 netsh 解析失败或安全信息未读到，
        //    盲猜整本字典只会给出错误结论（P0-5）。
        return AuthClass::Unsupported;
    }

    /// 不可猜原因（给界面/日志用，中文）。
    static std::string unsupportedReason(const std::string& authentication)
    {
        const std::string upper = toUpperAscii(authentication);
        if (authentication.empty())
            return "安全信息未确认";
        if (upper.find("ENTERPRISE") != std::string::npos || upper.find("EAP") != std::string::npos
            || containsUtf8(authentication, "\xe4\xbc\x81\xe4\xb8\x9a")) // 企业
            return "企业级认证";
        if (upper.find("OWE") != std::string::npos)
            return "OWE 增强开放";
        if (upper.find("WPA-NONE") != std::string::npos
            || upper.find("WPANONE") != std::string::npos)
            return "WPA-NONE";
        if (upper.find("802.1X") != std::string::npos || upper.find("8021X") != std::string::npos)
            return "802.1X";
        return "不支持的认证方式";
    }

    /// XML 转义（对齐 html.escape(quote=True)：&amp; &lt; &gt; &quot; &#x27;）。
    static std::string escapeXml(const std::string& s)
    {
        std::string out;
        out.reserve(s.size() + 8);
        for (const char c : s) {
            switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            case '\'': out += "&#x27;"; break;
            default: out += c; break;
            }
        }
        return out;
    }

    /// 构建 WLANProfile XML（结构对齐 XmlBuilder.build，nonBroadcast 恒 false）。
    ///
    /// profileName 是 `<name>`（临时配置名，全局唯一），ssid 是真正要连的网络名。
    static std::string build(const std::string& profileName, const std::string& ssid,
                             const std::optional<std::string>& password,
                             const std::string& authentication, const std::string& encryption)
    {
        const std::string auth = authFromScan(authentication);
        const std::string enc = encFromScan(encryption, auth);
        const std::string ssidXml = escapeXml(ssid);
        const std::string profileXml = escapeXml(profileName);

        std::string security;
        if (auth == "open") {
            security = "\n            <authEncryption>\n"
                       "                <authentication>open</authentication>\n"
                       "                <encryption>none</encryption>\n"
                       "                <useOneX>false</useOneX>\n"
                       "            </authEncryption>";
        } else {
            const std::string keyType =
                isHexKey(password.value_or("")) ? "networkKey" : "passPhrase";
            security = "\n            <authEncryption>\n"
                       "                <authentication>" + auth + "</authentication>\n"
                       "                <encryption>" + enc + "</encryption>\n"
                       "                <useOneX>false</useOneX>\n"
                       "            </authEncryption>\n"
                       "            <sharedKey>\n"
                       "                <keyType>" + keyType + "</keyType>\n"
                       "                <protected>false</protected>\n"
                       "                <keyMaterial>" + escapeXml(password.value_or("")) + "</keyMaterial>\n"
                       "            </sharedKey>";
        }

        return "<?xml version=\"1.0\"?>\n"
               "<WLANProfile xmlns=\"http://www.microsoft.com/networking/WLAN/profile/v1\">\n"
               "    <name>" + profileXml + "</name>\n"
               "    <SSIDConfig>\n"
               "        <SSID>\n"
               "            <name>" + ssidXml + "</name>\n"
               "        </SSID>\n"
               "        <nonBroadcast>false</nonBroadcast>\n"
               "    </SSIDConfig>\n"
               "    <connectionType>ESS</connectionType>\n"
               "    <connectionMode>manual</connectionMode>\n"
               "    <MSM>\n"
               "        <security>" + security + "\n"
               "        </security>\n"
               "    </MSM>\n"
               "</WLANProfile>\n";
    }

    /// 兼容重载：profile 名 = SSID（仅测试/兼容用；生产路径必须传唯一名）。
    static std::string build(const std::string& ssid,
                             const std::optional<std::string>& password,
                             const std::string& authentication, const std::string& encryption)
    {
        return build(ssid, ssid, password, authentication, encryption);
    }

    /// 写 profile 文件（目录不存在则创建；失败返回 false）。
    static bool writeProfile(const std::filesystem::path& dir, const std::string& fileName,
                             const std::string& profileName, const std::string& ssid,
                             const std::optional<std::string>& password,
                             const std::string& authentication, const std::string& encryption)
    {
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        if (ec)
            return false;
        std::ofstream out(dir / fileName, std::ios::binary | std::ios::trunc);
        if (!out.is_open())
            return false;
        out << build(profileName, ssid, password, authentication, encryption);
        out.flush();
        return static_cast<bool>(out);
    }

    /// 兼容重载：profile 名 = SSID（仅测试/兼容用）。
    static bool writeProfile(const std::filesystem::path& dir, const std::string& fileName,
                             const std::string& ssid,
                             const std::optional<std::string>& password,
                             const std::string& authentication, const std::string& encryption)
    {
        return writeProfile(dir, fileName, ssid, ssid, password, authentication, encryption);
    }

    /// 是否为 WPA2 的 64 位十六进制原始密钥形态（仅 0-9a-fA-F，长度 64）。
    static bool isHexKey(const std::string& key)
    {
        if (key.size() != 64)
            return false;
        for (const char c : key) {
            if (!std::isxdigit(static_cast<unsigned char>(c)))
                return false;
        }
        return true;
    }

    /// 口令长度是否合法（8–63 字符或 64 hex）。开放网络传 nullopt 视为合法。
    /// 非法候选不发起连接，避免每次白烧一个连接超时（P2-9）。
    static bool isPlausiblePsk(const std::optional<std::string>& password)
    {
        if (!password.has_value())
            return true;
        const std::string& pw = *password;
        if (isHexKey(pw))
            return true;
        return pw.size() >= 8 && pw.size() <= 63;
    }

private:
    static bool containsUtf8(const std::string& haystack, const char* needle)
    {
        return haystack.find(needle) != std::string::npos;
    }

    /// 原串是否含有非 ASCII 字节（UTF-8 多字节序列）。
    static bool hasUtf8(const std::string& s)
    {
        for (const char c : s) {
            if (static_cast<unsigned char>(c) >= 0x80)
                return true;
        }
        return false;
    }

    static std::string toUpperAscii(const std::string& s)
    {
        std::string out = s;
        std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
            return static_cast<char>(std::toupper(c));
        });
        return out;
    }
};

} // namespace wifitools
