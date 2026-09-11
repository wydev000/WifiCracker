#include "HashcatConfigModel.h"

#include <QFileInfo>
#include <QRegularExpression>
#include <QVariantMap>

namespace wifitools {

namespace {
constexpr const char* kMode       = "mode";
constexpr const char* kAttackMode = "attackMode";
constexpr const char* kWorkload   = "workload";
constexpr const char* kDevices    = "devices";
constexpr const char* kDeviceIds  = "deviceIds";
constexpr const char* kBlockSize  = "blockSize";
constexpr const char* kForce      = "force";
constexpr const char* kStatus     = "status";
constexpr const char* kStatusTimer= "statusTimer";
constexpr const char* kRules      = "rules";
constexpr const char* kMask       = "mask";
constexpr const char* kSession    = "session";
constexpr const char* kRestore    = "restore";
constexpr const char* kExtraArgs  = "extraArgs";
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
    m[QLatin1String(kMode)]       = m_mode;
    m[QLatin1String(kAttackMode)] = m_attackMode;
    m[QLatin1String(kWorkload)]   = m_workload;
    m[QLatin1String(kDevices)]    = m_devices;
    m[QLatin1String(kDeviceIds)]  = m_deviceIds;
    m[QLatin1String(kBlockSize)]  = m_blockSize;
    m[QLatin1String(kForce)]      = m_force;
    m[QLatin1String(kStatus)]     = m_status;
    m[QLatin1String(kStatusTimer)] = m_statusTimer;
    m[QLatin1String(kRules)]      = m_rules;
    m[QLatin1String(kMask)]       = m_mask;
    m[QLatin1String(kSession)]    = m_session;
    m[QLatin1String(kRestore)]    = m_restore;
    m[QLatin1String(kExtraArgs)]  = m_extraArgs;
    return m;
}

void HashcatConfigModel::applyFromMap(const QVariantMap& map)
{
    if (map.contains(QLatin1String(kMode)))
        setMode(map.value(QLatin1String(kMode)).toInt());
    if (map.contains(QLatin1String(kAttackMode)))
        setAttackMode(map.value(QLatin1String(kAttackMode)).toInt());
    if (map.contains(QLatin1String(kWorkload)))
        setWorkload(map.value(QLatin1String(kWorkload)).toInt());
    if (map.contains(QLatin1String(kDevices)))
        setDevices(map.value(QLatin1String(kDevices)).toString());
    if (map.contains(QLatin1String(kDeviceIds)))
        setDeviceIds(map.value(QLatin1String(kDeviceIds)).toString());
    if (map.contains(QLatin1String(kBlockSize)))
        setBlockSize(map.value(QLatin1String(kBlockSize)).toInt());
    if (map.contains(QLatin1String(kForce)))
        setForce(map.value(QLatin1String(kForce)).toBool());
    if (map.contains(QLatin1String(kStatus)))
        setStatus(map.value(QLatin1String(kStatus)).toBool());
    if (map.contains(QLatin1String(kStatusTimer)))
        setStatusTimer(map.value(QLatin1String(kStatusTimer)).toInt());
    if (map.contains(QLatin1String(kRules)))
        setRules(map.value(QLatin1String(kRules)).toStringList());
    if (map.contains(QLatin1String(kMask)))
        setMask(map.value(QLatin1String(kMask)).toString());
    if (map.contains(QLatin1String(kSession)))
        setSession(map.value(QLatin1String(kSession)).toString());
    if (map.contains(QLatin1String(kRestore)))
        setRestore(map.value(QLatin1String(kRestore)).toBool());
    if (map.contains(QLatin1String(kExtraArgs)))
        setExtraArgs(map.value(QLatin1String(kExtraArgs)).toString());
}

void HashcatConfigModel::resetDefaults()
{
    setMode(0);
    setAttackMode(0);
    setWorkload(4);
    setDevices(QStringLiteral("1,2,3"));
    setDeviceIds(QString());
    setBlockSize(1024);
    setForce(true);
    setStatus(true);
    setStatusTimer(10);
    setRules(QStringList());
    setMask(QString());
    setSession(QString());
    setRestore(false);
    setExtraArgs(QString());
}

QString HashcatConfigModel::commandPreview(const QString& hashFile,
                                           const QString& dictFile) const
{
    QStringList args;
    args << QStringLiteral("hashcat");

    // 自动模式显示为 -m <自动:22000>
    if (m_mode == 0) {
        const QString ext = QFileInfo(hashFile).suffix().toLower();
        const QString autoMode = (ext == QStringLiteral("hc22000"))
                                     ? QStringLiteral("22000")
                                     : (ext == QStringLiteral("hccapx"))
                                           ? QStringLiteral("2500")
                                           : QStringLiteral("?");
        args << QStringLiteral("-m") << QStringLiteral("<自动:%1>").arg(autoMode);
    } else {
        args << QStringLiteral("-m") << QString::number(m_mode);
    }

    args << QStringLiteral("-a") << QString::number(m_attackMode);
    args << QStringLiteral("-w") << QString::number(m_workload);
    args << QStringLiteral("-D") << m_devices;
    if (!m_deviceIds.isEmpty())
        args << QStringLiteral("-d") << m_deviceIds;
    args << QStringLiteral("-c") << QString::number(m_blockSize);
    if (m_force)
        args << QStringLiteral("--force");
    if (m_status)
        args << QStringLiteral("--status");
    args << QStringLiteral("--status-timer") << QString::number(m_statusTimer);
    for (const auto& rule : m_rules)
        args << QStringLiteral("-r") << rule;
    if (!m_session.isEmpty())
        args << QStringLiteral("--session") << m_session;
    if (m_restore)
        args << QStringLiteral("--restore");
    if (!m_extraArgs.isEmpty())
        args << m_extraArgs.split(QRegularExpression(QStringLiteral("\\s+")),
                                  Qt::SkipEmptyParts);

    args << hashFile;
    if (m_attackMode == 3)
        args << m_mask;
    else
        args << dictFile;

    return args.join(QLatin1Char(' '));
}

} // namespace wifitools