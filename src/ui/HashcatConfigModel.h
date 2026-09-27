#pragma once
#include <QObject>
#include <QString>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

#include "../tools/HashcatConfig.h"

namespace wifitools {

/// hashcat 参数面板绑定（QObject）
/// 对应 UI 设计 §3.3 参数面板
class HashcatConfigModel : public QObject {
    Q_OBJECT
    QML_NAMED_ELEMENT(HashcatConfig)
    Q_PROPERTY(int mode READ mode WRITE setMode NOTIFY modeChanged)
    Q_PROPERTY(int attackMode READ attackMode WRITE setAttackMode NOTIFY attackModeChanged)
    Q_PROPERTY(int workload READ workload WRITE setWorkload NOTIFY workloadChanged)
    Q_PROPERTY(QString devices READ devices WRITE setDevices NOTIFY devicesChanged)
    Q_PROPERTY(QString deviceIds READ deviceIds WRITE setDeviceIds NOTIFY deviceIdsChanged)
    Q_PROPERTY(int blockSize READ blockSize WRITE setBlockSize NOTIFY blockSizeChanged)
    Q_PROPERTY(int poclCpuMaxCu READ poclCpuMaxCu WRITE setPoclCpuMaxCu NOTIFY poclCpuMaxCuChanged)
    /// 本机逻辑核心数（PoCL「自动」档的取值来源），只读
    Q_PROPERTY(int logicalCpuCount READ logicalCpuCount CONSTANT)
    Q_PROPERTY(bool force READ force WRITE setForce NOTIFY forceChanged)
    Q_PROPERTY(bool status READ status WRITE setStatus NOTIFY statusChanged)
    Q_PROPERTY(int statusTimer READ statusTimer WRITE setStatusTimer NOTIFY statusTimerChanged)
    Q_PROPERTY(QStringList rules READ rules WRITE setRules NOTIFY rulesChanged)
    Q_PROPERTY(QString mask READ mask WRITE setMask NOTIFY maskChanged)
    Q_PROPERTY(QString session READ session WRITE setSession NOTIFY sessionChanged)
    Q_PROPERTY(bool restore READ restore WRITE setRestore NOTIFY restoreChanged)
    Q_PROPERTY(QString extraArgs READ extraArgs WRITE setExtraArgs NOTIFY extraArgsChanged)

public:
    explicit HashcatConfigModel(QObject* parent = nullptr);

    int mode() const { return m_mode; }
    void setMode(int v);
    int attackMode() const { return m_attackMode; }
    void setAttackMode(int v);
    int workload() const { return m_workload; }
    void setWorkload(int v);
    QString devices() const { return m_devices; }
    void setDevices(const QString& v);
    QString deviceIds() const { return m_deviceIds; }
    void setDeviceIds(const QString& v);
    int blockSize() const { return m_blockSize; }
    void setBlockSize(int v);
    int poclCpuMaxCu() const { return m_poclCpuMaxCu; }
    void setPoclCpuMaxCu(int v);
    int logicalCpuCount() const;
    bool force() const { return m_force; }
    void setForce(bool v);
    bool status() const { return m_status; }
    void setStatus(bool v);
    int statusTimer() const { return m_statusTimer; }
    void setStatusTimer(int v);
    QStringList rules() const { return m_rules; }
    void setRules(const QStringList& v);
    QString mask() const { return m_mask; }
    void setMask(const QString& v);
    QString session() const { return m_session; }
    void setSession(const QString& v);
    bool restore() const { return m_restore; }
    void setRestore(bool v);
    QString extraArgs() const { return m_extraArgs; }
    void setExtraArgs(const QString& v);

    /// 恢复默认值
    Q_INVOKABLE void resetDefaults();
    /// 导出为 HashcatConfig（跑包时真正使用的配置结构）
    HashcatConfig toConfig() const;
    /// 生成 hashcat 命令行预览。
    /// 与实际执行共用 HashcatRunner::buildArgs，因此预览 = 真正会跑的命令行。
    /// @param outFile     密码输出文件（对应实际执行的 -o）
    /// @param potfilePath potfile 位置（对应实际执行的 --potfile-path，可为空则不显示）
    Q_INVOKABLE QString commandPreview(const QString& hashFile,
                                       const QString& dictFile,
                                       const QString& outFile = QString(),
                                       const QString& potfilePath = QString()) const;
    /// 导出全部参数为 map（与 PipelineConfig.hashcatParams / AppConfig.hashcatParams 同构）
    Q_INVOKABLE QVariantMap toMap() const;
    /// 从 map 恢复参数（仅覆盖 map 中出现、且值不同的字段）
    Q_INVOKABLE void applyFromMap(const QVariantMap& map);

signals:
    void modeChanged();
    void attackModeChanged();
    void workloadChanged();
    void devicesChanged();
    void deviceIdsChanged();
    void blockSizeChanged();
    void poclCpuMaxCuChanged();
    void forceChanged();
    void statusChanged();
    void statusTimerChanged();
    void rulesChanged();
    void maskChanged();
    void sessionChanged();
    void restoreChanged();
    void extraArgsChanged();
    /// 任一参数变化（含 resetDefaults；QML 侧据此自动持久化到 AppConfig）
    void paramsChanged();

private:
    int     m_mode        = 0;          // 0=自动识别
    int     m_attackMode  = 0;          // 0=字典
    int     m_workload    = 4;          // 4=疯狂
    QString m_devices     = QStringLiteral("1,2,3");
    QString m_deviceIds;
    int     m_blockSize   = 32;
    int     m_poclCpuMaxCu = 0;         // 0=自动(全部逻辑核心)，>0=固定 CU 数
    bool    m_force       = true;
    bool    m_status      = true;
    int     m_statusTimer = 10;
    QStringList m_rules;
    QString m_mask;
    QString m_session;
    bool    m_restore     = false;
    QString m_extraArgs;
};

} // namespace wifitools