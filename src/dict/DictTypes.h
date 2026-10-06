#pragma once

// 字典工具四个引擎（去重 / 过滤 / 合并 / 拆分）共用的纯数据类型。
//
// 这些类型原先定义在 DedupEngine.h 里。字典过滤/合并/拆分与「去重」没有任何语义
// 上的耦合（不去重、不排序、不哈希），如果新引擎为了拿一个 SourceFile 就去 include
// DedupEngine.h，就会形成「过滤依赖去重」的假耦合，也会让「去重页的行为零变化」
// 这条回归保证变得难以维护。因此把纯数据类型抽到本文件：
//
//   * DedupEngine.h 改为 include 本文件；所有类型仍在 namespace wifitools，
//     现有测试与调用点（#include "DedupEngine.h" 后用 wifitools::SourceFile）
//     **零修改**照常可用。
//   * 新引擎只 include 本文件 + DictIo.h + DictLineReader.h，
//     完全看不到去重专有的 DedupMode / KeepPolicy / Strategy 之外的语义。
//
// ⚠️ `Strategy` 一并搬到这里：Estimate 里有 `Strategy strategy` 成员，枚举必须
// 完整定义才能作为成员类型。它语义上仍是去重专有（内存 vs 外排），搬过来只为
// 让 Estimate 自洽；新引擎的 estimate 结构体（FilterEstimate / SplitEstimate）
// 不会用到它。

#include <cstdint>
#include <filesystem>

#include <QString>

namespace wifitools {

/// 去重执行策略：内存指纹索引 vs 磁盘外排（仅去重引擎使用）
enum class Strategy { Auto = 0, Memory = 1, External = 2 };

/// 结果写入位置：输出目录 / 覆盖原文件（去重与过滤两个引擎使用；
/// 合并与拆分只有输出目录，见 PLAN-DICT-TOOLS-PHASE2 §二「合并 / 拆分写入位置」）
enum class WriteTarget { OutputDir = 0, InPlace = 1 };

/// 展开后的一个源文件。src = 规范化绝对路径（展开时去重过），
/// rel = 相对目录输入根的相对路径（决定输出目录里的层级与文件名），
/// size = 文件字节数（展开时读一次，全流程复用，不再 stat）
struct SourceFile {
    std::filesystem::path src;
    std::filesystem::path rel;
    std::uint64_t size = 0;
};

/// 单个源文件的处理结果。total = 读到的全部行数，
/// kept + removed == total（removed 口径 = 被丢弃的行数，不是「重复行数」）
struct FileResult {
    QString sourcePath;
    QString outputPath;
    QString status;
    std::uint64_t total = 0;
    std::uint64_t kept = 0;
    std::uint64_t removed = 0;
    std::uint64_t inBytes = 0;
    std::uint64_t outBytes = 0;
};

/// 去重前的规模/内存估算（仅去重引擎使用；过滤与拆分有各自的 Estimate）
struct Estimate {
    Strategy strategy = Strategy::Memory;
    std::uint64_t estimatedLines = 0;
    std::uint64_t memoryBytes = 0;
    std::uint64_t memoryPathBytes = 0;
    std::uint64_t budgetBytes = 0;
    double avgLineBytes = 10.0;
};

} // namespace wifitools