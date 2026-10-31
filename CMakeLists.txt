cmake_minimum_required(VERSION 3.16)

# 版本号唯一真源：main.cpp 用它设置 QCoreApplication::applicationVersion，
# QML 侧经 Qt.application.version 读取（主窗口标题、关于对话框、更新日志对话框），
# dev_tools/build-package.ps1 也从这里解析后传给 makensis（installer.nsi 的 VERSION）。
project(WifiCracker
    VERSION 0.8
    LANGUAGES CXX RC
)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 6.11 REQUIRED COMPONENTS Quick)

qt_standard_project_setup(REQUIRES 6.11)

# ---------------------------------------------------------------------------
# 源码列表
# ---------------------------------------------------------------------------
set(WIFICRACKER_LIB_SOURCES
    # Phase 1: 基础层
    src/crypto/CryptoUtils.cpp
    src/model/Hc22000Record.cpp
    # Phase 2: 解析/合并层
    src/parser/Hc22000Parser.cpp
    src/parser/PotfileParser.cpp
    src/parser/CrackedListParser.cpp
    # Phase 3: 过滤/导出层
    src/export/PotfileExporter.cpp
    # Phase 4: 外部工具层
    src/tools/PcapConverter.cpp
    src/tools/HashcatRunner.cpp
    src/tools/HcxHashTool.cpp
    src/tools/HcxHash2Cap.cpp
    # Phase 5: 配置 + 编排
    src/config/AppConfig.cpp
    src/pipeline/PipelineRunner.cpp
    src/pipeline/RestTimerController.cpp
    src/utils/SystemPower.cpp
    src/utils/SystemDisplayUtils.cpp
    # Phase 6: UI 模型层

    src/ui/HandshakeListModel.cpp
    src/ui/WifiListModel.cpp
    src/ui/CrackTargetTreeModel.cpp
    src/ui/DictionaryListModel.cpp
    src/ui/LogListModel.cpp
    src/ui/HashcatConfigModel.cpp
    src/ui/RanApListModel.cpp
    src/ui/AppInfo.cpp
    # 字典工具（去重 / 过滤 / 合并 / 拆分，与跑包解耦：只依赖 PathUtils +
    # DictionaryListModel 类 + LogListModel）
    src/dict/DictLineReader.cpp
    src/dict/DedupEngine.cpp
    src/dict/DictIo.cpp
    src/dict/DictFilter.cpp
    src/dict/DictMerge.cpp
    src/dict/DictSplit.cpp
    src/dict/DictToolRunner.cpp
    # 在线猜密码（netsh 在线连接尝试，见 .agents/2026-10-08_185500-online-guess.md）
    src/online/OnlineAtomicFile.cpp
    src/online/OnlineProgressStore.cpp
    src/online/OnlineResultStore.cpp
    src/online/NetshClient.cpp
    src/online/OnlineScanner.cpp
    src/online/OnlineScanBridge.cpp
    src/online/OnlineGuessRunner.cpp
    src/online/OnlineInterfaceModel.cpp
    src/online/OnlineWifiModel.cpp
    # 抓包底座（pcap/pcapng 自研读写 + radiotap/802.11 解析，纯 C++ 无 Qt 依赖）
    src/capture/CaptureTypes.cpp
    src/capture/PcapReader.cpp
    # 握手包工具（格式转换 / 包过滤，与跑包解耦：只依赖 capture + dictio + hcx* 封装）
    src/packet/PacketConvertEngine.cpp
    src/packet/PacketFilterEngine.cpp
    src/packet/PacketToolRunner.cpp
    src/packet/PacketFileListModel.cpp
    src/packet/PacketListModel.cpp
)

# 核心库（供主程序与测试共用）
qt_add_library(wificracker_lib STATIC)
target_link_libraries(wificracker_lib PUBLIC Qt6::Core Qt6::Gui Qt6::Network)
target_compile_definitions(wificracker_lib PUBLIC WIFICRACKER_SOURCE_DIR="${CMAKE_SOURCE_DIR}")

# QML 模块（静态库共享，测试二进制也能链接）
# SOURCES 必须列出所有含 QML_ELEMENT 宏的 C++ 源文件（含头文件），
# 这样 CMake 才能生成正确的类型注册代码（含必要的头文件 include）
qt_add_qml_module(wificracker_lib
    URI WifiCracker
    QML_FILES
        Main.qml
        ThemeManager.qml
        ui/HandshakePanel.qml
        ui/WifiPanel.qml
        ui/CrackTargetTable.qml
        ui/SideRail.qml
        ui/CrackWorkspace.qml
        ui/ToolPlaceholderPage.qml
        ui/CrackProgressPanel.qml
        ui/DictionaryPanel.qml
        ui/ParametersPanel.qml
        ui/RanApPanel.qml
        ui/LogPanel.qml
        ui/StatusBar.qml
        ui/ModernField.qml
        ui/ModernCombo.qml
        ui/ModernSpinBox.qml
        ui/ModernProgress.qml
        ui/ModernCheck.qml
        ui/ModernSwitch.qml
        ui/ModernButton.qml
        ui/TitleBar.qml
        ui/OptionRow.qml
        ui/DictFileList.qml
        ui/DictionaryToolPage.qml
        ui/DedupPanel.qml
        ui/DictResultPane.qml
        ui/FilterPanel.qml
        ui/MergePanel.qml
        ui/SplitPanel.qml
        ui/PacketToolPage.qml
        ui/PacketConvertPanel.qml
        ui/PacketFilterPanel.qml
        ui/OnlineGuessPage.qml
        ui/CrackStatsCard.qml
        ui/CrackTargetOptionsCard.qml
        ui/CrackActionsCard.qml
        ui/CrackRestCard.qml
        ui/CrackPostActionCard.qml
        ui/PostActionCountdownDialog.qml
        ui/ThemeWindow.qml
    SOURCES

        ${WIFICRACKER_LIB_SOURCES}
        src/config/AppConfig.h
        src/pipeline/PipelineRunner.h
        src/pipeline/RestTimerController.h
        src/utils/SystemPower.h
        src/dict/DictLineReader.h

        src/dict/LineHasher.h
        src/dict/FingerprintSet.h
        src/dict/ExternalSorter.h
        src/dict/DictTypes.h
        src/dict/DictIo.h
        src/dict/DictText.h
        src/dict/DictFilter.h
        src/dict/DictMerge.h
        src/dict/DictSplit.h
        src/dict/DedupEngine.h
        src/dict/DictToolRunner.h
        src/online/OnlineGuessRunner.h
        src/packet/PacketConvertEngine.h
        src/packet/PacketFilterEngine.h
        src/packet/PacketToolRunner.h
        src/packet/PacketFileListModel.h
        src/packet/PacketListModel.h
        src/ui/HandshakeListModel.h
        src/ui/WifiListModel.h
        src/ui/CrackTargetTreeModel.h
        src/ui/DictionaryListModel.h
        src/ui/LogListModel.h
        src/ui/HashcatConfigModel.h
        src/ui/RanApListModel.h
        src/ui/AppInfo.h
        src/online/OnlineProfileXml.h
        src/online/NetshOutput.h
        src/online/OnlineAtomicFile.h
        src/online/OnlineAtomicFile.cpp
        src/online/OnlineProgressStore.h
        src/online/OnlineProgressStore.cpp
        src/online/OnlineResultStore.h
        src/online/OnlineResultStore.cpp
        src/online/OnlineProfileGuard.h
        src/online/NetshClient.h
        src/online/NetshClient.cpp
        src/online/OnlineScanner.h
        src/online/OnlineScanner.cpp
        src/online/OnlineScanBridge.h
        src/online/OnlineScanBridge.cpp
        src/online/OnlineGuessRunner.h
        src/online/OnlineGuessRunner.cpp
        src/online/OnlineInterfaceModel.h
        src/online/OnlineInterfaceModel.cpp
        src/online/OnlineWifiModel.h
        src/online/OnlineWifiModel.cpp
)

# 让生成的 QML 类型注册代码能通过 __has_include(<Xxx.h>) 找到头文件
target_include_directories(wificracker_lib PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src/config
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui
    ${CMAKE_CURRENT_SOURCE_DIR}/src/pipeline
    ${CMAKE_CURRENT_SOURCE_DIR}/src/dict
    ${CMAKE_CURRENT_SOURCE_DIR}/src/capture
    ${CMAKE_CURRENT_SOURCE_DIR}/src/packet
    ${CMAKE_CURRENT_SOURCE_DIR}/src/online
    ${CMAKE_CURRENT_SOURCE_DIR}/src/utils
)


target_link_libraries(wificracker_lib PUBLIC Qt6::Quick)

# 更新日志：随程序打包，"帮助 → 更新日志"对话框直接渲染这份 md。
#
# 资源要注册进**每个**可执行文件，不能挂在 wificracker_lib 上：资源初始化靠的是目标内
# 的全局构造函数，静态库里的资源不会自动被链接进最终 exe（实测主程序与 QML 测试
# 进程都读不到 :/CHANGELOG.md）。所以主程序（此处）与测试程序（tests/CMakeLists.txt）
# 各自注册一次，BASE 相同 → 两边都是 :/CHANGELOG.md，QML 侧无需区分。
# 三个容易踩的细节：
#   1. FILES 里的路径必须**相对当前目录**（绝对路径 Qt 直接报错，除非另设
#      QT_RESOURCE_ALIAS），所以 tests/ 下那份写的是 ../CHANGELOG.md。
#   2. 别用 ALIAS：ALIAS 只替换**文件名**，源目录层级仍会保留。想让路径与源目录无关要用 BASE。
#   3. 输出名要区分：Qt 按输出名生成 qrc_<name>.cpp，同名会撞同一条生成路径。
set(WIFICRACKER_CHANGELOG_RES PREFIX "/" BASE "${CMAKE_SOURCE_DIR}")


qt_add_executable(WifiCracker main.cpp assets/app.rc)
qt_add_resources(WifiCracker "wificracker_changelog_app"
    ${WIFICRACKER_CHANGELOG_RES}
    FILES CHANGELOG.md
)
target_link_libraries(WifiCracker PRIVATE wificracker_lib wificracker_libplugin)
target_compile_definitions(WifiCracker PRIVATE WIFICRACKER_VERSION="${PROJECT_VERSION}")

# 无边框窗口 DWM 系统阴影（main.cpp 的 enableDwmWindowShadow）：dwmapi + Win32 缺一不可
if(WIN32)
    target_link_libraries(WifiCracker PRIVATE dwmapi)
endif()

# 强制 GUI 子系统（无控制台黑窗口）
set_target_properties(WifiCracker PROPERTIES WIN32_EXECUTABLE TRUE)

# 应用图标（窗口/资源；exe 自带的 PE 图标由 assets/app.rc 提供）
# 用 BASE 把资源路径钉成 :/app.ico（main.cpp 里写的就是这个），不随源文件挪动而变。
# 别用 ALIAS —— 它只替换文件名，`FILES assets/app.ico` 会注册成 :/assets/app.ico，
# 与代码里的路径对不上，QIcon 静默变空（窗口/任务栏图标就没了，且不报任何错）。
set(WIFICRACKER_ICON_RES PREFIX "/" BASE "${CMAKE_CURRENT_SOURCE_DIR}/assets")


qt_add_resources(WifiCracker "wificracker_icons"
    ${WIFICRACKER_ICON_RES}
    FILES assets/app.ico
)

# windres/llvm-windres 以构建目录为 CWD 编译 .rc，需 -I 定位 app.ico
if(WIN32)
    target_compile_options(WifiCracker PRIVATE
        "$<$<COMPILE_LANGUAGE:RC>:-I${CMAKE_SOURCE_DIR}/assets>"
    )
endif()

# 按编译器 + 构建类型将二进制输出到 app/<工具链>/<构建类型>/ 目录
# 使用 CACHE INTERNAL 使子目录 (tests/) 也能访问同一变量
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    set(_app_toolchain "mingw")
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    set(_app_toolchain "clang")
else()
    set(_app_toolchain "other")
endif()

if(CMAKE_BUILD_TYPE)
    string(TOLOWER "${CMAKE_BUILD_TYPE}" _app_build_type)
else()
    set(_app_build_type "default")
endif()

set(APP_BIN_DIR "${CMAKE_SOURCE_DIR}/app/${_app_toolchain}/${_app_build_type}" CACHE INTERNAL "所有可执行文件统一输出目录")

set_target_properties(WifiCracker PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${APP_BIN_DIR}"
)

# 构建完成时，自动将 tools/ 外部工具与 defaults/ 默认资源同步到二进制目录
add_custom_command(TARGET WifiCracker POST_BUILD
    COMMAND ${CMAKE_COMMAND}
        -DSRC_ROOT="${CMAKE_SOURCE_DIR}"
        -DAPP_BIN_DIR="${APP_BIN_DIR}"
        -P "${CMAKE_SOURCE_DIR}/cmake/DeployAssets.cmake"
    COMMENT "Deploying tools and default assets to ${APP_BIN_DIR}"
    VERBATIM
)

# ---------------------------------------------------------------------------
# 部署/打包（独立 target，不随构建执行）：
#   ninja deploy   → 复制 Qt DLL + 编译器运行时 DLL 到输出目录
# 日常开发运行不需要部署：用 .vscode/launch.json 的环境变量 PATH 即可
# ---------------------------------------------------------------------------
if(WIN32)
    # 定位 windeployqt（与 Qt 库同目录）
    get_target_property(_qt_bin_dir Qt6::Core IMPORTED_LOCATION)
    get_filename_component(_qt_bin_dir "${_qt_bin_dir}" DIRECTORY)
    find_program(WINDEPLOYQT_EXECUTABLE
        NAMES windeployqt.exe
        HINTS "${_qt_bin_dir}"
        REQUIRED
    )

    # 编译器运行时 DLL 目录（MinGW: libstdc++/libgcc/libwinpthread；Clang: libc++/libunwind）
    get_filename_component(_compiler_bin_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)

    # 按编译器选择需要复制的运行时 DLL（只复制存在的文件）
    set(_runtime_dlls)
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        foreach(_dll libstdc++-6.dll libgcc_s_seh-1.dll libwinpthread-1.dll)
            if(EXISTS "${_compiler_bin_dir}/${_dll}")
                list(APPEND _runtime_dlls "${_compiler_bin_dir}/${_dll}")
            endif()
        endforeach()
    elseif(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        foreach(_dll libc++.dll libunwind.dll libwinpthread-1.dll)
            if(EXISTS "${_compiler_bin_dir}/${_dll}")
                list(APPEND _runtime_dlls "${_compiler_bin_dir}/${_dll}")
            endif()
        endforeach()
    endif()

    # 独立 deploy target：ninja deploy
    # --qmldir 指定 QML 源码目录，windeployqt 才会复制 QtQuick/Controls 等 QML 模块
    add_custom_target(deploy
        COMMAND "${WINDEPLOYQT_EXECUTABLE}" --no-translations --no-system-d3d-compiler --no-opengl-sw --no-compiler-runtime --qmldir "${CMAKE_SOURCE_DIR}" "$<TARGET_FILE:WifiCracker>"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_runtime_dlls} "$<TARGET_FILE_DIR:WifiCracker>"
        COMMAND ${CMAKE_COMMAND}
            -DSRC_ROOT="${CMAKE_SOURCE_DIR}"
            -DAPP_BIN_DIR="${APP_BIN_DIR}"
            -P "${CMAKE_SOURCE_DIR}/cmake/DeployAssets.cmake"
        COMMENT "Deploying Qt runtime DLLs, tools, and default assets to ${APP_BIN_DIR}"
        DEPENDS WifiCracker
        VERBATIM
    )
endif()

# ---------------------------------------------------------------------------
# 测试
# ---------------------------------------------------------------------------
find_package(Qt6 REQUIRED COMPONENTS QuickTest)
enable_testing()
add_subdirectory(tests)
