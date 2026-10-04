#pragma once

#include "LineHasher.h"
#include <vector>
#include <cstddef>
#include <cstdint>
#include <algorithm>

namespace wifitools {

/// 开放寻址指纹集合：槽位 16 B，负载上限 0.7，超 hardCap 时拒绝增长。
/// 默认 hint 仅 64K 且延迟到首次 insert 才分配：零插入零开销，小任务全程只用
/// 小表，不再像旧 1M 默认那样构造即吃 32 MiB（2M 槽位）。
class FingerprintSet {
public:
    explicit FingerprintSet(std::size_t initialCapacity = 64u * 1024u)
        : m_pendingReserve(initialCapacity)
    {
    }

    void reserve(std::size_t count)
    {
        m_pendingReserve = 0; // 显式 reserve 优先，未消费的构造 hint 作废
        if (count == 0)
            return;
        std::size_t cap = nextPowerOfTwo(std::max<std::size_t>(16, count * 2));
        if (m_hardCapSlots > 0 && cap > m_hardCapSlots)
            cap = m_hardCapSlots;
        if (cap <= m_slots.size())
            return;
        rehash(cap);
    }

    void setHardCap(std::size_t bytes)
    {
        m_hardCapSlots = bytes / 16;
        if (m_hardCapSlots < 16)
            m_hardCapSlots = 16;
        if (m_slots.size() > m_hardCapSlots) {
            // 已超上限：截断到上限（仅用于测试语义，生产不会先超后设）
            rehash(m_hardCapSlots);
        }
    }

    bool overflowed() const { return m_overflowed; }

    // true=新增，false=已存在或被上限拒绝（拒绝时置 overflowed）
    bool insert(const Fingerprint& fp)
    {
        if (m_slots.empty()) {
            // 延迟分配：首次插入才消费构造 hint（无插入则零开销）
            const std::size_t hint = m_pendingReserve;
            m_pendingReserve = 0;
            std::size_t cap = 16;
            if (hint > 0) {
                cap = nextPowerOfTwo(std::max<std::size_t>(16, hint * 2));
                if (m_hardCapSlots > 0 && cap > m_hardCapSlots)
                    cap = m_hardCapSlots;
            }
            rehash(cap);
        }
        if (contains(fp))
            return false;
        // 负载 > 0.7 时扩容
        if ((m_load + 1) * 10 >= m_slots.size() * 7) {
            std::size_t want = m_slots.size() * 2;
            if (m_hardCapSlots > 0 && want > m_hardCapSlots) {
                // 硬上限内还能不能装下这一个？
                if (m_load >= m_hardCapSlots) {
                    m_overflowed = true;
                    return false;
                }
                want = m_hardCapSlots;
                if (want <= m_slots.size()) {
                    m_overflowed = true;
                    return false;
                }
            }
            rehash(want);
        }
        if (m_hardCapSlots > 0 && m_slots.size() >= m_hardCapSlots
            && m_load >= m_hardCapSlots) {
            m_overflowed = true;
            return false;
        }
        std::size_t mask = m_slots.size() - 1;
        std::size_t idx = hashIndex(fp.hi ^ (fp.lo + 0x9e3779b97f4a7c15ULL)) & mask;
        for (;;) {
            if (!m_used[idx]) {
                // 硬上限：槽位数即上限
                if (m_hardCapSlots > 0 && m_slots.size() >= m_hardCapSlots
                    && m_load >= m_hardCapSlots) {
                    m_overflowed = true;
                    return false;
                }
                m_slots[idx] = fp;
                m_used[idx] = 1;
                ++m_load;
                return true;
            }
            idx = (idx + 1) & mask;
        }
    }

    bool contains(const Fingerprint& fp) const
    {
        if (m_slots.empty())
            return false;
        std::size_t mask = m_slots.size() - 1;
        std::size_t idx = hashIndex(fp.hi ^ (fp.lo + 0x9e3779b97f4a7c15ULL)) & mask;
        for (;;) {
            if (!m_used[idx])
                return false;
            if (m_slots[idx].hi == fp.hi && m_slots[idx].lo == fp.lo)
                return true;
            idx = (idx + 1) & mask;
        }
    }

    std::size_t size() const { return m_load; }
    std::size_t capacity() const { return m_slots.size(); }
    std::size_t bytesUsed() const { return m_slots.size() * 16; }

private:
    std::vector<Fingerprint> m_slots;
    std::vector<char> m_used;
    std::size_t m_load = 0;
    std::size_t m_hardCapSlots = 0; // 0 = 无上限
    std::size_t m_pendingReserve = 0; // 构造 hint，未消费前不分配
    bool m_overflowed = false;

    static std::size_t hashIndex(std::uint64_t h) noexcept
    {
        h ^= h >> 33;
        h *= 0xff51afd7ed558ccdULL;
        h ^= h >> 33;
        h *= 0xc4ceb9fe1a85ec53ULL;
        h ^= h >> 33;
        return static_cast<std::size_t>(h);
    }

    static std::size_t nextPowerOfTwo(std::size_t v)
    {
        if (v == 0)
            return 1;
        --v;
        v |= v >> 1;
        v |= v >> 2;
        v |= v >> 4;
        v |= v >> 8;
        v |= v >> 16;
        v |= v >> 32;
        return v + 1;
    }

    void rehash(std::size_t cap)
    {
        cap = nextPowerOfTwo(cap);
        std::vector<Fingerprint> oldSlots = std::move(m_slots);
        std::vector<char> oldUsed = std::move(m_used);
        m_slots.assign(cap, Fingerprint{});
        m_used.assign(cap, 0);
        m_load = 0;
        for (std::size_t i = 0; i < oldSlots.size(); ++i) {
            if (oldUsed[i]) {
                const auto& fp = oldSlots[i];
                std::size_t mask = m_slots.size() - 1;
                std::size_t idx = hashIndex(fp.hi ^ (fp.lo + 0x9e3779b97f4a7c15ULL)) & mask;
                for (;;) {
                    if (!m_used[idx]) {
                        m_slots[idx] = fp;
                        m_used[idx] = 1;
                        ++m_load;
                        break;
                    }
                    idx = (idx + 1) & mask;
                }
            }
        }
    }
};

} // namespace wifitools
