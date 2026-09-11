#pragma once
#include "../model/Hc22000Record.h"
#include "../parser/CrackedListParser.h"
#include "../parser/Hc22000Parser.h"
#include "../utils/PathUtils.h"

#include <cctype>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <mutex>
#include <span>
#include <string>
#include <unordered_set>
#include <vector>

namespace wifitools {

/// 排除结果统计
struct ExcludeResult {
    std::vector<Hc22000Record> remaining;  // 排除后的记录
    size_t excludedCount = 0;              // 被排除的记录数
};

/// 排除已跑 AP（对应源脚本 Exclude-RanAP.ps1）
///
/// 判定一个 AP 是否「跑过/已破解」以 (MAC, ESSID) 复合键为准：
/// 同一 MAC 不同名字的路由器是不同 WiFi，不能只按 MAC 过滤。
/// 复合键形如「规范化MAC + '\x1F' + ESSID文本」，随 Qt 信号传递。
class RanApExcluder {
public:
    /// 复合键分隔符（ESSID 为 UTF-8 文本，\x1F 不在 WiFi 名规则内）
    inline static constexpr char kApKeySep = '\x1F';

    /// 把 AP MAC 规整为小写去分隔符形式
    static std::string normalizeMac(std::string mac)
    {
        for (auto& c : mac) {
            c = char(std::tolower(static_cast<unsigned char>(c)));
            if (c == ':' || c == '-')
                c = '\0';
        }
        std::string out;
        out.reserve(mac.size());
        for (char c : mac)
            if (c != '\0')
                out.push_back(c);
        return out;
    }

    /// 按 (MAC, ESSID) 构建复合键（两侧都用此函数，保证键格式一致）
    static std::string apKey(const std::string& normalizedMac,
                             std::string_view essid)
    {
        std::string out;
        out.reserve(normalizedMac.size() + 1 + essid.size());
        out.append(normalizedMac);
        out.push_back(kApKeySep);
        out.append(essid);
        return out;
    }

    /// 从 hc22000 记录构建复合键（自动规范化 MAC + 解码 ESSID）
    static std::string apKey(const Hc22000Record& rec)
    {
        return apKey(normalizeMac(rec.macAp), rec.essidText());
    }

    /// 从单个历史文件收集所有已跑 AP 复合键（文件不存在则返回空集合）。
    /// 兼容两种格式：hc22000 9 字段行（跑过文件/旧数据）与已破解清单 5 字段
    /// 行（cracked.txt），逐行自动识别，保证 (MAC, ESSID) 复合键两边一致。
    static std::unordered_set<std::string>
    collectHistoricApKeys(const std::filesystem::path& file)
    {
        std::unordered_set<std::string> keys;
        std::ifstream in(file, std::ios::binary);
        if (!in)
            return keys;
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            if (line.empty())
                continue;
            if (line.rfind("WPA", 0) == 0) {
                if (const auto rec = Hc22000Record::parse(line))
                    keys.insert(apKey(*rec));
            } else if (const auto e = CrackedListParser::parse(line)) {
                keys.insert(CrackedListParser::apKey(*e));
            }
        }
        return keys;
    }

    /// 从多个文件收集复合键（取并集），用于「跑过文件」+「已破解文件」联合排除
    static std::unordered_set<std::string>
    collectHistoricApKeys(std::initializer_list<std::filesystem::path> files)
    {
        std::unordered_set<std::string> keys;
        for (const auto& file : files) {
            const auto k = collectHistoricApKeys(file);
            keys.insert(k.begin(), k.end());
        }
        return keys;
    }

    /// 把记录追加到文件（已有相同 (MAC, ESSID) 的行不重复追加），返回新增条数。
    /// 写盘经共享互斥锁串行化（I3），flush 后校验失败返回 0（B4，不报告伪成功）。
    static size_t appendRecords(const std::filesystem::path& file,
                                std::span<const Hc22000Record> records)
    {
        if (records.empty())
            return 0;
        std::scoped_lock lk(PathUtils::historyWriteMutex());
        auto existing = collectHistoricApKeys(file);

        std::string data;
        size_t appended = 0;
        for (const auto& rec : records) {
            const std::string key = apKey(rec);
            if (existing.count(key))
                continue;
            existing.insert(key);
            data += (rec.rawLine.empty() ? rec.serialize() : rec.rawLine);
            data += '\n';
            ++appended;
        }
        if (appended == 0)
            return 0;

        std::error_code ec;
        const auto parent = file.parent_path();
        if (!parent.empty())
            std::filesystem::create_directories(parent, ec);
        std::ofstream out(file,
                          std::ios::binary | std::ios::app | std::ios::out);
        if (!out)
            return 0;
        out.write(data.data(), std::streamsize(data.size()));
        out.flush();
        if (!out)
            return 0; // 写入失败（磁盘满等）：不报告伪成功
        return appended;
    }

    /// 返回 records 中复合键 (MAC+ESSID) 命中 historyKeys 的去重复合键列表。
    /// 供「已跑过」过滤使用：基准必须传入全部记录（与 WIFI 列表一致），
    /// 不能用合并结果——合并会丢弃质量分为负的记录，导致对应 AP 漏标记。
    static std::vector<std::string>
    matchedApKeys(std::span<const Hc22000Record> records,
                  const std::unordered_set<std::string>& historyKeys)
    {
        std::vector<std::string> matched;
        std::unordered_set<std::string> seen;
        for (const auto& rec : records) {
            const std::string key = apKey(rec);
            if (historyKeys.count(key) && seen.insert(key).second)
                matched.push_back(key);
        }
        return matched;
    }

    /// 从记录列表中排除复合键匹配的 AP
    static ExcludeResult exclude(
        std::span<const Hc22000Record> records,
        const std::unordered_set<std::string>& excludeKeys)
    {
        ExcludeResult result;
        result.remaining.reserve(records.size());
        for (const auto& rec : records) {
            const std::string key = apKey(rec);
            if (excludeKeys.count(key))
                ++result.excludedCount;
            else
                result.remaining.push_back(rec);
        }
        return result;
    }

    /// 便捷方法：从单个历史文件收集复合键并排除
    static ExcludeResult excludeByHistory(
        std::span<const Hc22000Record> records,
        const std::filesystem::path& historyFile)
    {
        return exclude(records, collectHistoricApKeys(historyFile));
    }
};

} // namespace wifitools