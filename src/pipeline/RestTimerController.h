#pragma once
#include <QObject>
#include <QString>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

namespace wifitools {

/// 定时休息控制器（管理持续运行与降温休息的交替状态）
class RestTimerController : public QObject {
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(bool enabled READ isEnabled WRITE setEnabled NOTIFY enabledChanged)
    Q_PROPERTY(int workMinutes READ workMinutes WRITE setWorkMinutes NOTIFY workMinutesChanged)
    Q_PROPERTY(int restMinutes READ restMinutes WRITE setRestMinutes NOTIFY restMinutesChanged)
    Q_PROPERTY(bool running READ isRunning WRITE setRunning NOTIFY runningChanged)
    Q_PROPERTY(bool paused READ isPaused WRITE setPaused NOTIFY pausedChanged)
    Q_PROPERTY(int phase READ phase NOTIFY phaseChanged)
    Q_PROPERTY(int remainingSeconds READ remainingSeconds NOTIFY remainingSecondsChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY statusTextChanged)
    Q_PROPERTY(bool isResting READ isResting NOTIFY isRestingChanged)

public:
    enum Phase {
        PhaseIdle = 0,    // 未开启或未运行
        PhaseWorking = 1, // 持续工作中
        PhaseResting = 2  // 休息降温中
    };
    Q_ENUM(Phase)

    explicit RestTimerController(QObject* parent = nullptr);
    ~RestTimerController() override = default;

    bool isEnabled() const { return m_enabled; }
    void setEnabled(bool v);

    int workMinutes() const { return m_workMinutes; }
    void setWorkMinutes(int v);

    int restMinutes() const { return m_restMinutes; }
    void setRestMinutes(int v);

    bool isRunning() const { return m_running; }
    void setRunning(bool v);

    bool isPaused() const { return m_paused; }
    void setPaused(bool v);

    int phase() const { return static_cast<int>(m_phase); }
    int remainingSeconds() const { return m_remainingSeconds; }
    QString statusText() const { return m_statusText; }
    bool isResting() const { return m_phase == PhaseResting; }

    /// 单步时钟更新（公开供单元测试手动 tick，内部由 QTimer 每秒自动触发）
    Q_INVOKABLE void tick();

    /// 重置状态
    Q_INVOKABLE void reset();

    /// 格式化秒数 -> mm:ss 或 hh:mm:ss
    static QString formatDuration(int totalSeconds);

signals:
    void enabledChanged(bool enabled);
    void workMinutesChanged(int minutes);
    void restMinutesChanged(int minutes);
    void runningChanged(bool running);
    void pausedChanged(bool paused);
    void phaseChanged(int phase);
    void remainingSecondsChanged(int seconds);
    void statusTextChanged(const QString& text);
    void isRestingChanged();

    /// 请求暂停或恢复跑包 (true=暂停, false=恢复)
    void requestPause(bool paused);

    /// 发送日志信息
    void logMessage(const QString& line);

private:
    void updateStatusText();
    void syncTimerState();

private:
    bool m_enabled = false;
    int m_workMinutes = 30;
    int m_restMinutes = 5;
    bool m_running = false;
    bool m_paused = false;
    Phase m_phase = PhaseIdle;
    int m_remainingSeconds = 0;
    QString m_statusText;
    QTimer m_tickTimer;
};

} // namespace wifitools
