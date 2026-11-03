#pragma once

// netsh 文本解析纯函数（对标 NeTools parse_interfaces/parse_networks/is_location_permission_error）。
//
// ⚠️ parse_networks 在 NeTools 中零调用者（死代码），无对照行为可抄：
// 本文件的 parseNetworks 以真机抓的 tests/data/show_networks_{en,cn}.txt 为 golden。
// parse_key_value_line（首个 ':' 切分）与 parse_percent（取数字钳 0–100）照抄。
// SSID 正则用类属性 SSID_RE 的兼容版（"SSID : x" 与 "SSID 3 : x" 都吃），
// 不用 parse_networks 死代码里的内联版 ^SSID\s+\d+（要求数字必填，"SSID : x" 会漏整段）。

#include <algorithm>
#include <cctype>
#include <regex>
#include <string>
#include <vector>

namespace wifitools {

struct OnlineInterface {
    std::string name;
    std::string description;
    std::string state;
    std::string ssid;
    std::string bssid;
    /// netsh 的「配置文件 / Profile」列：当前连着的 profile 名。
    /// 在线猜密码靠它核对「连上的到底是不是我们刚导入的临时 profile」（P0-3），
    /// 只看 ssid + state==connected 会把「本机原本就自动连着该 SSID」误判成破解成功。
    std::string profile;
    std::string signal;
    std::string radioType;
    std::string channel;
    std::string macAddress;
    std::string ipAddress;
};

struct OnlineBssid {
    std::string bssid;
    int signal = 0;
};

struct OnlineNicSignal {
    std::string nicName;
    int signal = 0;
};

struct OnlineNetwork {
    std::string ssid;
    std::string authentication;
    std::string encryption;
    int signal = 0;
    std::vector<OnlineBssid> bssids;
    std::vector<OnlineNicSignal> nicSignals;
};

class NetshOutput {
public:
    /// 首个 ':' 切分（对标 parse_key_value_line；无冒号返回 nullopt 语义用 hasValue=false）。
    static bool splitKeyValue(const std::string& line, std::string& key, std::string& value)
    {
        const auto pos = line.find(':');
        if (pos == std::string::npos)
            return false;
        key = trim(line.substr(0, pos));
        value = trim(line.substr(pos + 1));
        return true;
    }

    /// 取数字钳 0–100（对标 parse_percent）。
    static int parsePercent(const std::string& value)
    {
        static const std::regex re("(\\d+)");
        std::smatch m;
        if (!std::regex_search(value, m, re))
            return 0;
        int v = 0;
        try {
            v = std::stoi(m[1].str());
        } catch (...) {
            return 0;
        }
        return std::max(0, std::min(100, v));
    }

    /// 大小写不敏感子串匹配（对标 key_contains：key 先 lower 再比）。
    static bool keyContains(const std::string& key, const std::string& needle)
    {
        return toLowerAscii(key).find(toLowerAscii(needle)) != std::string::npos;
    }

    /// 位置权限误报判定（对标 is_location_permission_error：大小写不敏感匹配任一）。
    static bool isLocationPermissionError(const std::string& text)
    {
        const std::string lower = toLowerAscii(text);
        // "位置" 不分大小写，直接在原文找 UTF-8 子串
        if (text.find("\xe4\xbd\x8d\xe7\xbd\xae") != std::string::npos) // 位置
            return true;
        for (const char* needle : {"location permission", "wlanqueryinterface",
                                   "ms-settings:privacy-location"}) {
            if (lower.find(needle) != std::string::npos)
                return true;
        }
        return false;
    }

    /// 解析 `netsh wlan show interfaces`（对标 parse_interfaces）。
    /// 注意：key 先 lower 再子串比，唯独 ssid/bssid 精确相等（key == "ssid"），不要一律子串。
    static std::vector<OnlineInterface> parseInterfaces(const std::string& text)
    {
        std::vector<OnlineInterface> out;
        OnlineInterface current;
        bool hasCurrent = false;
        for (const std::string& raw : splitLines(text)) {
            const std::string line = trim(raw);
            if (line.empty())
                continue;
            std::string key, value;
            if (!splitKeyValue(line, key, value))
                continue;
            const std::string lower = toLowerAscii(key);
            if (keyContains(lower, "name") || hasUtf8(line, "\xe5\x90\x8d\xe7\xa7\xb0")) { // 名称
                if (hasCurrent)
                    out.push_back(current);
                current = OnlineInterface{};
                current.name = value;
                hasCurrent = true;
                continue;
            }
            if (!hasCurrent)
                continue;
            if (keyContains(lower, "description") || hasUtf8(line, "\xe6\x8f\x8f\xe8\xbf\xb0")) { // 描述
                current.description = value;
            } else if (keyContains(lower, "state") || hasUtf8(line, "\xe7\x8a\xb6\xe6\x80\x81")) { // 状态
                current.state = value;
            } else if (lower == "ssid") {
                current.ssid = value;
            } else if (lower == "bssid") {
                current.bssid = value;
            } else if (lower == "profile"
                       || hasUtf8(line, "\xe9\x85\x8d\xe7\xbd\xae\xe6\x96\x87\xe4\xbb\xb6")   // 配置文件
                       || hasUtf8(line, "\xe4\xb8\xaa\xe4\xba\xba\xe8\xb5\x84\xe6\x96\x99")   // 个人资料 (Win10/Win11 简体中文机翻)
                       || hasUtf8(line, "\xe8\xa8\xad\xe5\xae\x9a\xe6\xaa\x94")               // 設定檔 (繁体中文)
                       || hasUtf8(line, "\xe5\x80\x8b\xe4\xba\xba\xe6\xaa\x94\xe6\xa1\x88")) { // 個人檔案 (繁体中文机翻)
                // 必须排在 name/description/state/ssid/bssid 之后：
                // 「名称」行已被上面的 keyContains(lower,"name") 提前 continue 掉，
                // 这里精确比 "profile" + 中文「配置文件/个人资料」，不会误吃别的列（P0-3）。
                current.profile = value;
            } else if (keyContains(lower, "signal") || hasUtf8(line, "\xe4\xbf\xa1\xe5\x8f\xb7")) { // 信号
                current.signal = value;
            } else if (keyContains(lower, "radio type")
                       || hasUtf8(line, "\xe6\x97\xa0\xe7\xba\xbf\xe7\x94\xb5\xe7\xb1\xbb\xe5\x9e\x8b")) { // 无线电类型
                current.radioType = value;
            } else if (keyContains(lower, "channel") || hasUtf8(line, "\xe9\xa2\x91\xe9\x81\x93")) { // 频道
                current.channel = value;
            } else if (keyContains(lower, "physical address")
                       || hasUtf8(line, "\xe7\x89\xa9\xe7\x90\x86\xe5\x9c\xb0\xe5\x9d\x80")) { // 物理地址
                current.macAddress = value;
            }
        }
        if (hasCurrent)
            out.push_back(current);
        return out;
    }

    /// 解析 `netsh wlan show networks mode=bssid`（无 NeTools 对照行为，以真机 golden 为准）。
    /// 空 SSID（隐藏网络）在合并层丢弃；同 SSID 多段按信号最强合并后按信号降序。
    static std::vector<OnlineNetwork> parseNetworks(const std::string& text)
    {
        static const std::regex ssidRe("^(?:SSID|SSID\\s+\\d+)\\s*(?:\\d+)?\\s*:\\s*(.*)$",
                                       std::regex::icase);
        static const std::regex bssidRe("^BSSID\\s+\\d+\\s*:\\s*(.*)$", std::regex::icase);

        std::vector<OnlineNetwork> segments;
        OnlineNetwork* current = nullptr;
        OnlineBssid* currentBssid = nullptr;

        for (const std::string& raw : splitLines(text)) {
            const std::string line = trim(raw);
            if (line.empty())
                continue;

            std::smatch m;
            if (std::regex_match(line, m, ssidRe)) {
                segments.push_back(OnlineNetwork{});
                current = &segments.back();
                current->ssid = trim(m[1].str());
                currentBssid = nullptr;
                continue;
            }
            if (!current)
                continue;
            if (std::regex_match(line, m, bssidRe)) {
                current->bssids.push_back(OnlineBssid{});
                currentBssid = &current->bssids.back();
                currentBssid->bssid = trim(m[1].str());
                continue;
            }

            std::string key, value;
            if (!splitKeyValue(line, key, value))
                continue;
            const std::string lower = toLowerAscii(key);
            // 中文 key 含"验证"/"加密"/"信号"子串（对标 key_contains(authentication,"身份验证","验证") 等）
            if (keyContains(lower, "authentication") || hasUtf8(key, "\xe9\xaa\x8c\xe8\xaf\x81")) { // 验证
                current->authentication = value;
            } else if (keyContains(lower, "encryption") || hasUtf8(key, "\xe5\x8a\xa0\xe5\xaf\x86")) { // 加密
                current->encryption = value;
            } else if (keyContains(lower, "signal") || hasUtf8(key, "\xe4\xbf\xa1\xe5\x8f\xb7")) { // 信号
                const int sig = parsePercent(value);
                if (currentBssid)
                    currentBssid->signal = sig;
                current->signal = std::max(current->signal, sig);
            }
        }

        // 合并层：空 SSID 丢弃；同 SSID 取信号最强；降序
        std::vector<OnlineNetwork> merged;
        for (auto& net : segments) {
            if (net.ssid.empty())
                continue;
            auto it = std::find_if(merged.begin(), merged.end(), [&](const OnlineNetwork& e) {
                return e.ssid == net.ssid;
            });
            if (it == merged.end()) {
                merged.push_back(net);
                continue;
            }
            it->signal = std::max(it->signal, net.signal);
            it->bssids.insert(it->bssids.end(), net.bssids.begin(), net.bssids.end());
            if (it->authentication.empty())
                it->authentication = net.authentication;
            if (it->encryption.empty())
                it->encryption = net.encryption;
        }
        std::sort(merged.begin(), merged.end(), [](const OnlineNetwork& a, const OnlineNetwork& b) {
            return a.signal > b.signal;
        });
        return merged;
    }

    /// 过渡状态：正在验证/正在关联/正在连接/authenticating/associating（中英双语）。
    /// 这些状态下既不能判成功也不能判失败——猜密码的成功判定必须继续等（Unresolved 的前奏）。
    static bool isTransitionState(const std::string& state)
    {
        const std::string lower = toLowerAscii(state);
        for (const char* needle : {"authenticating", "associating", "connecting"}) {
            // "connecting" 顺带覆盖 "disconnecting"：后者同样是过渡态，不是失败。
            if (lower.find(needle) != std::string::npos)
                return true;
        }
        // 中文按原串 contains（UTF-8 字节串没有大小写概念）
        for (const char* needle : {"\xe6\xad\xa3\xe5\x9c\xa8\xe9\xaa\x8c\xe8\xaf\x81", // 正在验证
                                   "\xe6\xad\xa3\xe5\x9c\xa8\xe5\x85\xb3\xe8\x81\x94", // 正在关联
                                   "\xe6\xad\xa3\xe5\x9c\xa8\xe8\xbf\x9e\xe6\x8e\xa5", // 正在连接
                                   "\xe6\xad\xa3\xe5\x9c\xa8\xe6\x96\xad\xe5\xbc\x80"}) { // 正在断开
            if (hasUtf8(state, needle))
                return true;
        }
        return false;
    }

    /// 断开状态：已断开/disconnected（中英双语）。
    /// 注意别写成子串 "connected"：那样 "disconnected" 也会命中，而两者语义相反。
    static bool isDisconnectedState(const std::string& state)
    {
        const std::string lower = toLowerAscii(state);
        if (lower.find("disconnected") != std::string::npos)
            return true;
        return hasUtf8(state, "\xe5\xb7\xb2\xe6\x96\xad\xe5\xbc\x80"); // 已断开
    }

private:
    static std::string trim(const std::string& s)
    {
        size_t b = 0;
        while (b < s.size() && std::isspace(static_cast<unsigned char>(s[b])))
            ++b;
        size_t e = s.size();
        while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1])))
            --e;
        return s.substr(b, e - b);
    }

    static std::string toLowerAscii(const std::string& s)
    {
        std::string out = s;
        std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
            return static_cast<char>(std::tolower(c));
        });
        return out;
    }

    static bool hasUtf8(const std::string& haystack, const char* needle)
    {
        return haystack.find(needle) != std::string::npos;
    }

    static std::vector<std::string> splitLines(const std::string& text)
    {
        // netsh 输出是 CRLF：按 '\n' 切后每行尾会残留 '\r'（trim 能吃掉，但
        // bare '\r' 行尾（旧式 Mac）按 '\n' 切根本切不开）。先统一归一化：
        // CRLF→LF、残留 bare CR→LF，再按 LF 切，调用方拿到的行不带换行符。
        std::string norm;
        norm.reserve(text.size());
        for (size_t i = 0; i < text.size(); ++i) {
            if (text[i] == '\r') {
                if (i + 1 < text.size() && text[i + 1] == '\n')
                    continue; // CRLF 的 CR 跳过，LF 处再统一换行
                norm.push_back('\n');
            } else {
                norm.push_back(text[i]);
            }
        }
        std::vector<std::string> lines;
        size_t start = 0;
        while (start <= norm.size()) {
            const auto pos = norm.find('\n', start);
            if (pos == std::string::npos) {
                lines.push_back(norm.substr(start));
                break;
            }
            lines.push_back(norm.substr(start, pos - start));
            start = pos + 1;
        }
        return lines;
    }
};

} // namespace wifitools
