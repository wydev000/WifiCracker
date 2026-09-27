#include "HashcatConfigModel.h"

#include "../tools/HashcatConfigKeys.h"
#include "../tools/HashcatRunner.h"
#include "../utils/PathUtils.h"

#include <QVariantMap>

#include <thread>

namespace wifitools {

namespace {
// 键名统一在 tools/HashcatConfigKeys.h（跑包侧的 configFromMap 用同一批常量），
// 这里不再各写一份——缺键即默认的语义下，写错键名只会静默变默认值。
namespace keys = wifitools::keys;
}

HashcatConfigModel::HashcatConfigModel(QObject* parent)
    : QObject(parent)
{
}

void HashcatConfigModel::setMode(int v)
{
    if (m_mode == v)
        return;
    m_mode = v;
    emit modeChanged();
    emit paramsChanged();
}

void HashcatConfigModel::setAttackMode(int v)
{
    if (m_attackMode == v)
        return;
    m_attackMode = v;
    emit attackModeChanged();
    emit paramsChanged();
}

void HashcatConfigModel::setWorkload(int v)
{
    if (m_workload == v)
        return;
    m_workload = v;
    emit workloadChanged();
    emit paramsChanged();
}

void HashcatConfigModel::setDevices(const QString& v)
{
    if (m_devices == v)
        return;
    m_devices = v;
    emit devicesChanged();
    emit paramsChanged();
}

void HashcatConfigModel::setDeviceIds(const QString& v)
{
    if (m_deviceIds == v)
        return;
    m_deviceIds = v;
    emit deviceIdsChanged();
    emit paramsChanged();
}

void HashcatConfigModel::setBlockSize(int v)
{
    if (m_blockSize == v)
        return;
    m_blockSize = v;
    emit blockSizeChanged();
    emit paramsChanged();
}

void HashcatConfigModel::setPoclCpuMaxCu(int v)
{
    if (m_poclCpuMaxCu == v)
        return;
    m_poclCpuMaxCu = v;
    emit poclCpuMaxCuChanged();
    emit paramsChanged();
}

int HashcatConfigModel::logicalCpuCount() const
{
    // hardware_concurrency() 理论上可能返回 0（实现拒绝查询），
    // 此时退回 1：0 会让 POCL_CPU_MAX_CU_COUNT=0 变成"不注入"，静默退回 PoCL 默认 4 CU
    const unsigned n = std::thread::hardware_concurrency();
    return n > 0 ? static_cast<int>(n) : 1;
}

void HashcatConfigModel::setForce(bool v)
{
    if (m_force == v)
        return;
    m_force = v;
    emit forceChanged();
    emit paramsChanged();
}

void HashcatConfigModel::setStatus(bool v)
{
    if (m_status == v)
        return;
    m_status = v;
    emit statusChanged();
    emit paramsChanged();
}

void HashcatConfigModel::setStatusTimer(int v)
{
    if (m_statusTimer == v)
        return;
    m_statusTimer = v;
    emit statusTimerChanged();
    emit paramsChanged();
}

void HashcatConfigModel::setRules(const QStringList& v)
{
    if (m_rules == v)
        return;
    m_rules = v;
    emit rulesChanged();
    emit paramsChanged();
}

void HashcatConfigModel::setMask(const QString& v)
{
    if (m_mask == v)
        return;
    m_mask = v;
    emit maskChanged();
    emit paramsChanged();
}

void HashcatConfigModel::setSession(const QString& v)
{
    if (m_session == v)
        return;
    m_session = v;
    emit sessionChanged();
    emit paramsChanged();
}

void HashcatConfigModel::setRestore(bool v)
{
    if (m_restore == v)
        return;
    m_restore = v;
    emit restoreChanged();
    emit paramsChanged();
}

void HashcatConfigModel::setExtraArgs(const QString& v)
{
    if (m_extraArgs == v)
        return;
    m_extraArgs = v;
    emit extraArgsChanged();
    emit paramsChanged();
}

QVariantMap HashcatConfigModel::toMap() const
{
    QVariantMap m;
    m[keys::kMode]       = m_mode;
    m[keys::kAttackMode] = m_attackMode;
    m[keys::kWorkload]   = m_workload;
    m[keys::kDevices]    = m_devices;
    m[keys::kDeviceIds]  = m_deviceIds;
    m[keys::kBlockSize]  = m_blockSize;
    m[keys::kPoclCpuMaxCu] = m_poclCpuMaxCu;
    m[keys::kForce]      = m_force;
    m[keys::kStatus]     = m_status;
    m[keys::kStatusTimer] = m_statusTimer;
    m[keys::kRules]      = m_rules;
    m[keys::kMask]       = m_mask;
    m[keys::kSession]    = m_session;
    m[keys::kRestore]    = m_restore;
    m[keys::kExtraArgs]  = m_extraArgs;
    return m;
}

void HashcatConfigModel::applyFromMap(const QVariantMap& map)
{
    if (map.contains(keys::kMode))
        setMode(map.value(keys::kMode).toInt());
    if (map.contains(keys::kAttackMode))
        setAttackMode(map.value(keys::kAttackMode).toInt());
    if (map.contains(keys::kWorkload))
        setWorkload(map.value(keys::kWorkload).toInt());
    if (map.contains(keys::kDevices))
        setDevices(map.value(keys::kDevices).toString());
    if (map.contains(keys::kDeviceIds))
        setDeviceIds(map.value(keys::kDeviceIds).toString());
    if (map.contains(keys::kBlockSize))
        setBlockSize(map.value(keys::kBlockSize).toInt());
    if (map.contains(keys::kPoclCpuMaxCu))
        setPoclCpuMaxCu(map.value(keys::kPoclCpuMaxCu).toInt());
    if (map.contains(keys::kForce))
        setForce(map.value(keys::kForce).toBool());
    if (map.contains(keys::kStatus))
        setStatus(map.value(keys::kStatus).toBool());
    if (map.contains(keys::kStatusTimer))
        setStatusTimer(map.value(keys::kStatusTimer).toInt());
    if (map.contains(keys::kRules))
        setRules(map.value(keys::kRules).toStringList());
    if (map.contains(keys::kMask))
        setMask(map.value(keys::kMask).toString());
    if (map.contains(keys::kSession))
        setSession(map.value(keys::kSession).toString());
    if (map.contains(keys::kRestore))
        setRestore(map.value(keys::kRestore).toBool());
    if (map.contains(keys::kExtraArgs))
        setExtraArgs(map.value(keys::kExtraArgs).toString());
}

void HashcatConfigModel::resetDefaults()
{
    // 默认值只在 HashcatConfig（跑包时真正使用的结构体）里存一处，
    // 避免"结构体默认值改了、恢复默认按钮还写着旧值"这种漂移
    // （曾因此把 blockSize 1024 写回模型，经 buildArgs 变成真实的 -c 1024，
    //   让 hashcat 开跑前先建 1GB 缓存）。
    const HashcatConfig d;
    setMode(d.mode);
    setAttackMode(d.attackMode);
    setWorkload(d.workload);
    setDevices(QString::fromStdString(d.devices));
    setDeviceIds(QString::fromStdString(d.deviceIds));
    setBlockSize(d.blockSize);
    setPoclCpuMaxCu(d.poclCpuMaxCu);
    setForce(d.force);
    setStatus(d.status);
    setStatusTimer(d.statusTimer);
    setRules(QStringList());
    setMask(QString::fromStdString(d.mask));
    setSession(QString::fromStdString(d.session));
    setRestore(d.restore);
    setExtraArgs(QString::fromStdString(d.extraArgs));
}

HashcatConfig HashcatConfigModel::toConfig() const
{
    HashcatConfig cfg;
    cfg.mode = m_mode;
    cfg.attackMode = m_attackMode;
    cfg.workload = m_workload;
    cfg.devices = m_devices.toStdString();
    cfg.deviceIds = m_deviceIds.toStdString();
    cfg.blockSize = m_blockSize;
    cfg.poclCpuMaxCu = m_poclCpuMaxCu;
    cfg.force = m_force;
    cfg.status = m_status;
    cfg.statusTimer = m_statusTimer;
    cfg.rules.reserve(m_rules.size());
    for (const QString& r : m_rules)
        cfg.rules.push_back(r.toStdString());
    cfg.mask = m_mask.toStdString();
    cfg.session = m_session.toStdString();
    cfg.restore = m_restore;
    cfg.extraArgs = m_extraArgs.toStdString();
    return cfg;
}

QString HashcatConfigModel::commandPreview(const QString& hashFile,
                                           const QString& dictFile,
                                           const QString& outFile,
                                           const QString& potfilePath) const
{
    // 与实际执行走同一条构建路径（HashcatRunner::buildArgs），
    // 预览因此就是真正会跑的命令行：-o / --potfile-path 齐全，
    // mode=0 也已解析成真实 -m 值，不会再出现"预览和实际不一致"。
    //
    // 路径必须经 PathUtils::toPath（Windows 走 wstring）转换：
    // std::filesystem::path 的窄串构造函数按**系统 ANSI 代码页**解释字节
    // （本机 GBK/936），而 QString::toStdString() 给的是 UTF-8。
    // 含中文的路径一旦出现"多字节末字节 + ASCII"（如 字典名里的 "典 ("），
    // UTF-8 序列在 GBK 下非法，libc++ 直接抛 filesystem_error(code 42)
    // 且异常逃逸出 QML 绑定 → 启动即崩（libstdc++ 不校验，MinGW 看不出来）。
    HashcatConfig cfg = toConfig();
    cfg.potfilePath = PathUtils::toPath(potfilePath);
    QStringList full = {QStringLiteral("hashcat")};
    full += HashcatRunner::buildArgs(cfg, PathUtils::toPath(hashFile),
                                     PathUtils::toPath(dictFile),
                                     PathUtils::toPath(outFile));
    return HashcatRunner::joinCommand(full);
}


} // namespace wifitools