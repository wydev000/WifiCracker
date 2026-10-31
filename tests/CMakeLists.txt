find_package(Qt6 REQUIRED COMPONENTS Test)

# 获取 Qt DLL 目录和编译器运行时 DLL 目录，用于测试运行时 PATH
get_target_property(_qt_core_location Qt6::Core IMPORTED_LOCATION)
get_filename_component(_qt_bin_dir "${_qt_core_location}" DIRECTORY)
get_filename_component(_compiler_bin_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)

# 测试运行时的 PATH：编译器运行时 DLL 目录必须放在 Qt bin 目录之前！
# 原因：Qt 自带的 libc++.dll/libunwind.dll 与 LLVM-MinGW 22.1.7 版本不匹配，
# 若先加载 Qt 的旧版 libc++.dll，会报 "无法定位程序入口点" (0xC0000139)。
#
# 注意：不能用 set_tests_properties 的 ENVIRONMENT 属性设置 PATH，
# 因为 CTest 会把分号拆成多个环境变量导致 DLL 找不到 (0xC0000135)。
# 改用 cmake -E env 包装测试命令。
get_filename_component(_qt_plugins_dir "${_qt_bin_dir}/../plugins" ABSOLUTE)
# 注意：CMake 中引号内的分号会被当作 list 分隔符，必须转义，
# 否则 PATH 会被拆成多个参数导致 DLL 找不到 (0xC0000135)。
set(_test_path "${_compiler_bin_dir};${_qt_bin_dir};$ENV{PATH}")
string(REPLACE ";" "\\;" _test_path_escaped "${_test_path}")
# 防护：若上面的命令被误注释掉（例如源码文件编码损坏导致丢行），
# CTest 不会报错，只会让所有测试在空 PATH 下静默崩溃，必须在这里响亮失败。
if(NOT _test_path_escaped)
    message(FATAL_ERROR "tests/CMakeLists.txt: test env PATH is empty - the PATH setup commands were lost")
endif()
if(NOT _qt_plugins_dir)
    message(FATAL_ERROR "tests/CMakeLists.txt: QT_PLUGIN_PATH is empty - the plugin dir setup commands were lost")
endif()
# 测试临时目录统一放在构建目录下：X 盘启动的进程写系统 Temp 会被 OS 拒绝
# （err=5；实测同 exe 拷到 C 盘即过），必须重定向 TEMP/TMP。
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/tmp")
set(_test_env
    "PATH=${_test_path_escaped}"
    "QT_PLUGIN_PATH=${_qt_plugins_dir}"
    "TEMP=${CMAKE_CURRENT_BINARY_DIR}/tmp"
    "TMP=${CMAKE_CURRENT_BINARY_DIR}/tmp"
)

# 测试程序统一输出到 app/ 目录，与主程序共用同一环境
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${APP_BIN_DIR}")

# Helper: add a Qt test target
function(wificracker_add_test TEST_NAME TEST_SOURCE)
    add_executable(${TEST_NAME} ${TEST_SOURCE})
    target_link_libraries(${TEST_NAME} PRIVATE
        Qt6::Test
        wificracker_lib
    )
    # QT_TESTCASE_SOURCEDIR：test_netsh_output / test_online_scanner 经它读
    # tests/data 下的真机 golden。Qt 的 plain add_executable 不会自动定义，
    # 此处显式钉到 tests/ 源码目录（与 WORKING_DIRECTORY 解耦：工作目录是仓库根）。
    target_compile_definitions(${TEST_NAME} PRIVATE
        QT_TESTCASE_SOURCEDIR="${CMAKE_CURRENT_SOURCE_DIR}"
    )
    add_test(NAME ${TEST_NAME}
        COMMAND ${CMAKE_COMMAND} -E env ${_test_env} $<TARGET_FILE:${TEST_NAME}>
    )
    set_tests_properties(${TEST_NAME} PROPERTIES
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    )
endfunction()

wificracker_add_test(test_crypto          test_crypto.cpp)
wificracker_add_test(test_hc22000_parser  test_hc22000_parser.cpp)
wificracker_add_test(test_essid_decoder   test_essid_decoder.cpp)
wificracker_add_test(test_quality         test_quality.cpp)
wificracker_add_test(test_merger          test_merger.cpp)
wificracker_add_test(test_potfile_parser  test_potfile_parser.cpp)
wificracker_add_test(test_potfile_exporter test_potfile_exporter.cpp)
wificracker_add_test(test_cracked_list_parser test_cracked_list_parser.cpp)
wificracker_add_test(test_ranap_excluder  test_ranap_excluder.cpp)
wificracker_add_test(test_ranap_list_model test_ranap_list_model.cpp)
wificracker_add_test(test_wifi_list_model  test_wifi_list_model.cpp)
wificracker_add_test(test_crack_target_tree_model test_crack_target_tree_model.cpp)
wificracker_add_test(test_dictionary_loader test_dictionary_loader.cpp)
wificracker_add_test(test_dictionary_list_model test_dictionary_list_model.cpp)
wificracker_add_test(test_app_config      test_app_config.cpp)
wificracker_add_test(test_hashcat_run     test_hashcat_run.cpp)
wificracker_add_test(test_encoding        test_encoding.cpp)
wificracker_add_test(test_output_framer   test_output_framer.cpp)
wificracker_add_test(test_dict_line_io    test_dict_line_io.cpp)
wificracker_add_test(test_dict_dedup      test_dict_dedup.cpp)
wificracker_add_test(test_dict_io         test_dict_io.cpp)
wificracker_add_test(test_dict_text       test_dict_text.cpp)
wificracker_add_test(test_dict_filter     test_dict_filter.cpp)
wificracker_add_test(test_dict_merge      test_dict_merge.cpp)
wificracker_add_test(test_dict_split      test_dict_split.cpp)
wificracker_add_test(test_dict_runner     test_dict_runner.cpp)
wificracker_add_test(test_pcap_reader     test_pcap_reader.cpp)
wificracker_add_test(test_packet_convert  test_packet_convert.cpp)
wificracker_add_test(test_packet_filter   test_packet_filter.cpp)
wificracker_add_test(test_online_profile_xml test_online_profile_xml.cpp)
wificracker_add_test(test_netsh_output      test_netsh_output.cpp)
wificracker_add_test(test_online_state test_online_state.cpp)
wificracker_add_test(test_online_profile_guard test_online_profile_guard.cpp)
wificracker_add_test(test_netsh_client       test_netsh_client.cpp)
wificracker_add_test(test_online_scanner     test_online_scanner.cpp)
wificracker_add_test(test_online_guess_runner test_online_guess_runner.cpp)
wificracker_add_test(test_online_models     test_online_models.cpp)
wificracker_add_test(test_online_scan_bridge test_online_scan_bridge.cpp)
wificracker_add_test(test_rest_timer       test_rest_timer.cpp)
wificracker_add_test(test_system_power     test_system_power.cpp)
wificracker_add_test(test_system_display   test_system_display.cpp)


# 资源路径回归测试：把代码里引用的两条资源都注册进这个测试进程（策略变量与主程序
# 那两份一致，故进程内路径相同），否则测不到"代码写的路径"与"实际注册的路径"是否一致。
# ⚠️ 任何链接 wificracker_lib 且会用 AppInfo 的可执行文件都得注册 :/CHANGELOG.md
# （资源初始化靠目标内全局构造函数，静态库不携带）——这里就是一份活文档。
# 策略变量在根 CMakeLists.txt 定义；输出名要区分（同名撞同一路径生成文件）。
wificracker_add_test(test_resources       test_resources.cpp)
qt_add_resources(test_resources "wificracker_icons_test"
    ${WIFICRACKER_ICON_RES}
    FILES ../assets/app.ico
)
qt_add_resources(test_resources "wificracker_changelog_res_test"
    ${WIFICRACKER_CHANGELOG_RES}
    FILES ../CHANGELOG.md
)

# ---------------------------------------------------------------------------
# QML 测试（Qt Quick Test — C++ harness）
# ---------------------------------------------------------------------------
# 同主程序：更新日志资源必须注册进测试进程，否则 QML 用例读不到 :/CHANGELOG.md
# （静态库里的资源不会自动链接进 exe，见根 CMakeLists.txt 的说明）。
# 策略变量 WIFICRACKER_CHANGELOG_RES（PREFIX + BASE）与主程序那份一致，故进程内资源
# 路径相同；只有 FILES 要按本目录写成 ../CHANGELOG.md。输出名要区分（撞同名生成文件）。
qt_add_executable(WifiCrackerTest main.cpp)
qt_add_resources(WifiCrackerTest "wificracker_changelog_test"
    ${WIFICRACKER_CHANGELOG_RES}
    FILES ../CHANGELOG.md
)
# 图标同理：标题栏左侧的 appIcon 用 :/app.ico 加载（路径与主程序那份一致），
# 不注册进测试进程时 QML 里 Image.status 恒为 Null，冒烟测试就验不到"图标真的画出来了"。
qt_add_resources(WifiCrackerTest "wificracker_icons_test"
    ${WIFICRACKER_ICON_RES}
    FILES ../assets/app.ico
)

target_compile_definitions(WifiCrackerTest PRIVATE
    QUICK_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    # 测试临时文件统一放在构建目录下，避免污染源码目录
    QUICK_TEST_TMP_DIR="${CMAKE_CURRENT_BINARY_DIR}/tmp"
    # 与主程序同源：QML 侧读 Qt.application.version，主窗口标题/关于/更新日志对话框
    # 都依赖它，测试里也必须是真实版本号而不是空串
    WIFICRACKER_VERSION="${PROJECT_VERSION}"
)

target_link_libraries(WifiCrackerTest PRIVATE
    Qt6::Gui
    Qt6::QuickTest
    wificracker_lib
    wificracker_libplugin
)

target_include_directories(WifiCrackerTest PRIVATE "${CMAKE_SOURCE_DIR}")

add_test(NAME WifiCrackerTest
    COMMAND ${CMAKE_COMMAND} -E env ${_test_env} $<TARGET_FILE:WifiCrackerTest> -platform offscreen
)
set_tests_properties(WifiCrackerTest PROPERTIES
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
)
