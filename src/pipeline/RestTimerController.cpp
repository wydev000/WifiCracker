#include "RestTimerController.h"

namespace wifitools {

RestTimerController::RestTimerController(QObject* parent)
    : QObject(parent)
{
    m_tickTimer.setInterval(1000);
    connect(&m_tickTimer, &QTimer::timeout, this, &RestTimerController::tick);
    updateStatusText();
}

QString RestTimerController::formatDuration(int totalSeconds)
{
    if (totalSeconds < 0)
        totalSeconds = 0;
    const int h = totalSeconds / 3600;
    const int m = (totalSeconds % 3600) / 60;
    const int s = totalSeconds % 60;
    if (h > 0) {
        return QString::asprintf("%02d:%02d:%02d", h, m, s);
    }
    return QString::asprintf("%02d:%02d", m, s);
}

void RestTimerController::setEnabled(bool v)
{
    if (m_enabled == v)
        return;
    m_enabled = v;
    emit enabledChanged(m_enabled);

    if (!m_enabled) {
        if (m_phase == PhaseResting) {
            // 休息中途被用户关闭定时休息 -> 自动恢复跑包
            emit requestPause(false);
            emit logMessage(QStringLiteral("[信息] 定时休息已关闭，恢复运行"));
        }
        m_phase = PhaseIdle;
        m_remainingSeconds = 0;
        m_tickTimer.stop();
        emit phaseChanged(PhaseIdle);
        emit remainingSecondsChanged(0);
        emit isRestingChanged();
        updateStatusText();
    } else {
        if (m_running) {
            m_phase = PhaseWorking;
            m_remainingSeconds = m_workMinutes * 60;
            m_tickTimer.start();
            emit phaseChanged(PhaseWorking);
            emit remainingSecondsChanged(m_remainingSeconds);
            emit isRestingChanged();
            updateStatusText();
        } else {
            updateStatusText();
        }
    }
}

void RestTimerController::setWorkMinutes(int v)
{
    if (v < 1)
        v = 1;
    if (m_workMinutes == v)
        return;
    m_workMinutes = v;
    emit workMinutesChanged(m_workMinutes);

    // 若当前正在工作阶段且剩余时间超过新设定的时间，缩短到新上限
    if (m_phase == PhaseWorking && m_remainingSeconds > m_workMinutes * 60) {
        m_remainingSeconds = m_workMinutes * 60;
        emit remainingSecondsChanged(m_remainingSeconds);
        updateStatusText();
    }
}

void RestTimerController::setRestMinutes(int v)
{
    if (v < 1)
        v = 1;
    if (m_restMinutes == v)
        return;
    m_restMinutes = v;
    emit restMinutesChanged(m_restMinutes);

    if (m_phase == PhaseResting && m_remainingSeconds > m_restMinutes * 60) {
        m_remainingSeconds = m_restMinutes * 60;
        emit remainingSecondsChanged(m_remainingSeconds);
        updateStatusText();
    }
}

void RestTimerController::setRunning(bool v)
{
    if (m_running == v)
        return;
    m_running = v;
    emit runningChanged(m_running);

    if (m_running) {
        if (m_enabled) {
            m_phase = PhaseWorking;
            m_remainingSeconds = m_workMinutes * 60;
            m_tickTimer.start();
            emit phaseChanged(PhaseWorking);
            emit remainingSecondsChanged(m_remainingSeconds);
            emit isRestingChanged();
        } else {
            m_phase = PhaseIdle;
            m_remainingSeconds = 0;
            m_tickTimer.stop();
        }
    } else {
        m_phase = PhaseIdle;
        m_remainingSeconds = 0;
        m_tickTimer.stop();
        emit phaseChanged(PhaseIdle);
        emit remainingSecondsChanged(0);
        emit isRestingChanged();
    }
    updateStatusText();
}

void RestTimerController::setPaused(bool v)
{
    if (m_paused == v)
        return;
    m_paused = v;
    emit pausedChanged(m_paused);
    updateStatusText();
}

void RestTimerController::reset()
{
    m_phase = PhaseIdle;
    m_remainingSeconds = 0;
    m_tickTimer.stop();
    emit phaseChanged(PhaseIdle);
    emit remainingSecondsChanged(0);
    emit isRestingChanged();
    updateStatusText();
}

void RestTimerController::tick()
{
    if (!m_running || !m_enabled || m_phase == PhaseIdle) {
        return;
    }

    if (m_phase == PhaseWorking) {
        // 如果外部手动暂停了，工作时间倒计时挂起
        if (m_paused) {
            updateStatusText();
            return;
        }

        m_remainingSeconds--;
        if (m_remainingSeconds <= 0) {
            // 工作阶段结束，转入休息降温阶段
            m_phase = PhaseResting;
            m_remainingSeconds = m_restMinutes * 60;
            emit phaseChanged(PhaseResting);
            emit remainingSecondsChanged(m_remainingSeconds);
            emit isRestingChanged();

            emit requestPause(true);
            emit logMessage(QStringLiteral("[信息] 定时休息：已连续运行 %1 分钟，开始休息 %2 分钟降温…")
                                .arg(m_workMinutes)
                                .arg(m_restMinutes));
        } else {
            emit remainingSecondsChanged(m_remainingSeconds);
        }
        updateStatusText();
    } else if (m_phase == PhaseResting) {
        m_remainingSeconds--;
        if (m_remainingSeconds <= 0) {
            // 休息阶段结束，重新进入工作阶段
            m_phase = PhaseWorking;
            m_remainingSeconds = m_workMinutes * 60;
            emit phaseChanged(PhaseWorking);
            emit remainingSecondsChanged(m_remainingSeconds);
            emit isRestingChanged();

            emit requestPause(false);
            emit logMessage(QStringLiteral("[信息] 定时休息：休息结束，恢复运行"));
        } else {
            emit remainingSecondsChanged(m_remainingSeconds);
        }
        updateStatusText();
    }
}

void RestTimerController::updateStatusText()
{
    QString text;
    if (!m_enabled) {
        text = QStringLiteral("未开启");
    } else if (!m_running) {
        text = QStringLiteral("就绪");
    } else if (m_phase == PhaseWorking) {
        if (m_paused) {
            text = QStringLiteral("已暂停 (剩余 %1)").arg(formatDuration(m_remainingSeconds));
        } else {
            text = QStringLiteral("运行中 (剩余 %1)").arg(formatDuration(m_remainingSeconds));
        }
    } else if (m_phase == PhaseResting) {
        text = QStringLiteral("休息中 (剩余 %1)").arg(formatDuration(m_remainingSeconds));
    } else {
        text = QStringLiteral("就绪");
    }

    if (m_statusText != text) {
        m_statusText = text;
        emit statusTextChanged(m_statusText);
    }
}

} // namespace wifitools
