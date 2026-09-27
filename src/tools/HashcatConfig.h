#pragma once
#include <filesystem>
#include <string>
#include <vector>

namespace wifitools {

/// hashcat 运行参数（对应 UI 参数面板，全部字段）。
///
/// 单独成头的原因：参数面板模型（ui/HashcatConfigModel.h）只需要这个结构体来做
/// 「导出为跑包配置」与「恢复默认」，不需要 HashcatRunner 的执行封装。让它
/// include HashcatRunner.h 会把 <atomic>/<functional>/<QProcess 相关声明> 带进
/// 每个包含该头的编译单元，并凭空造出 ui/ → tools/ 的层边。
///
/// **默认值只存在这里一处**（HashcatConfigModel::resetDefaults 按本结构体的
/// 默认构造值逐字段重置）。改默认值时不要再去别处手写一份字面量。
struct HashcatConfig {
    int     mode        = 0;          // -m 0 = 自动识别（见 detectMode）
    int     attackMode  = 0;          // -a 0=字典 / 3=掩码 / 6=混合字典+掩码 / 7=混合掩码+字典
    int     workload    = 4;          // -w 4
    std::string devices = "1,2,3";    // -D 1,2,3 (设备类型)
    std::string deviceIds = "";       // -d 具体设备编号（空=不传）
    int     blockSize   = 32;         // -c 32（hashcat --help 的默认值，勿调大）
    /// PoCL CPU 计算单元数 → 子进程环境变量 POCL_CPU_MAX_CU_COUNT；仅设备类型含 CPU 时注入。
    /// 语义（面板上手动输入，0 一律当"自动"）：
    ///    0 = 自动，取本机逻辑核心数（std::thread::hardware_concurrency）
    ///   >0 = 固定 CU 数
    /// 为什么需要它：PoCL 默认只开 4 个 CU，hashcat 的 CPU 后端只发 1 个内核（Thr:1），
    /// 4 个 CU 恰好等于 4 个工作线程并行 → 本机 6 核 12 线程上只用到约 30% CPU。
    /// 实测 -m 22000：4 CU = 13.8 kH/s（3.6 核 / 30%），12 CU = 23.5 kH/s（10 核 / 82%）。
    /// 历史值 -1 仍按"自动"处理，配置文件无需迁移。
    int     poclCpuMaxCu = 0;

    bool    force       = true;       // --force
    bool    status      = true;       // --status
    int     statusTimer = 10;         // --status-timer 10（秒）
    std::vector<std::string> rules;   // -r 规则文件（可多个）
    std::string mask;                 // -a 3 时的掩码，如 ?d?d?d?d?d?d?d?d
    std::string session;              // --session 会话名（空=不传）
    bool    restore     = false;      // --restore 恢复会话
    std::filesystem::path potfilePath; // --potfile-path 输出文件（空=hashcat 默认位置）
    std::string extraArgs;            // 额外参数（原样追加到命令行）
};

} // namespace wifitools
