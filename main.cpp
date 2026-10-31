#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QWindow>

#include <filesystem>

#include "src/config/AppConfig.h"
#include "src/tools/HashcatRunner.h"
#include "src/tools/HcxHash2Cap.h"
#include "src/tools/HcxHashTool.h"
#include "src/tools/PcapConverter.h"
#include "src/utils/PathUtils.h"

#ifdef Q_OS_WINDOWS
#include <windows.h>

#include <dwmapi.h>

// 旧版 MinGW SDK 可能缺窗口圆角偏好枚举，补上（Win11 才有效，失败忽略）
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWCP_DONOTROUND
#define DWMWCP_DONOTROUND 1
#endif
#ifndef DWMWCP_ROUND
#define DWMWCP_ROUND 2
#endif

// 无边框窗口的 DWM 系统阴影与任务栏样式补全：
// 1. Frameless 去掉厚边框时 DWM 连阴影一起撤掉，补回 WS_THICKFRAME 只取回阴影，不带回标题栏/边框；
// 2. 补上 WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU：使 Windows 任务栏识别到该窗口支持最小化与最大化，
//    这样当窗口已处于前台激活状态时，再次点击任务栏图标才能触发系统最小化（解决任务栏点击无法隐藏窗口的问题），
//    同时支持任务栏右键系统菜单与快捷键；
// 3. 只要不加 WS_CAPTION，就不会画出原生标题栏与白边，窗口依然是透明底 + 圆角卡片。
// MARGINS 1px 仅为激活阴影，不改变客户区绘制（QML 仍是透明底 + 圆角卡片）。
// 圆角偏好设为系统画圆（之前是方形 DONOTROUND）：方形会让最外圈 DWM 框
// 永远是直角，QML 内容是圆的，四角对不上。系统圆角半径约 8px，与 QML 的
// 12px 不完全同心，但至少两层都是圆的，看着比一方一圆顺。
static void enableDwmWindowShadow(QWindow* window)
{
    if (!window)
        return;
    const HWND hwnd = reinterpret_cast<HWND>(window->winId());
    if (!hwnd)
        return;
    const LONG style = ::GetWindowLongW(hwnd, GWL_STYLE);
    const LONG desired = WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU;
    if ((style & desired) != desired) {
        ::SetWindowLongW(hwnd, GWL_STYLE, style | desired);
        ::SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                       SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    }
    MARGINS margins{1, 1, 1, 1};
    ::DwmExtendFrameIntoClientArea(hwnd, &margins);
    const int corner = DWMWCP_ROUND;
    ::DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner,
                            sizeof(corner));
}
#endif

using namespace wifitools;

#ifndef WIFICRACKER_VERSION
#define WIFICRACKER_VERSION "0.0.0-dev"
#endif

int main(int argc, char* argv[])
{
    // 强制使用 Fusion 样式（支持亮/暗主题切换）
    qputenv("QT_QUICK_CONTROLS_STYLE", "Fusion");

    QGuiApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("WifiCracker"));
    app.setApplicationName(QStringLiteral("WifiCracker"));
    app.setApplicationDisplayName(QStringLiteral("Wifi 破解者"));
    // 版本号来自 CMake 的 project(VERSION)（唯一真源）；QML 侧读 Qt.application.version
    app.setApplicationVersion(QString::fromLatin1(WIFICRACKER_VERSION));
    // 资源路径 :/app.ico 由 CMake 的 qt_add_resources(BASE assets) 固定（见根
    // CMakeLists.txt 注释）——别只改成 ":/assets/app.ico" 对齐现状，那样下次再挪
    // 源文件又会静默失配；tests/test_resources.cpp 会盯着这个路径。
    app.setWindowIcon(QIcon(QStringLiteral(":/app.ico")));

    QQmlApplicationEngine engine;

    // 获取 AppConfig 单例（由 QML 引擎构造并拥有）
    auto* appConfig = engine.singletonInstance<AppConfig*>("WifiCracker", "AppConfig");

    // 加载应用配置
    const auto configPath =
        QCoreApplication::applicationDirPath() + QStringLiteral("/config/app_config.json");
    appConfig->load(configPath);

    // 设置外部工具路径
    // hcx 三件套同目录：hcxTool 指向 hcxpcapngtool.exe，其余两者按同目录推导
    // （PLAN §6：main.cpp 按 AppConfig.hcxTool 同目录推导三者路径传入）。
    const std::filesystem::path hcxDir =
        PathUtils::toPath(appConfig->hcxTool()).parent_path();
    PcapConverter::setToolPath(PathUtils::toPath(appConfig->hcxTool()));
    HcxHashTool::setToolPath(hcxDir / "hcxhashtool.exe");
    HcxHash2Cap::setToolPath(hcxDir / "hcxhash2cap.exe");
    HashcatRunner::setToolPath(PathUtils::toPath(appConfig->hashcatTool()));

    engine.loadFromModule("WifiCracker", "Main");

#ifdef Q_OS_WINDOWS
    // 主窗口创建后再挂 DWM 阴影：winId 在窗口创建前无效。
    // 失败不报错——无阴影只是视觉降级，不影响功能。
    if (!engine.rootObjects().isEmpty()) {
        if (auto* window = qobject_cast<QWindow*>(engine.rootObjects().first()))
            enableDwmWindowShadow(window);
    }
#endif

    return app.exec();
}
