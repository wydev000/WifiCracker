#pragma once

// 字典工具四个引擎共用的 IO 原语（展开 / 输出路径分配 / 原子写）。
//
// 这些函数原先是 DedupEngine.cpp 里匿名命名空间的实现细节。字典过滤/合并/拆分
// 需要完全相同的展开顺序、输出命名与「.part + rename」原子写语义，于是原样搬到这里。
// **搬的是行为，不是重写**：实现逐行照抄 DedupEngine.cpp 的原逻辑，
// 回归保障 = 现有的 test_dict_dedup（31 项用例）一行不改必须全绿。

#include "DictTypes.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <vector>

#include <QString>

namespace wifitools::dictio {

/// 常见字典扩展名（.txt/.dic/.lst/.list/.dict/.text，忽略大小写）。
/// extensionFilter=true 时用它过滤目录展开结果。
bool hasTextExtension(const std::filesystem::path& p);

/// 把用户勾选的路径展开成源文件列表：
///   * 普通文件 → rel = 文件名；
///   * 目录（recursive）→ rel = 相对目录根的相对路径，目录内按 rel 的字典序排序；
///   * 目录（非递归）→ rel = 文件名；
///   * 同一文件被多次勾选 → 跳过并记一条警告（按规范化路径去重）；
///   * 扩展名不匹配 → 静默跳过（不算警告，与去重页一致）。
std::vector<SourceFile> expand(const std::vector<std::string>& inputs,
                               bool recursive,
                               bool extensionFilter,
                               std::vector<QString>* warnings = nullptr);

/// 单个源文件的输出路径：inPlace ? sf.src : outputDir / sf.rel
std::filesystem::path outputPathFor(const SourceFile& sf,
                                    const std::filesystem::path& outputDir,
                                    bool inPlace);

/// 按 order（处理顺序）分配输出路径，**返回向量下标 = files 的原始下标**
/// （而不是 order 的下标），调用方按 files[i] 取用。
/// 同名冲突时在文件名后加 " (2)" 并往 warnings 记一条。
/// inPlace=true 时直接返回各源文件自身。
std::vector<std::filesystem::path> allocateOutputPaths(
    const std::vector<SourceFile>& files,
    const std::vector<std::size_t>& order,
    const std::filesystem::path& outputDir,
    bool inPlace,
    std::vector<QString>* warnings = nullptr);

/// 原子写：先写 <finalPath>.part，成功后 rename 覆盖 finalPath
/// （Windows 上目标已存在时 rename 会失败，故先 remove 再搬）。
/// 失败时自行删除 .part 并把中文原因写进 errMsg。
///
/// ⚠️ produce 回调的约定（三条，务必照抄 DedupEngine 的用法）：
///   1. 只能 `return false` 触发回滚，**不要**在 produce 内自己删 .part；
///   2. writeTarget == InPlace 时 produce 尾部必须先 reader.close() 再返回 true，
///      否则 Windows 上源文件仍被读句柄占用，remove(final) 失败，
///      结果是「记成写入失败但源文件原样残留」；
///   3. 返回 false 也用于「中途取消」，由调用方区分取消与真实失败。
bool writeAtomically(const std::filesystem::path& finalPath,
                     const std::function<bool(std::ofstream&)>& produce,
                     std::string* errMsg);

/// 删除 <finalPath>.part（取消/失败后的收尾用）。
void removePart(const std::filesystem::path& finalPath);

/// 可空的取消回调归一化：空回调视为「未取消」。
inline bool cancelledOf(const std::function<bool()>& isCancelled)
{
    return isCancelled ? isCancelled() : false;
}

/// 可空的进度回调归一化：空回调视为「不报进度」。
///
/// ⚠️ 签名固定为 (int pct, uint64 a, uint64 b)，pct 必须是**全局**百分比，
/// a/b 的含义各引擎自定。跨文件累加的口径只有引擎自己知道
/// （它才知道 files 的 size 之和），所以只能在引擎里算 pct，runner 只转发。
inline void reportProgress(const std::function<void(int, std::uint64_t, std::uint64_t)>& progress,
                           int pct, std::uint64_t a, std::uint64_t b)
{
    if (progress)
        progress(pct, a, b);
}

} // namespace wifitools::dictio