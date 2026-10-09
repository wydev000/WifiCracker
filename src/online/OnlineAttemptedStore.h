#pragma once

// 在线已试记录存储（NeTools 无此概念，是新增的跨次去重）。
//
// 落盘 JSON {SSID: [密码...]}；开放网络用空串 "" 占位；markAttempted 每次全量写盘
//（与 PasswordStore::set 同策略：单次连接 ~12s 量级，写盘开销可忽略）。
// Runner 工作线程内调用：mutex 保护，无 QObject。

#include <filesystem>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace wifitools {

class OnlineAttemptedStore {
public:
    explicit OnlineAttemptedStore(std::filesystem::path file);

    bool contains(const std::string& ssid, const std::string& password) const;
    void markAttempted(const std::string& ssid, const std::string& password);
    void clearAll();

private:
    void load();
    void saveLocked() const;

    std::filesystem::path m_file;
    mutable std::mutex m_mutex;
    std::unordered_map<std::string, std::unordered_set<std::string>> m_attempted;
};

} // namespace wifitools
