#pragma once

// 字典合并引擎：按处理顺序把 N 个字典**原样拼接**成 1 个文件。
//
// 与去重的关键区别：
//   * **不去重、不重排**：跨文件重复行全部保留，各文件内部顺序不变；
//   * **保留空行**：源里的空行出现在输出中（去重页的「跳过空行」不适用于此，
//     合并的语义就是「原样拼接」，要丢空行请用过滤页）；
//   * **只写输出目录**：没有覆盖原文件选项 —— 合并必然产出新文件。

#include "DictTypes.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include <QString>

namespace wifitools {

struct MergeOptions {
    bool recursive = true;
    bool extensionFilter = true;
    bool autoToUtf8 = true;
    std::filesystem::path outputDir;
    std::filesystem::path mergedFileName =
        std::filesystem::path(QStringLiteral("合并字典.txt").toStdWString());
};

struct MergeItem {
    QString sourcePath;
    std::uint64_t lines = 0;
    std::uint64_t bytes = 0;
    QString status;
};

struct MergeReport {
    bool ok = false;
    QString error;
    std::uint64_t totalLines = 0;
    std::uint64_t totalBytes = 0;
    std::vector<MergeItem> items;
    std::vector<QString> warnings;
    std::filesystem::path output;
    bool cancelled = false;
};

class DictMergeEngine
{
public:
    static MergeReport run(const std::vector<SourceFile>& files,
                           const MergeOptions& opts,
                           const std::function<void(int, std::uint64_t, std::uint64_t)>& progress = {},
                           const std::function<bool()>& isCancelled = {});

    /// 入口校验：输出目录为空、合并文件名非法。
    /// 返回空串表示通过。
    static QString validate(const MergeOptions& opts);
};

} // namespace wifitools