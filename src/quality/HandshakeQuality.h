#pragma once
#include "../model/Hc22000Record.h"
#include <cstdint>

namespace wifitools {

/// 握手质量评分
struct QualityScore {
    int32_t  score       = -1;      // -1 表示无效
    bool     valid       = false;   // 是否为有效握手
    bool     isPmkid     = false;   // 是否为 PMKID 类型
    uint8_t  msgPairBits = 0;       // MESSAGEPAIR 低 3 位 (消息组合)
    bool     hasLeRouter   = false; // bit5: LE router
    bool     hasBeRouter   = false; // bit6: BE router
    bool     hasReplayIssue = false; // bit7: replaycount 未检查
};

/// 握手质量评分（对应源脚本 Convert-And-Merge.ps1 的 Get-HashScore 函数）
class HandshakeQuality {
public:
    /// 评分规则:
    ///   PMKID (type 01) → 50 分
    ///   EAPOL (type 02) 按 MESSAGEPAIR 低 3 位:
    ///     1/2/5 (authorized) → 30 分
    ///     0 (challenge)      → 0 分
    ///     3/4/6/7 (无效组合) → -1 (跳过)
    ///   bit5/6/7 各扣 10 分
    static QualityScore score(const Hc22000Record& record)
    {
        QualityScore q;
        q.msgPairBits = uint8_t(record.messagePair & 0x7);
        q.hasLeRouter   = (record.messagePair & 0x20) != 0;
        q.hasBeRouter   = (record.messagePair & 0x40) != 0;
        q.hasReplayIssue = (record.messagePair & 0x80) != 0;

        if (record.type == 1) {
            // PMKID
            q.isPmkid = true;
            q.valid   = true;
            q.score   = 50;
        } else if (record.type == 2) {
            // EAPOL: 按 MESSAGEPAIR 低 3 位评分
            switch (q.msgPairBits) {
            case 1:
            case 2:
            case 5:
                q.valid = true;
                q.score = 30;
                break;
            case 0:
                q.valid = true;
                q.score = 0;
                break;
            default: // 3/4/6/7 无效组合
                q.valid = false;
                q.score = -1;
                return q;
            }
        } else {
            return q; // 未知类型，无效
        }

        // bit5/6/7 各扣 10 分
        if (q.hasLeRouter)   q.score -= 10;
        if (q.hasBeRouter)   q.score -= 10;
        if (q.hasReplayIssue) q.score -= 10;

        return q;
    }

    /// 简化版：只返回分数（-1 表示无效）
    static int32_t scoreOnly(const Hc22000Record& record)
    {
        return score(record).score;
    }
};

} // namespace wifitools