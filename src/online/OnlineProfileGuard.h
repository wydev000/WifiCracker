#pragma once

// 在线猜密码临时 WLAN profile 的「所有权守卫」（header-only）。
//
// 为什么需要它（.agents/COMPARE-ONLINE-GUESS-2026-10-19.md P0-4 / P0-4b）：
//   - 临时 profile 必须用**唯一名**（WiFiTools-<20 hex>），绝不拿 SSID 当 profile 名，
//     否则 `netsh wlan delete profile name=<SSID>` 删掉的是用户机器上那份**既有配置**；
//   - 每加一个临时 profile 就在旁边写一个 marker（<name>.owner.json，记 pid / iface /
//     ssid / createdAt），进程被 kill、断电、取消发生在 add 与 delete 之间时，
//     下一轮靠 marker 判断「车主进程已死」再收尸——只靠改名保证不了「我们自己的一定删掉」。
//
// 判定存活是**保守**的（拿不准就不删）：除 OpenProcess 返回 ERROR_INVALID_PARAMETER
// （该 pid 根本不存在，唯一能证明已死的失败）之外，任何失败都当「还活着」。
// 这跟 WiKey 的 windows_wifi_profile_owner.py 口径一致。
//
// 安全边界（marker 文件是可被外部写的，必须当不可信输入）：
//   - 文件名只由 profileName 拼出，且 profileName 必须先过 `^WiFiTools-[0-9a-f]{20}$`；
//     不合法就**一个文件都不碰**（挡住 "../" 之类的路径注入）；
//   - 目录/文件比对用 lexically_normal() + 逐段前缀比较，不跟随符号链接/重解析点；
//   - 扫描**有界**（最多 1024 个 marker），防止临时目录被刷爆后拖慢启动。
//
// 注意：本文件的析构里调 release()，而 release() 会调 deleteFn——调用方要保证
// deleteFn 是「即使取消也要删」的实现（Lead 的 Runner 传的是忽略 cancel 的版本）。
// 删除顺序固定 profile → xml → marker：marker 最后删，中途失败还能留给下一轮自清。

#include <QCoreApplication>
#include <QDateTime>
#include <QString>
#include <QUuid>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>

#if defined(_WIN32)
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#endif

namespace wifitools {

/// "WiFiTools-" + 20 位小写 hex（QUuid 去掉花括号和连字符后取前 20 位）。
///
/// 唯一名是 P0-4 的核心：profile 名从此与 SSID 解耦，`delete profile name=` 只可能
/// 命中我们自己创建的临时配置。20 位 hex = 80 bit 随机，碰撞概率可以忽略。
inline std::string makeProfileName()
{
    // WithoutBraces 已去掉花括号、保持小写并带连字符，再把连字符一抹取前 20 位。
    const QString hex = QUuid::createUuid().toString(QUuid::WithoutBraces).remove(QLatin1Char('-'));
    return std::string("WiFiCracker-") + hex.left(20).toStdString();
}

class OnlineProfileGuard {
public:
    /// 删除一个临时 profile。profileName 是 profile 名（不是 SSID），iface 是网卡名。
    /// 调用方保证：不因用户取消而跳过删除（否则 P0-4b 的残留又回来了）。
    using DeleteFn = std::function<void(const QString& profileName, const QString& iface)>;

    OnlineProfileGuard(std::filesystem::path dir, std::string profileName, std::string ssid,
                       std::string iface, DeleteFn deleteFn)
        : m_dir(std::move(dir))
        , m_profileName(std::move(profileName))
        , m_ssid(std::move(ssid))
        , m_iface(std::move(iface))
        , m_deleteFn(std::move(deleteFn))
    {
        // 名字不合法时只记不合法，绝不拼出可能逃逸目录的路径去操作。
        m_valid = isValidProfileName(m_profileName);
        m_xmlPath = m_dir / (m_profileName + ".xml");
        m_markerPath = m_dir / (m_profileName + ".owner.json");
    }

    ~OnlineProfileGuard() { release(); }

    OnlineProfileGuard(const OnlineProfileGuard&) = delete;
    OnlineProfileGuard& operator=(const OnlineProfileGuard&) = delete;

    /// 写 <name>.owner.json 标记（pid/iface/ssid/createdAt/schema）。
    /// 名字不合法或目录不可写时静默失败：marker 只是崩溃恢复用的，写不出来不能拖垮主流程。
    void markAdded()
    {
        if (!m_valid)
            return;
        std::error_code ec;
        std::filesystem::create_directories(m_dir, ec); // 已存在/创建失败都继续试写
        std::ofstream out(m_markerPath, std::ios::binary | std::ios::trunc);
        if (!out.is_open())
            return;
        out << markerJson();
        out.flush();
    }

    /// 幂等释放：deleteFn(profileName, iface) → 删 xml → 删 marker。
    /// 名字不合法时直接返回（**一个文件都不删**）；重复调用只有第一次生效。
    void release()
    {
        if (m_released)
            return;
        m_released = true;
        if (!m_valid)
            return;

        if (m_deleteFn) {
            try {
                m_deleteFn(QString::fromStdString(m_profileName),
                           QString::fromStdString(m_iface));
            } catch (...) {
                // 析构是 noexcept：deleteFn 抛异常也不能让它升级成 std::terminate。
                // 文件清理继续做，marker 留给下一轮 cleanupDeadProfiles。
            }
        }
        removeFile(m_xmlPath);
        removeFile(m_markerPath);
    }

    const std::string& profileName() const { return m_profileName; }
    const std::filesystem::path& xmlPath() const { return m_xmlPath; } // dir/<name>.xml

    /// 崩溃残留清理：扫描 dir 下 "WiFiTools-*.owner.json"（最多 1024 个），
    /// 只有能证明「车主进程已死」才删（OpenProcess 失败中除 ERROR_INVALID_PARAMETER 外
    /// 一律当活着 = 拿不准就不删）；删除顺序 profile → xml → marker；返回清理条数。
    static int cleanupDeadProfiles(const std::filesystem::path& dir, DeleteFn deleteFn)
    {
#if !defined(_WIN32)
        // 非 Windows 没有 OpenProcess，无法证明车主已死 → 一律不动（保守）。
        static_cast<void>(dir);
        static_cast<void>(deleteFn);
        return 0;
#else
        std::error_code ec;
        if (!std::filesystem::is_directory(dir, ec) || ec)
            return 0;

        int cleaned = 0;
        int scanned = 0;
        std::filesystem::directory_iterator it(
            dir, std::filesystem::directory_options::skip_permission_denied, ec);
        const std::filesystem::directory_iterator end;
        while (!ec && it != end && scanned < kMaxMarkers) {
            const std::filesystem::directory_entry entry = *it;
            it.increment(ec);
            if (ec)
                break; // 迭代出错就收手（不能再 continue：ec 清掉后可能原地打转）
            // symlink_status（不是 status）：不跟随符号链接/重解析点，
            // 否则一个指向目录外的链接就能把删除引到 dir 之外。
            const std::filesystem::file_status status = entry.symlink_status(ec);
            if (ec) {
                ec.clear();
                continue;
            }
            if (!std::filesystem::is_regular_file(status))
                continue;

            const std::filesystem::path markerPath = entry.path();
            if (!isWithin(dir, markerPath))
                continue;

            std::string name;
            if (!parseMarkerFileName(pathToUtf8(markerPath.filename()), name))
                continue;
            ++scanned; // 只数真正的 marker（限 1024，防临时目录被刷爆）

            std::string text;
            if (!readFile(markerPath, text))
                continue; // 读不出来 → 拿不准，留给下一轮

            // marker 内容与文件名必须自洽，否则是别人塞的/被改过的，不碰。
            std::string markerName;
            if (!jsonFindString(text, "name", markerName) || markerName != name)
                continue;

            // 不认识的 schema：不猜它的结构，留给未来版本的清理逻辑处理（拿不准就不删）。
            unsigned long long schema = static_cast<unsigned long long>(kMarkerSchema);
            if (jsonFindUInt(text, "schema", schema)
                && schema != static_cast<unsigned long long>(kMarkerSchema))
                continue;

            unsigned long long pidValue = 0;
            if (!jsonFindUInt(text, "pid", pidValue))
                continue; // 没有 pid 就证明不了死没死 → 不删

            if (isProcessAlive(pidValue))
                continue; // 车主还活着（或拿不准）→ 不删

            std::string iface;
            static_cast<void>(jsonFindString(text, "iface", iface)); // 缺失按空网卡处理
            if (deleteFn) {
                try {
                    deleteFn(QString::fromStdString(name), QString::fromStdString(iface));
                } catch (...) {
                    // deleteFn 返回 void：删没删成无从判断，抛异常也不能挡住文件清理。
                    // profile 若真的没删掉，system 里留一个孤儿配置，下一轮扫描不会再看到它
                    // （marker 已经删了）——这是与 release() 一致的取舍：不重复删用户可能正在用的。
                }
            }
            removeFile(dir / (name + ".xml"));

            std::error_code rmEc;
            std::filesystem::remove(markerPath, rmEc);
            if (!rmEc)
                ++cleaned;
        }
        return cleaned;
#endif
    }

private:
    /// 有界扫描上限（与 WiKey 一致）。
    static constexpr int kMaxMarkers = 1024;
    /// marker 的 schema 版本（结构变更时递增，读到不认识的版本就不动）。
    static constexpr int kMarkerSchema = 1;

    /// 唯一名白名单：`^(WiFiCracker|WiFiTools)-[0-9a-f]{20}$`（逐字节判定，不引入 <regex>）。
    static bool isValidProfileName(const std::string& name)
    {
        constexpr std::string_view prefixCracker = "WiFiCracker-";
        constexpr std::string_view prefixTools = "WiFiTools-";
        std::string_view prefix;
        if (name.size() == prefixCracker.size() + 20 && name.compare(0, prefixCracker.size(), prefixCracker) == 0) {
            prefix = prefixCracker;
        } else if (name.size() == prefixTools.size() + 20 && name.compare(0, prefixTools.size(), prefixTools) == 0) {
            prefix = prefixTools;
        } else {
            return false;
        }
        for (size_t i = prefix.size(); i < name.size(); ++i) {
            const unsigned char c = static_cast<unsigned char>(name[i]);
            const bool digit = c >= '0' && c <= '9';
            const bool lowerHex = c >= 'a' && c <= 'f';
            if (!digit && !lowerHex)
                return false;
        }
        return true;
    }

    /// 从 "<name>.owner.json" 里取 name 并校验（文件名是唯一可信来源）。
    static bool parseMarkerFileName(const std::string& fileName, std::string& name)
    {
        constexpr std::string_view suffix = ".owner.json";
        if (fileName.size() <= suffix.size())
            return false;
        if (fileName.compare(fileName.size() - suffix.size(), suffix.size(), suffix) != 0)
            return false;
        name = fileName.substr(0, fileName.size() - suffix.size());
        return isValidProfileName(name);
    }

    /// candidate 是否**严格位于** dir 内部（lexically_normal + 逐段前缀比较，纯词法不碰磁盘）。
    /// 空段（根目录/尾部分隔符产生的）跳过，两侧都按同一规则比，形如 "tmp/" 的 dir 也能正确判定。
    static bool isWithin(const std::filesystem::path& dir, const std::filesystem::path& candidate)
    {
        const std::filesystem::path base = dir.lexically_normal();
        const std::filesystem::path target = candidate.lexically_normal();
        if (target == base)
            return false;
        auto t = target.begin();
        for (auto b = base.begin(); b != base.end(); ++b) {
            if (b->empty())
                continue;
            if (t == target.end() || *t != *b)
                return false;
            ++t;
        }
        // 必须比 dir 多至少一段非空路径（即真的是目录里的文件，而不是目录自身）
        for (; t != target.end(); ++t) {
            if (!t->empty())
                return true;
        }
        return false;
    }

    static std::string pathToUtf8(const std::filesystem::path& p)
    {
        const std::u8string utf8 = p.u8string();
        return std::string(reinterpret_cast<const char*>(utf8.data()), utf8.size());
    }

    static bool readFile(const std::filesystem::path& p, std::string& out)
    {
        std::ifstream in(p, std::ios::binary);
        if (!in.is_open())
            return false;
        std::ostringstream ss;
        ss << in.rdbuf();
        out = ss.str();
        return true;
    }

    static void removeFile(const std::filesystem::path& p)
    {
        std::error_code ec;
        std::filesystem::remove(p, ec); // 「本来就不存在」也算成功（幂等）
    }

    /// marker 内容（单行 JSON）。ssid 可能含引号/反斜杠/控制字符，必须转义。
    std::string markerJson() const
    {
        QString createdAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
        if (!createdAt.endsWith(QLatin1Char('Z')))
            createdAt += QLatin1Char('Z'); // Qt 对 UTC 会自带 Z，这里只是兜底

        std::string json;
        json.reserve(160);
        json += "{\"schema\":";
        json += std::to_string(kMarkerSchema);
        json += ",\"name\":\"" + jsonEscape(m_profileName) + "\"";
        json += ",\"pid\":" + std::to_string(currentPid());
        json += ",\"iface\":\"" + jsonEscape(m_iface) + "\"";
        json += ",\"ssid\":\"" + jsonEscape(m_ssid) + "\"";
        json += ",\"createdAt\":\"" + jsonEscape(createdAt.toStdString()) + "\"}";
        json += "\n";
        return json;
    }

    static unsigned long long currentPid()
    {
        // 静态调用，不需要 QCoreApplication 实例；进程号永远为正。
        const qint64 pid = QCoreApplication::applicationPid();
        return pid > 0 ? static_cast<unsigned long long>(pid) : 0ULL;
    }

    static std::string jsonEscape(const std::string& s)
    {
        static constexpr char kHex[] = "0123456789abcdef";
        std::string out;
        out.reserve(s.size() + 8);
        for (const char raw : s) {
            const unsigned char c = static_cast<unsigned char>(raw);
            switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    out += "\\u00";
                    out += kHex[(c >> 4) & 0x0F];
                    out += kHex[c & 0x0F];
                } else {
                    // 非 ASCII 原样保留：内部 std::string 一律 UTF-8，JSON 也按 UTF-8 落盘。
                    out += static_cast<char>(c);
                }
                break;
            }
        }
        return out;
    }

    static void appendUtf8(std::string& out, unsigned cp)
    {
        if (cp < 0x80) {
            out += static_cast<char>(cp);
        } else if (cp < 0x800) {
            out += static_cast<char>(0xC0 | (cp >> 6));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else {
            out += static_cast<char>(0xE0 | ((cp >> 12) & 0x0F));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }

    /// 取 "\"key\": \"value\"" 的字符串值（只认我们自己的单行 JSON，够用即可）。
    static bool jsonFindString(const std::string& json, const std::string& key, std::string& out)
    {
        const std::string needle = "\"" + key + "\"";
        size_t pos = json.find(needle);
        if (pos == std::string::npos)
            return false;
        pos = json.find(':', pos + needle.size());
        if (pos == std::string::npos)
            return false;
        ++pos;
        while (pos < json.size() && isJsonSpace(json[pos]))
            ++pos;
        if (pos >= json.size() || json[pos] != '"')
            return false;
        ++pos;

        std::string value;
        while (pos < json.size()) {
            const char c = json[pos++];
            if (c == '"') {
                out = std::move(value);
                return true;
            }
            if (c != '\\') {
                value += c;
                continue;
            }
            if (pos >= json.size())
                return false;
            const char esc = json[pos++];
            switch (esc) {
            case '"': value += '"'; break;
            case '\\': value += '\\'; break;
            case '/': value += '/'; break;
            case 'b': value += '\b'; break;
            case 'f': value += '\f'; break;
            case 'n': value += '\n'; break;
            case 'r': value += '\r'; break;
            case 't': value += '\t'; break;
            case 'u': {
                if (pos + 4 > json.size())
                    return false;
                unsigned cp = 0;
                for (int i = 0; i < 4; ++i) {
                    const char h = json[pos++];
                    cp <<= 4;
                    if (h >= '0' && h <= '9')
                        cp |= static_cast<unsigned>(h - '0');
                    else if (h >= 'a' && h <= 'f')
                        cp |= static_cast<unsigned>(h - 'a' + 10);
                    else if (h >= 'A' && h <= 'F')
                        cp |= static_cast<unsigned>(h - 'A' + 10);
                    else
                        return false;
                }
                appendUtf8(value, cp);
                break;
            }
            default: value += esc; break;
            }
        }
        return false;
    }

    /// 取 "\"key\": 1234" 的非负整数值。
    static bool jsonFindUInt(const std::string& json, const std::string& key, unsigned long long& out)
    {
        const std::string needle = "\"" + key + "\"";
        size_t pos = json.find(needle);
        if (pos == std::string::npos)
            return false;
        pos = json.find(':', pos + needle.size());
        if (pos == std::string::npos)
            return false;
        ++pos;
        while (pos < json.size() && isJsonSpace(json[pos]))
            ++pos;

        unsigned long long value = 0;
        bool any = false;
        while (pos < json.size() && json[pos] >= '0' && json[pos] <= '9') {
            value = value * 10 + static_cast<unsigned long long>(json[pos] - '0');
            ++pos;
            any = true;
        }
        if (!any)
            return false;
        out = value;
        return true;
    }

    static bool isJsonSpace(char c)
    {
        return c == ' ' || c == '\t' || c == '\r' || c == '\n';
    }

#if defined(_WIN32)
    /// 保守存活判定：STILL_ACTIVE=活着；OpenProcess 只有 ERROR_INVALID_PARAMETER 算已死；
    /// 其它一切失败（拒绝访问、句柄耗尽……）都当活着——拿不准就不删。
    [[maybe_unused]] static bool isProcessAlive(unsigned long long pid)
    {
        if (pid == 0 || pid > 0xFFFFFFFFULL)
            return true; // 值不合理 → 证明不了，当活着
        const HANDLE h =
            ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid));
        if (h == nullptr)
            return ::GetLastError() != ERROR_INVALID_PARAMETER;
        DWORD code = 0;
        const BOOL ok = ::GetExitCodeProcess(h, &code);
        ::CloseHandle(h);
        if (!ok)
            return true;
        // 注意：恰好以 259 退出的进程会被一直当成活着（STILL_ACTIVE 与退出码同值）。
        // 方向是保守的——宁可留一个残留 profile 给人工/下一轮，也不误删活着的进程正在用的。
        return code == STILL_ACTIVE;
    }
#else
    [[maybe_unused]] static bool isProcessAlive(unsigned long long) { return true; }
#endif

    std::filesystem::path m_dir;
    std::string m_profileName;
    std::string m_ssid;
    std::string m_iface;
    DeleteFn m_deleteFn;
    std::filesystem::path m_xmlPath;
    std::filesystem::path m_markerPath;
    bool m_valid = false;
    bool m_released = false;
};

} // namespace wifitools
