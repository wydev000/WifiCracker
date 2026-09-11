#pragma once
#include "../model/Hc22000Record.h"
#include "../parser/Hc22000Parser.h"
#include "../quality/HandshakeQuality.h"
#include "../filter/RanApExcluder.h"

#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace wifitools {

/// 合并结果统计
struct MergeResult {
    std::vector<Hc22000Record> records;    // 去重后的记录
    size_t totalInput     = 0;             // 输入总行数
    size_t invalidCount   = 0;             // 无效记录数
    size_t duplicateCount = 0;             // 被去重的记录数
};

/// 合并去重（对应源脚本 Convert-And-Merge.ps1 的 $bestByAP 合并逻辑）
class HashMerger {
public:
    /// 合并多条记录，按 (AP MAC, ESSID) 去重，每个 AP 保留质量最好的握手
    static MergeResult merge(std::span<const Hc22000Record> records)
    {
        MergeResult result;
        result.totalInput = records.size();

        // key: 小写 macAp + '\x1F' + ESSID 文本 → 最优记录
        // （同一 MAC 不同名字的路由器是不同 WiFi，不得互相去重）
        std::unordered_map<std::string, Hc22000Record> bestByAp;
        std::unordered_map<std::string, int32_t> bestScore;

        for (const auto& rec : records) {
            const int32_t score = HandshakeQuality::scoreOnly(rec);
            if (score < 0) {
                ++result.invalidCount;
                continue;
            }

            // 与 RanApExcluder/WifiListModel 用同一复合键，保证跨模块去重口径一致
            const std::string key = RanApExcluder::apKey(rec);

            auto it = bestScore.find(key);
            if (it == bestScore.end() || score > it->second) {
                if (it != bestScore.end())
                    ++result.duplicateCount;
                bestScore[key] = score;
                bestByAp[key]  = rec;
            } else {
                ++result.duplicateCount;
            }
        }

        result.records.reserve(bestByAp.size());
        for (auto& [key, rec] : bestByAp)
            result.records.push_back(std::move(rec));
        return result;
    }

    /// 合并多个文件的记录
    static MergeResult mergeFiles(std::span<const std::filesystem::path> files)
    {
        std::vector<Hc22000Record> all;
        for (const auto& file : files) {
            auto fileRecords = Hc22000Parser::parseFile(file);
            all.insert(all.end(),
                       std::make_move_iterator(fileRecords.begin()),
                       std::make_move_iterator(fileRecords.end()));
        }
        return merge(all);
    }

    /// 将记录写入 hc22000 文件（UTF-8，无 BOM）
    static void writeHc22000(const std::filesystem::path& out,
                             std::span<const Hc22000Record> records)
    {
        std::ofstream f(out, std::ios::binary | std::ios::trunc);
        if (!f)
            return;
        for (const auto& rec : records) {
            f << rec.serialize() << '\n';
        }
    }
};

} // namespace wifitools