#pragma once

// 字典过滤引擎：按长度区间 / 汉字 / 包含文本 / 排除文本筛选行。
//
// 与去重的关键区别（这是本引擎的全部设计约束）：
//   * **不去重**：全通过的输入里重复行原样保留；
//   * **行序不变**：结果是源文件的子序列（只删不排）；
//   * **单遍流式**：内存 O(1)，不进任何哈希/排序结构。
//
// 写判定语义见 `pass()` 的实现与 test_dict_filter.cpp 的 21 项覆盖矩阵。

#include "DictTypes.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include <QString>

namespace wifitools {

/// 汉字策略：不限 / 只保留含汉字 / 排除含汉字
enum class CjkPolicy : int { Any = 0, OnlyCjk = 1, NoCjk = 2 };

struct FilterOptions {
    bool lengthFilter = false;
    int minLength = 0;  ///< UTF-8 字符数，含端点
    int maxLength = 20;
    CjkPolicy cjkPolicy = CjkPolicy::Any;
    QString containsText; ///< 空 = 不过滤（按 UTF-8 字节子串匹配）
    QString excludesText; ///< 空 = 不过滤
    bool recursive = true;
    bool extensionFilter = true;
    bool autoToUtf8 = true;
    WriteTarget writeTarget = WriteTarget::OutputDir;
    std::filesystem::path outputDir;
};

struct FilterEstimate {
    std::uint64_t estimatedLines = 0;
    std::uint64_t estimatedKept = 0;
    std::uint64_t sampledBytes = 0;
    double passRate = 1.0; ///< 采样通过率（0~1）
};

struct FilterReport {
    bool ok = false;
    QString error;
    std::uint64_t totalLines = 0;
    std::uint64_t keptLines = 0;
    std::uint64_t removedLines = 0;
    std::vector<FileResult> results;
    std::vector<QString> warnings;
    bool cancelled = false;
};

class DictFilterEngine
{
public:
    /// 判定顺序：长度 → 汉字 → 排除文本 → 包含文本（先做便宜的整数比较，
    /// 最后才做子串查找）。含/排除同时命中时**以排除为准**。
    static bool pass(std::string_view line, const FilterOptions& opts);

    static FilterEstimate estimate(const std::vector<SourceFile>& files,
                                   const FilterOptions& opts,
                                   std::size_t sampleBytesPerFile = 1u << 20,
                                   std::size_t maxSampledFiles = 20);

    static FilterReport run(const std::vector<SourceFile>& files,
                            const FilterOptions& opts,
                            const std::function<void(int, std::uint64_t, std::uint64_t)>& progress = {},
                            const std::function<bool()>& isCancelled = {});

    /// 入口校验：输出目录为空（仅 OutputDir）、长度为负、minLength > maxLength。
    /// 返回空串表示通过。
    static QString validate(const FilterOptions& opts);
};

} // namespace wifitools