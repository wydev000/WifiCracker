#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>

#include <filesystem>

#include "src/config/AppConfig.h"
#include "src/tools/HashcatRunner.h"
#include "src/tools/HcxHash2Cap.h"
#include "src/tools/HcxHashTool.h"
#include "src/tools/PcapConverter.h"
#include "src/utils/PathUtils.h"

using namespace wifitools;

#ifndef WIFITOOLS_VERSION
#define WIFITOOLS_VERSION "0.0.0-dev"
#endif

int main(int argc, char* argv[])
{
    // 强制使用 Fusion 样式（支持亮/暗主题切换）
    qputenv("QT_QUICK_CONTROLS_STYLE", "Fusion");

    QGuiApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("WifiTools"));
    app.setApplicationName(QStringLiteral("WifiTools"));
    // 版本号来自 CMake 的 project(VERSION)（唯一真源）；QML 侧读 Qt.application.version
    app.setApplicationVersion(QString::fromLatin1(WIFITOOLS_VERSION));
    // 资源路径 :/app.ico 由 CMake 的 qt_add_resources(BASE assets) 固定（见根
    // CMakeLists.txt 注释）——别只改成 ":/assets/app.ico" 对齐现状，那样下次再挪
    // 源文件又会静默失配；tests/test_resources.cpp 会盯着这个路径。
    app.setWindowIcon(QIcon(QStringLiteral(":/app.ico")));

    QQmlApplicationEngine engine;

    // 获取 AppConfig 单例（由 QML 引擎构造并拥有）
    auto* appConfig = engine.singletonInstance<AppConfig*>("WifiTools", "AppConfig");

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

    engine.loadFromModule("WifiTools", "Main");

    return app.exec();
}
