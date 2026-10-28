# cmake/DeployAssets.cmake
# 统一在构建后或打包前把根目录 tools/ 与 defaults/ 以及 third_party/vcredist 部署到二进制输出目录

if(NOT DEFINED SRC_ROOT)
    get_filename_component(SRC_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
endif()

if(NOT DEFINED APP_BIN_DIR)
    message(FATAL_ERROR "APP_BIN_DIR is required")
endif()

file(TO_CMAKE_PATH "${SRC_ROOT}" SRC_ROOT)
file(TO_CMAKE_PATH "${APP_BIN_DIR}" APP_BIN_DIR)

# 1. 同步 defaults/ 默认资源目录到二进制目录
set(_src_defaults "${SRC_ROOT}/defaults")
set(_dst_defaults "${APP_BIN_DIR}/defaults")

if(EXISTS "${_src_defaults}")
    if(CMAKE_HOST_WIN32)
        file(TO_NATIVE_PATH "${_src_defaults}" _native_src_defaults)
        file(TO_NATIVE_PATH "${_dst_defaults}" _native_dst_defaults)
        execute_process(
            COMMAND robocopy "${_native_src_defaults}" "${_native_dst_defaults}" /E /XO /NP /NFL /NDL /NJH /NJS
            RESULT_VARIABLE _def_res
        )
        if(_def_res GREATER_EQUAL 8)
            message(FATAL_ERROR "robocopy defaults failed with exit code ${_def_res}")
        endif()
    else()
        execute_process(
            COMMAND "${CMAKE_COMMAND}" -E copy_directory "${_src_defaults}" "${_dst_defaults}"
        )
    endif()
endif()

# 2. 同步 tools/ 外部工具目录
set(_src_tools "${SRC_ROOT}/tools")
set(_dst_tools "${APP_BIN_DIR}/tools")

if(EXISTS "${_src_tools}")
    if(CMAKE_HOST_WIN32)
        # Windows: 使用 robocopy 增量镜像同步 (/E /XO)，耗时 < 100ms
        # robocopy 退出码: 0-7 均代表成功 (0=无变化, 1=有文件复制, 2=有额外文件等), >=8 代表错误
        file(TO_NATIVE_PATH "${_src_tools}" _native_src_tools)
        file(TO_NATIVE_PATH "${_dst_tools}" _native_dst_tools)
        execute_process(
            COMMAND robocopy "${_native_src_tools}" "${_native_dst_tools}" /E /XO /NP /NFL /NDL /NJH /NJS
            RESULT_VARIABLE _robo_res
        )
        if(_robo_res GREATER_EQUAL 8)
            message(FATAL_ERROR "robocopy tools failed with exit code ${_robo_res}")
        endif()
    else()
        execute_process(
            COMMAND "${CMAKE_COMMAND}" -E copy_directory "${_src_tools}" "${_dst_tools}"
        )
    endif()
endif()

# 3. 部署 PoCL 依赖的 MSVC 运行库 (third_party/vcredist/*.dll -> tools/pocl/bin/)
set(_src_vcredist "${SRC_ROOT}/third_party/vcredist")
set(_dst_pocl_bin "${APP_BIN_DIR}/tools/pocl/bin")

if(EXISTS "${_src_vcredist}" AND EXISTS "${_dst_pocl_bin}")
    foreach(_dll msvcp140.dll vcruntime140.dll vcruntime140_1.dll)
        set(_src_dll "${_src_vcredist}/${_dll}")
        set(_dst_dll "${_dst_pocl_bin}/${_dll}")
        if(EXISTS "${_src_dll}")
            execute_process(
                COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${_src_dll}" "${_dst_dll}"
            )
        endif()
    endforeach()
endif()
