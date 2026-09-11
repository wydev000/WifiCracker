cmake_minimum_required(VERSION 3.16)

project(WifiTools
    VERSION 0.1.0
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 6.11 REQUIRED COMPONENTS Quick)

qt_standard_project_setup(REQUIRES 6.11)

qt_add_executable(wifitools main.cpp)

qt_add_qml_module(wifitools
    URI WifiTools
    QML_FILES
        Main.qml
)

target_link_libraries(wifitools PRIVATE Qt6::Quick)

# 按编译器 + 构建类型将二进制输出到 app/<工具链>/<构建类型>/ 目录
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    set(APP_BIN_DIR "${CMAKE_SOURCE_DIR}/app/mingw")
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    set(APP_BIN_DIR "${CMAKE_SOURCE_DIR}/app/clang")
else()
    set(APP_BIN_DIR "${CMAKE_SOURCE_DIR}/app/other")
endif()

if(CMAKE_BUILD_TYPE)
    string(TOLOWER "${CMAKE_BUILD_TYPE}" APP_BUILD_TYPE)
    set(APP_BIN_DIR "${APP_BIN_DIR}/${APP_BUILD_TYPE}")
endif()

set_target_properties(wifitools PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${APP_BIN_DIR}"
)
