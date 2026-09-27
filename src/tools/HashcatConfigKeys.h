#pragma once
#include <QLatin1String>

/// 参数面板 QVariantMap 的键名 —— **唯一真源**。
///
/// 这批键同时被两侧使用：
///   * `HashcatConfigModel::toMap()` / `applyFromMap()`  —— 产出与消费快照
///   * `HashcatRunner::configFromMap()`                 —— 快照 → 跑包配置
///   * `AppConfig::hashcatParams` 持久化（app_config.json）
///   * `ParametersPanel.qml` 预览的依赖追踪
///
/// 历史上两侧各写一份字面量。因为 `configFromMap` 的语义是「缺键即默认」，
/// 改名或拼错不会报错、不会崩，只会**静默**变成默认 workload 4 / statusTimer 10，
/// 表现为"参数改了没用"。所以键名必须收敛到这里一处。
namespace wifitools::keys {

inline constexpr QLatin1String kMode        = QLatin1String("mode");
inline constexpr QLatin1String kAttackMode  = QLatin1String("attackMode");
inline constexpr QLatin1String kWorkload    = QLatin1String("workload");
inline constexpr QLatin1String kDevices     = QLatin1String("devices");
inline constexpr QLatin1String kDeviceIds   = QLatin1String("deviceIds");
inline constexpr QLatin1String kBlockSize   = QLatin1String("blockSize");
inline constexpr QLatin1String kPoclCpuMaxCu = QLatin1String("poclCpuMaxCu");
inline constexpr QLatin1String kForce       = QLatin1String("force");
inline constexpr QLatin1String kStatus      = QLatin1String("status");
inline constexpr QLatin1String kStatusTimer = QLatin1String("statusTimer");
inline constexpr QLatin1String kRules       = QLatin1String("rules");
inline constexpr QLatin1String kMask        = QLatin1String("mask");
inline constexpr QLatin1String kSession     = QLatin1String("session");
inline constexpr QLatin1String kRestore     = QLatin1String("restore");
inline constexpr QLatin1String kExtraArgs   = QLatin1String("extraArgs");

} // namespace wifitools::keys
