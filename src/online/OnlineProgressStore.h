#pragma once

// 在线猜密码进度存储（§5 第二批「每目标游标」+ 第三批「原子写 / 损坏隔离」）。
//
// 取代旧 `{"fingerprint":...,"doneCombos":123,"total":4567}` 的全局单一计数：
// 全局计数在多 WiFi 场景下含义模糊（加减目标、同名 AP 合并都会串味），
// 也无法表达「哪些位置还没判定清楚」。v2 的形态是：
//
//   {"version":2,"fingerprint":"...","savedAt":"2026-10-19T20:00:00","completed":false,
//    "targets":{"<identity>":{"ssid":"x","bssid":"aa:..","cursor":3,"tried":3,"total":5,
//      "cracked":false,"completed":false,"status":"没试出来","pending":[[4,5]]}}}
//
// - identity = BSSID（未知时退回 SSID）——同名不同 AP 各记各的，不再互相污染；
// - cursor = 已遍历到的候选位置（下一个待处理位置），tried = 真正发起过连接的次数
//   （Unresolved/取消都不算），两者刻意分开：遍历快、连接贵，混在一起会算错 ETA；
// - pending = 「无法判定、下次重试」的半开区间，相邻/重叠自动合并，段数有上限；
// - **密码永不入本文件**：文件里只有位置，几十 MB 的明文已试集合就是这么做瘦的。
//
// 读取容错（老文件/手改文件不该让整份进度作废）：缺字段取默认值、负数归 0、
// 非法 pending 区间丢弃。但**结构**错了（targets 不是对象）就判 Corrupt 并隔离，
// 因为那说明文件已被写坏，继续「猜着读」会得到一份不可信的进度。
// 旧 v1（有 doneCombos、没有 version）判 LegacyV1 且**原文件保留不动**。

#include <QString>

#include <cstddef>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace wifitools {

/// 半开区间 [start, end)：待重试的候选位置段。
struct OnlinePendingRange {
    qint64 start = 0;
    qint64 end = 0;
};

struct OnlineTargetProgress {
    std::string ssid, bssid;
    qint64 cursor = 0; ///< 已遍历到的候选位置（下一个待处理位置）
    qint64 tried = 0;  ///< 真正发起过连接的次数
    qint64 total = 0;  ///< 候选总数
    bool cracked = false;
    bool completed = false;
    QString status; ///< 中文状态（重启后仍要显示）
    std::vector<OnlinePendingRange> pending; ///< 始终有序、互不重叠、互不相邻

    /// pending 段数上限（与 WiKey 一致）。超出就在**最近的两段**之间合并：
    /// 只保留「大致哪儿还没试完」的信息，绝不让它把内存/文件撑爆。
    static constexpr std::size_t kMaxPendingRanges = 4096;

    /// 合并相邻/重叠区间，最多 4096 段（超出则合并最近的两段），忽略空/非法区间。
    void addPending(qint64 start, qint64 end);
    bool hasPending() const { return !pending.empty(); }
};

class OnlineProgressStore {
public:
    enum class LoadResult { Missing, V2, LegacyV1, Corrupt };

    explicit OnlineProgressStore(std::filesystem::path file);

    /// 读盘。可重入：先清空内存再重读（构造时已自动调过一次）。
    /// detail（可空）返回中文说明：LegacyV1 的原因、Corrupt 的备份路径等。
    LoadResult load(QString* detail = nullptr);

    LoadResult status() const { return m_status; }
    QString corruptBackup() const { return m_backup; }

    /// 是否同一份输入（目标集合 + 字典文件：大小 + 修改时间）。空指纹一律不算匹配。
    bool fingerprintMatches(const QString& fingerprint) const;
    void setFingerprint(const QString& fingerprint);

    const std::map<std::string, OnlineTargetProgress>& targets() const { return m_targets; }
    /// 不存在返回 nullptr（调用方需自行判空）。
    OnlineTargetProgress* find(const std::string& identity);
    const OnlineTargetProgress* find(const std::string& identity) const;
    /// 不存在则建一条（ssid/bssid 仅用于展示；已存在时只补全其中为空的字段）。
    OnlineTargetProgress& ensure(const std::string& identity, const std::string& ssid,
                                 const std::string& bssid);

    /// 所有 target 的 min(cursor,total) 之和。
    qint64 totalTraversed() const;
    qint64 totalTried() const;
    /// 所有 pending 区间的长度之和（个候选，不是段数）。
    qint64 totalPending() const;
    /// 存在 target：!completed && (cursor < total || pending 非空)。
    bool hasResumable() const;

    /// 原子写。失败返回 false——调用方据此**停止任务并报错**，不能假装成功。
    bool save();

    /// 删除 `<file>` 与 `<file>.previous`，并清空内存（回到 Missing）。
    void clear();

    QString savedAt() const { return m_savedAt; }

    /// 收尾：每个 target completed = true（记录本身保留，界面仍要显示结果）。
    void markAllCompleted();

private:
    LoadResult markCorrupt(const QString& reason, QString* detail);

    std::filesystem::path m_file;
    QString m_fingerprint;
    QString m_savedAt;
    bool m_completed = false;
    std::map<std::string, OnlineTargetProgress> m_targets;
    LoadResult m_status = LoadResult::Missing;
    QString m_backup;
    bool m_dirty = false;
};

} // namespace wifitools
