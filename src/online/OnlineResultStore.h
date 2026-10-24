#pragma once

// 在线猜密码的「已猜中」结果存储（§5 第四批：结果文件独立 + 人可读）。
//
// 唯一真源是 `已猜中.txt`：Tab 分隔、首行带 `#` 列名、密码只存在这一个文件里。
// **刻意不并入** `跑过的/cracked.txt`：那套 5 字段的第一列是 hc22000 的 PMKID/MIC，
// 是「我持有这个握手包」的密码学证据，在线猜密码根本没有握手包；混写会伪造字段、
// 还会让 RanApExcluder 把在线猜过的 AP 当成「已跑过」跳过（污染跑包输入）。
//
// 行格式（5 个 Tab 字段）：
//   <ssid>\t<bssid>\t<encryption>\t<password>\t<crackedAt>
// 加密方式/时间可能为空。字段内 `\` Tab CR LF 转义成 `\\` `\t` `\r` `\n`，
// 因此密码含 `:`、含空格都不需要额外处理；Tab 分隔也避免了 `:` 的歧义。
//
// 去重键 = identity + '\x1F' + password（identity = BSSID，未知时退回 SSID）：
// 同一 AP 反复猜中同一密码只留一行，不同 AP 用同一密码各留一行。

#include <QString>

#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace wifitools {

struct OnlineCrackedRecord {
    std::string ssid, bssid, encryption, password;
    QString crackedAt; ///< ISO8601，可为空（旧库迁移来的记录没有时间）
};

/// 结果文件首行（带 `#`，解析时整行跳过；列顺序即这份文件的契约）。
inline constexpr const char* kCrackedFileHeader =
    "#ssid\tbssid\tencryption\tpassword\tcrackedAt";

class OnlineResultStore {
public:
    enum class LoadStatus { Ok, Missing, Corrupt };

    explicit OnlineResultStore(std::filesystem::path file);

    /// 反映构造时那次 load 的结论（add() 不会改变它）：
    /// Missing = 文件本来不存在，已按「首次即建」写出表头；Ok = 读到了；
    /// Corrupt = 内容无法解析，已隔离，records() 为空。
    LoadStatus status() const { return m_status; }
    QString corruptBackup() const { return m_backup; }

    /// identity 精确匹配优先；匹配不到时**只**回退到「BSSID 为空」的记录
    /// （旧 online_passwords.json 迁移来的记录没有 BSSID）。
    /// 已知 BSSID 的记录绝不靠 SSID 串给别的 AP——同名不同 AP 的密码不能互相顶替，
    /// 否则会把「没试过的 AP」直接当成「已猜中」。
    std::optional<std::string> passwordFor(const std::string& identity,
                                           const std::string& ssid) const;

    /// 仅按 identity 精确匹配，不发生跨 AP 的 SSID 回退。
    bool hasExact(const std::string& identity) const;
    std::optional<std::string> passwordForExact(const std::string& identity) const;

    const std::vector<OnlineCrackedRecord>& records() const { return m_records; }
    int count() const { return static_cast<int>(m_records.size()); }

    /// 去重键 = identity + '\x1F' + password；已存在返回 false（**不写盘**）。
    /// 写盘失败同样返回 false（内存回滚），调用方必须报错，不能假装成功。
    bool add(const OnlineCrackedRecord& rec);

    /// 旧 `online_passwords.json`（{"SSID":"password"}）→ 结果文件。
    /// 成功返回 true，旧文件改名 `<旧名>.migrated`（重名加 -1/-2…）；
    /// 失败（旧文件损坏 / 不是字符串映射 / 写不进去 / 改不了名）返回 false
    /// 并填 errorText，**不删旧文件**——绝不能静默丢弃用户已经猜到的密码。
    static bool migrateFromLegacyJson(const std::filesystem::path& legacyFile,
                                      const std::filesystem::path& resultFile,
                                      QString* errorText);

    /// 身份键：BSSID 优先，没有 BSSID 时退回 SSID（与进度文件 v2 同一口径）。
    static std::string identityOf(const std::string& bssid, const std::string& ssid);

private:
    void load();
    bool persist();
    static std::string dedupeKeyOf(const OnlineCrackedRecord& rec);

    std::filesystem::path m_file;
    LoadStatus m_status = LoadStatus::Missing;
    QString m_backup;
    std::vector<OnlineCrackedRecord> m_records;
    std::set<std::string> m_keys; ///< 去重键集合（与 m_records 同步）
};

} // namespace wifitools
