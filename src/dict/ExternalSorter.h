#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <queue>
#include <string>
#include <utility>
#include <vector>

namespace wifitools {

// 定长记录外排器：内存分块排序 + 溢写 run + K 路归并 + 多趟归并
// Rec 必须为 POD 定长（可原样二进制读写）。
template <class Rec, class Less>
class ExternalSorter {
public:
    static constexpr std::size_t kMinRecordsPerRun = 4096;
    static constexpr std::size_t kDefaultMaxRunsPerMerge = 32;

    ExternalSorter(std::filesystem::path tempDir, std::size_t memoryBudgetBytes,
                   const std::atomic_bool* cancel = nullptr,
                   std::size_t maxRunsPerMerge = kDefaultMaxRunsPerMerge)
        : m_tempDir(std::move(tempDir))
        , m_maxRunsPerMerge(maxRunsPerMerge == 0 ? kDefaultMaxRunsPerMerge : maxRunsPerMerge)
        , m_cancel(cancel)
    {
        std::error_code ec;
        std::filesystem::create_directories(m_tempDir, ec);
        std::size_t perRec = sizeof(Rec) == 0 ? 1 : sizeof(Rec);
        std::size_t byBudget = memoryBudgetBytes / perRec;
        m_recordsPerRun = byBudget < kMinRecordsPerRun ? kMinRecordsPerRun : byBudget;
        m_buffer.reserve(std::min<std::size_t>(m_recordsPerRun, 65536));
    }

    ~ExternalSorter() { cleanup(); }

    ExternalSorter(const ExternalSorter&) = delete;
    ExternalSorter& operator=(const ExternalSorter&) = delete;

    // false = 被取消（什么都不写入）
    bool push(const Rec& rec)
    {
        if (cancelled())
            return false;
        m_buffer.push_back(rec);
        if (m_buffer.size() >= m_recordsPerRun) {
            if (!flushChunk())
                return false;
        }
        return !cancelled();
    }

    bool finish()
    {
        if (cancelled())
            return false;
        if (!m_buffer.empty()) {
            if (!m_runs.empty() || m_buffer.size() >= m_recordsPerRun) {
                if (!flushChunk())
                    return false;
            }
            // 零溢写快速路径：buffer 留在内存，merge 时直接排序
        }
        m_finished = true;
        return !cancelled();
    }

    std::size_t spilledRuns() const { return m_runs.size(); }

    // 最近一次 IO 失败原因（为空表示无 IO 错误；取消不置此字段）
    const std::string& error() const { return m_error; }
    bool hasError() const { return !m_error.empty(); }
    void clearError() { m_error.clear(); }

    // sink(rec) 返回 false 表示提前停止（视为成功结束）。
    // 返回 false = 被取消；true = 归并完成。
    template <class F>
    bool merge(F&& sink)
    {
        if (cancelled())
            return false;
        if (m_runs.empty()) {
            std::sort(m_buffer.begin(), m_buffer.end(), Less());
            for (const auto& r : m_buffer) {
                if (cancelled())
                    return false;
                if (!sink(r))
                    break;
            }
            return !cancelled();
        }
        if (!m_buffer.empty()) {
            if (!flushChunk())
                return false;
        }
        if (!reduceRuns())
            return false;
        return mergeRuns(m_runs, std::forward<F>(sink));
    }

    void cleanup()
    {
        std::error_code ec;
        for (const auto& r : m_runs)
            std::filesystem::remove(r, ec);
        m_runs.clear();
        m_buffer.clear();
        m_buffer.shrink_to_fit();
    }

private:
    bool cancelled() const { return m_cancel && m_cancel->load(); }

    bool flushChunk()
    {
        if (m_buffer.empty())
            return !cancelled();
        if (cancelled())
            return false;
        std::sort(m_buffer.begin(), m_buffer.end(), Less());
        const auto runPath = m_tempDir / ("run_" + std::to_string(m_runId++) + ".bin");
        {
            std::ofstream out(runPath, std::ios::binary);
            if (!out) {
                m_error = "无法写入排序临时文件";
                return false;
            }
            out.write(reinterpret_cast<const char*>(m_buffer.data()),
                      static_cast<std::streamsize>(m_buffer.size() * sizeof(Rec)));
            out.flush();
            if (!out) {
                m_error = "无法写入排序临时文件";
                return false;
            }
        }
        m_runs.push_back(runPath);
        m_buffer.clear();
        return !cancelled();
    }

    // 多趟归并：run 数超上限时，每 maxRunsPerMerge 个合成一个新 run
    bool reduceRuns()
    {
        while (m_runs.size() > m_maxRunsPerMerge) {
            if (cancelled())
                return false;
            std::vector<std::filesystem::path> next;
            next.reserve((m_runs.size() + m_maxRunsPerMerge - 1) / m_maxRunsPerMerge);
            for (std::size_t i = 0; i < m_runs.size(); i += m_maxRunsPerMerge) {
                if (cancelled())
                    return false;
                const std::size_t end = std::min(m_runs.size(), i + m_maxRunsPerMerge);
                std::vector<std::filesystem::path> group(m_runs.begin() + i, m_runs.begin() + end);
                if (group.size() == 1) {
                    next.push_back(group.front());
                    continue;
                }
                const auto outPath = m_tempDir / ("run_" + std::to_string(m_runId++) + ".bin");
                {
                    std::ofstream out(outPath, std::ios::binary);
                    if (!out) {
                        m_error = "无法写入排序临时文件";
                        return false;
                    }
                    bool ok = mergeRuns(group, [&](const Rec& r) {
                        out.write(reinterpret_cast<const char*>(&r), sizeof(r));
                        return !cancelled() && static_cast<bool>(out);
                    });
                    out.flush();
                    if (!ok || !out) {
                        if (m_error.empty() && !cancelled())
                            m_error = "无法写入排序临时文件";
                        return false;
                    }
                }
                std::error_code ec;
                for (const auto& g : group)
                    std::filesystem::remove(g, ec);
                next.push_back(outPath);
            }
            m_runs.swap(next);
        }
        return !cancelled();
    }

    template <class F>
    bool mergeRuns(const std::vector<std::filesystem::path>& runs, F&& sink)
    {
        struct Cursor {
            std::ifstream in;
            Rec cur{};
            bool valid = false;
        };
        std::vector<Cursor> curs;
        curs.reserve(runs.size());
        for (const auto& rp : runs) {
            Cursor c;
            c.in.open(rp, std::ios::binary);
            if (!c.in) {
                m_error = "无法读取排序临时文件";
                return false;
            }
            if (c.in.read(reinterpret_cast<char*>(&c.cur), sizeof(Rec)))
                c.valid = true;
            curs.push_back(std::move(c));
        }
        struct HeapItem {
            std::size_t idx;
        };
        Less less;
        auto cmp = [&](const HeapItem& a, const HeapItem& b) {
            // priority_queue 顶部为“最大”，反转比较器得到最小堆
            return less(curs[b.idx].cur, curs[a.idx].cur);
        };
        std::vector<HeapItem> heap;
        heap.reserve(curs.size());
        for (std::size_t i = 0; i < curs.size(); ++i) {
            if (curs[i].valid)
                heap.push_back(HeapItem{i});
        }
        std::make_heap(heap.begin(), heap.end(), cmp);
        std::size_t sinceCancelCheck = 0;
        while (!heap.empty()) {
            if ((++sinceCancelCheck & 1023) == 0 && cancelled())
                return false;
            std::pop_heap(heap.begin(), heap.end(), cmp);
            HeapItem top = heap.back();
            heap.pop_back();
            if (!sink(curs[top.idx].cur))
                return !cancelled();
            if (curs[top.idx].in.read(reinterpret_cast<char*>(&curs[top.idx].cur), sizeof(Rec))) {
                heap.push_back(top);
                std::push_heap(heap.begin(), heap.end(), cmp);
            } else {
                curs[top.idx].valid = false;
            }
        }
        return !cancelled();
    }

    std::filesystem::path m_tempDir;
    std::size_t m_maxRunsPerMerge;
    const std::atomic_bool* m_cancel = nullptr;
    std::size_t m_recordsPerRun = kMinRecordsPerRun;
    std::string m_error;
    std::vector<Rec> m_buffer;
    std::vector<std::filesystem::path> m_runs;
    std::size_t m_runId = 0;
    bool m_finished = false;
};

} // namespace wifitools
