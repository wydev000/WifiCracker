#pragma once

// 在线猜密码 WLANProfile XML 构建（对标 NeTools xml_builder.py，header-only 纯函数）。
//
// 映射梯子照抄 NeTools 顺序（WPA3→WPA2→WPA→OPEN→缺省 WPA2PSK），另加 classify() 预检：
// NeTools 无预检，WPA-Enterprise 含 WPA 会滑进 WPAPSK、OWE 会落进缺省 WPA2PSK（白烧 ~12s），
// 此处先 classify() 再映射，Unsupported 目标 Runner 直接跳过。
//
// 与 NeTools 的两处刻意偏离：
//   - 无 hidden 形参：NeTools 所有调用恒传 False，nonBroadcast 恒写 false；
//   - writeProfile 要求调用方传 fileName（Runner 按网卡生成 profile_<ifaceHash>.xml），
//     不写死 temp/profile.xml。能安全多文件的原因：profile 名取自 XML <name>（即 SSID）
//     而非文件名，delete_profile(name=ssid) 照常工作。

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
    Unsupported, ///< 企业级/EAP/OWE/WPA-NONE：跳过，不耗 12s
};

class OnlineProfileXml {
public:
    /// 扫描认证串 → netsh profile 认证名（照抄 auth_from_scan 梯子）。
    static std::string authFromScan(const std::string& authentication)
    {
        const std::string auth = toUpperAscii(authentication);
        if (auth.find("WPA3") != std::string::npos)
            return "WPA3SAE";
        if (auth.find("WPA2") != std::string::npos)
            return "WPA2PSK";
        if (auth.find("WPA") != std::string::npos)
            return "WPAPSK";
        // 注意：第二条件不对 upper()（照抄 password_candidates 口径）。
        if (auth.find("OPEN") != std::string::npos
            || authentication.find("\xe5\xbc\x80\xe6\x94\xbe") != std::string::npos) // "开放" UTF-8
            return "open";
        return "WPA2PSK";
    }

    /// 扫描加密串 → netsh profile 加密名（照抄 encryption_from_scan；auth 取映射后的值）。
    static std::string encFromScan(const std::string& encryption, const std::string& auth)
    {
        if (auth == "open")
            return "none";
        const std::string enc = toUpperAscii(encryption);
        if (enc.find("GCMP") != std::string::npos)
            return "GCMP";
        if (enc.find("TKIP") != std::string::npos)
            return "TKIP";
        return "AES";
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

    /// 认证预检（必须先于 authFromScan 调用：WPA-Enterprise 含 WPA，
    /// 不先拦会滑进 WPAPSK；OWE 会落进缺省 WPA2PSK）。
    static AuthClass classify(const std::string& authentication, const std::string& /*encryption*/)
    {
        const std::string upper = toUpperAscii(authentication);
        // 开放判定沿用 password_candidates 口径。
        if (upper.find("OPEN") != std::string::npos
            || authentication.find("\xe5\xbc\x80\xe6\x94\xbe") != std::string::npos)
            return AuthClass::Open;
        if (upper.find("ENTERPRISE") != std::string::npos
            || upper.find("EAP") != std::string::npos
            || upper.find("OWE") != std::string::npos
            || upper.find("WPA-NONE") != std::string::npos
            || upper.find("WPANONE") != std::string::npos)
            return AuthClass::Unsupported;
        return AuthClass::Psk;
    }

    /// 构建 WLANProfile XML（结构对齐 XmlBuilder.build，nonBroadcast 恒 false）。
    static std::string build(const std::string& ssid,
                             const std::optional<std::string>& password,
                             const std::string& authentication,
                             const std::string& encryption)
    {
        const std::string auth = authFromScan(authentication);
        const std::string enc = encFromScan(encryption, auth);
        const std::string ssidXml = escapeXml(ssid);

        std::string security;
        if (auth == "open") {
            security = "\n            <authEncryption>\n"
                       "                <authentication>open</authentication>\n"
                       "                <encryption>none</encryption>\n"
                       "                <useOneX>false</useOneX>\n"
                       "            </authEncryption>";
        } else {
            security = "\n            <authEncryption>\n"
                       "                <authentication>" + auth + "</authentication>\n"
                       "                <encryption>" + enc + "</encryption>\n"
                       "                <useOneX>false</useOneX>\n"
                       "            </authEncryption>\n"
                       "            <sharedKey>\n"
                       "                <keyType>passPhrase</keyType>\n"
                       "                <protected>false</protected>\n"
                       "                <keyMaterial>" + escapeXml(password.value_or("")) + "</keyMaterial>\n"
                       "            </sharedKey>";
        }

        return "<?xml version=\"1.0\"?>\n"
               "<WLANProfile xmlns=\"http://www.microsoft.com/networking/WLAN/profile/v1\">\n"
               "    <name>" + ssidXml + "</name>\n"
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

    /// 写 profile 文件（目录不存在则创建；失败返回 false）。
    static bool writeProfile(const std::filesystem::path& dir, const std::string& fileName,
                             const std::string& ssid,
                             const std::optional<std::string>& password,
                             const std::string& authentication,
                             const std::string& encryption)
    {
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        if (ec)
            return false;
        std::ofstream out(dir / fileName, std::ios::binary | std::ios::trunc);
        if (!out.is_open())
            return false;
        out << build(ssid, password, authentication, encryption);
        out.flush();
        return static_cast<bool>(out);
    }

private:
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
