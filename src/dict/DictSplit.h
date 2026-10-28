#pragma once

// 字典拆分引擎：按份数拆分或按每份大小拆分（PLAN-DICT-TOOLS-PHASE2 §3.6）。
//
// 设计约束：
//   * 行序保持：每个分片都是源的连续段原样切片，只切段、不重排。
//   * 流式：内存 O(1)，同时只打开一个输出句柄（万级分片也不会耗尽 FD）。
//   * 拆分后的每个输出文件以 \n 结尾（与 DictLineReader 的行口径一致）。
//   * partCount 语义：先算每片行数 perPart=ceil(total/partCount)，再反推实际片数
//     ceil(total/perPart) —— 实际片数可能少于填写份数（10行/4份 → 4片3/3/3/1；
//     9行/4份 → 3片3/3/3，保证每片等长）。UI Tooltip 必须写明这不是 bug。
//   * partCount=1 时，原样复制到单个输出文件。
//   * 空文件生成 1 个 0 字节分片。
//   * 分片数护栏：>10000 → 警告；>50000 → 拒绝（见 run 入口）。
//   * 只写输出目录，没有覆盖原文件选项（与合并一致）。

#include "DictTypes.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include <QString>

namespace wifitools {

enum class SplitMode : int { ByCount = 0, BySize = 1 };

struct SplitOptions {
    SplitMode mode = SplitMode::ByCount;
    int partCount = 4; ///< ByCount 填写份数（1..10000）；实际片数可能更少
    std::uint64_t partSizeBytes = 200ull << 20; ///< BySize 每片字节数
    bool recursive = true;
    bool extensionFilter = true;
    bool autoToUtf8 = true;
    std::filesystem::path outputDir;
};

struct SplitPart {
    std::filesystem::path path;
    std::uint64_t lines = 0;
    std::uint64_t bytes = 0; ///< 写出字节（行字节 + 每行 1 字节换行）
};

struct SplitFileResult {
    QString sourcePath;
    std::vector<SplitPart> parts;
    std::uint64_t totalLines = 0;
    std::uint64_t totalBytes = 0;
    QString status;
};

struct SplitEstimate {
    std::uint64_t estimatedParts = 0;
    std::uint64_t totalBytes = 0;
    std::uint64_t totalLines = 0; ///< ByCount 不预读时为 0（未知）
    bool needsTwoPass = false; ///< ByCount 为 true（需先统计行数）
};

struct SplitReport {
    bool ok = false;
    QString error;
    std::vector<SplitFileResult> results;
    std::vector<QString> warnings;
    bool cancelled = false;
};

class DictSplitEngine
{
public:
    /// a.txt → a_part001.txt；片数 ≥1000 时位数自动加宽（%0Nd，N=max(3, 位数)）。
    /// 路径 = outputDir / <rel 父目录> / <stem>_partNNN<ext>，编号 1 起始。
    static std::vector<std::filesystem::path> partNames(const SourceFile& sf,
                                                        const SplitOptions& opts,
                                                        int n);

    /// 廉价预估（不读文件内容）：ByCount 返回填写份数×文件数的上界
    /// （needsTwoPass=true）；BySize 按字节数折算。
    static SplitEstimate estimate(const std::vector<SourceFile>& files,
                                  const SplitOptions& opts);

    static SplitReport run(const std::vector<SourceFile>& files,
                           const SplitOptions& opts,
                           const std::function<void(int, std::uint64_t, std::uint64_t)>& progress = {},
                           const std::function<bool()>& isCancelled = {});

    /// 入口校验。返回空串表示通过。
    static QString validate(const SplitOptions& opts);
};

} // namespace wifitools
