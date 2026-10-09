#pragma once

// 在线已存密码存储（对标 NeTools PasswordManager，去掉 import/export_json）。
//
// {SSID: password} JSON，set 每次全量写盘；中文 SSID/密码 UTF-8 原样往返
//（QJsonDocument 默认写 UTF-8，对齐 ensure_ascii=False）。
// 文件缺失 → 建目录 + 写空对象；损坏 → 置空（对齐 load 的 try/except 置空）。
// Runner 工作线程内调用：mutex 保护，无 QObject（QFile/QJsonDocument 非 GUI 线程可用）。

#include <filesystem>
#include <map>
#include <mutex>
#include <optional>
#include <string>

namespace wifitools {

class OnlinePasswordStore {
public:
    explicit OnlinePasswordStore(std::filesystem::path file);

    std::optional<std::string> get(const std::string& ssid) const;
    void set(const std::string& ssid, const std::string& password);

private:
    void load();
    void saveLocked() const;

    std::filesystem::path m_file;
    mutable std::mutex m_mutex;
    // QJsonObject 不能前置声明成员（需完整类型做值拷贝），此处用 std::map 镜像，
    // 读写时再与 QJsonObject 互转。
    std::map<std::string, std::string> m_passwords;
};

} // namespace wifitools
