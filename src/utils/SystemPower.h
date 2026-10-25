#pragma once
#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

namespace wifitools {

/// 系统电源控制类（支持睡眠、休眠、关机）
class SystemPower : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    enum Action {
        ActionNone = 0,
        ActionSleep = 1,
        ActionHibernate = 2,
        ActionShutdown = 3
    };
    Q_ENUM(Action)

    explicit SystemPower(QObject* parent = nullptr);
    ~SystemPower() override = default;

    /// 执行电源动作 (0=无, 1=睡眠, 2=休眠, 3=关机)
    Q_INVOKABLE bool executeAction(int action);

    /// 系统睡眠 (挂起)
    Q_INVOKABLE bool sleep();

    /// 系统休眠
    Q_INVOKABLE bool hibernate();

    /// 系统关机 (timeoutSeconds: 延迟秒数，0 为立即)
    Q_INVOKABLE bool shutdown(int timeoutSeconds = 0);

    /// 取消系统关机倒计时
    Q_INVOKABLE bool abortShutdown();

    /// 动作名称说明
    Q_INVOKABLE static QString actionName(int action);

    /// 测试用：开启模拟运行（不实际执行系统操作）
    void setDryRun(bool dryRun) { m_dryRun = dryRun; }
    bool isDryRun() const { return m_dryRun; }
    int lastExecutedAction() const { return m_lastExecutedAction; }

signals:
    void actionExecuted(int action, bool success);

private:
    bool m_dryRun = false;
    int m_lastExecutedAction = ActionNone;
};

} // namespace wifitools
