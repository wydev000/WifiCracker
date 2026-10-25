#include "SystemPower.h"
#include <QProcess>
#include <QDebug>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace wifitools {

SystemPower::SystemPower(QObject* parent)
    : QObject(parent)
{
}

QString SystemPower::actionName(int action)
{
    switch (action) {
    case ActionSleep:
        return QStringLiteral("睡眠");
    case ActionHibernate:
        return QStringLiteral("休眠");
    case ActionShutdown:
        return QStringLiteral("关机");
    case ActionNone:
    default:
        return QStringLiteral("无操作");
    }
}

bool SystemPower::executeAction(int action)
{
    m_lastExecutedAction = action;

    if (action == ActionNone) {
        emit actionExecuted(ActionNone, true);
        return true;
    }

    if (m_dryRun) {
        qInfo() << "[SystemPower] Dry-run executed action:" << actionName(action);
        emit actionExecuted(action, true);
        return true;
    }

    bool ok = false;
    switch (action) {
    case ActionSleep:
        ok = sleep();
        break;
    case ActionHibernate:
        ok = hibernate();
        break;
    case ActionShutdown:
        ok = shutdown(0);
        break;
    default:
        ok = false;
        break;
    }

    emit actionExecuted(action, ok);
    return ok;
}

bool SystemPower::sleep()
{
    if (m_dryRun) {
        m_lastExecutedAction = ActionSleep;
        emit actionExecuted(ActionSleep, true);
        return true;
    }

#ifdef Q_OS_WIN
    // 动态加载 powrprof.dll，调用 SetSuspendState(FALSE, FALSE, FALSE)
    typedef BOOLEAN(WINAPI * PFN_SetSuspendState)(BOOLEAN, BOOLEAN, BOOLEAN);
    HMODULE hModule = LoadLibraryW(L"powrprof.dll");
    if (!hModule) {
        qWarning() << "[SystemPower] Failed to load powrprof.dll";
        return false;
    }

    auto pfn = reinterpret_cast<PFN_SetSuspendState>(GetProcAddress(hModule, "SetSuspendState"));
    if (!pfn) {
        qWarning() << "[SystemPower] Failed to get SetSuspendState address";
        FreeLibrary(hModule);
        return false;
    }

    BOOLEAN res = pfn(FALSE, FALSE, FALSE);
    FreeLibrary(hModule);
    return res != FALSE;
#else
    return false;
#endif
}

bool SystemPower::hibernate()
{
    if (m_dryRun) {
        m_lastExecutedAction = ActionHibernate;
        emit actionExecuted(ActionHibernate, true);
        return true;
    }

#ifdef Q_OS_WIN
    // 优先调用 Windows shutdown.exe /h 休眠，若不支持则降级 SetSuspendState(TRUE, FALSE, FALSE)
    bool started = QProcess::startDetached(QStringLiteral("shutdown.exe"), {QStringLiteral("/h")});
    if (started) {
        return true;
    }

    typedef BOOLEAN(WINAPI * PFN_SetSuspendState)(BOOLEAN, BOOLEAN, BOOLEAN);
    HMODULE hModule = LoadLibraryW(L"powrprof.dll");
    if (hModule) {
        auto pfn = reinterpret_cast<PFN_SetSuspendState>(GetProcAddress(hModule, "SetSuspendState"));
        if (pfn) {
            BOOLEAN res = pfn(TRUE, FALSE, FALSE);
            FreeLibrary(hModule);
            return res != FALSE;
        }
        FreeLibrary(hModule);
    }
    return false;
#else
    return false;
#endif
}

bool SystemPower::shutdown(int timeoutSeconds)
{
    if (m_dryRun) {
        m_lastExecutedAction = ActionShutdown;
        emit actionExecuted(ActionShutdown, true);
        return true;
    }

#ifdef Q_OS_WIN
    QStringList args;
    args << QStringLiteral("/s") << QStringLiteral("/t") << QString::number(qMax(0, timeoutSeconds));
    return QProcess::startDetached(QStringLiteral("shutdown.exe"), args);
#else
    return false;
#endif
}

bool SystemPower::abortShutdown()
{
    if (m_dryRun) {
        return true;
    }

#ifdef Q_OS_WIN
    return QProcess::startDetached(QStringLiteral("shutdown.exe"), {QStringLiteral("/a")});
#else
    return false;
#endif
}

} // namespace wifitools
