# SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
# 文件路径: cmake/RtxFfmpegStatic.cmake
# 功能说明: CineRTX FFmpeg 全量静态内联供应链、Git Submodule 自动化闭环构建与 rtx::ffmpeg_static 靶标定义
#
# 设计哲学 (KISS 与奥卡姆剃刀原则):
#   1. 彻底废除外部路径变量: 源码由 Git Submodule (third_party/ffmpeg) 严格锚定，
#      编译产物输出至 ${CMAKE_BINARY_DIR}/external/ffmpeg-static，完全随构建目录生命周期自闭环管理。
#   2. 零配置开箱即用 (Out-Of-The-Box): 无论是 MSVC、GCC 还是 Clang，直接运行:
#        mkdir build && cmake -B build -S . -DCMAKE_BUILD_TYPE=RelWithDebInfo && cmake --build build --config RelWithDebInfo -j
#      即可一键全自动化编译成功。
#   3. 手术刀级裁剪 + 导入桩防伪熔断 (Gate 3.0):
#      - 编译期硬性校验静态库真实体积 (avformat/avcodec 均 > 450 KB)，杜绝 DLL 动态导入桩；
#      - 若未初始化 submodule，CMake 自动执行拉取；若未构建静态库，CMake 在配置阶段自动触发编译。

include_guard(GLOBAL)

set(_ffmpeg_submodule_dir "${CMAKE_CURRENT_SOURCE_DIR}/third_party/ffmpeg")
set(_rtx_shared_ext_dir "${CMAKE_CURRENT_SOURCE_DIR}/.vs/build/external")
if(RTX_ZIG_EXECUTABLE OR (WIN32 AND NOT MSVC))
    set(_ffmpeg_dist_dir "${_rtx_shared_ext_dir}/ffmpeg-static-zig")
else()
    set(_ffmpeg_dist_dir "${_rtx_shared_ext_dir}/ffmpeg-static")
endif()
set(_ffmpeg_build_dir "${CMAKE_BINARY_DIR}/external/ffmpeg-build")
set(_ffmpeg_scripts_dir "${CMAKE_BINARY_DIR}/external/ffmpeg-scripts")
set(_ffmpeg_inc_dir "${_ffmpeg_dist_dir}/include")
set(_ffmpeg_lib_dir "${_ffmpeg_dist_dir}/lib")
include("${CMAKE_CURRENT_LIST_DIR}/RtxFfmpegScriptMsvc.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/RtxFfmpegScriptZig.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/RtxFfmpegScriptBat.cmake")

# ---------------------------------------------------------------------------
# 施工项 A-1: 零宿主前置假设 —— nasm / make 就地拉取与沙箱化
#
# 所有物料统一收敛于 .vs/build/external 之下 (download/ 存放归档,
# tools/<name>/ 存放解压树)，与根目录 build.bat 及 CMakeLists.txt 的
# RTX_EXTERNAL_DIR 完全一致并互相复用归档。
# ---------------------------------------------------------------------------

# Pinned artifacts (SHA256 verified against live downloads, 2026-10):
#   NASM 2.16.03 win64 —— nasm.us 官方权威源。
#   注意: NASM 官方 GitHub 仓库 (netwide-assembler/nasm) 不发布任何 Release
#   资产 (已实测 404 / releases 页面为空)，故不存在可校验的官方 GitHub 容灾
#   镜像；此处不硬编码任何未经验证的猜测 URL。
set(_rtx_nasm_url "https://www.nasm.us/pub/nasm/releasebuilds/2.16.03/win64/nasm-2.16.03-win64.zip")
set(_rtx_nasm_sha "3ee4782247bcb874378d02f7eab4e294a84d3d15f3f6ee2de2f47a46aa7226e6")
#   GNU Make 4.4.1 —— ezwinports (GNU 官方 Windows 移植维护者 Eli Zaretskii
#   发布的独立便携版, SourceForge 官方项目页, 实测 200 且可执行)。
set(_rtx_make_url "https://downloads.sourceforge.net/project/ezwinports/make-4.4.1-without-guile-w32-bin.zip")
set(_rtx_make_sha "fb66a02b530f7466f6222ce53c0b602c5288e601547a034e4156a512dd895ee7")

if(NOT EXISTS "${_ffmpeg_submodule_dir}/configure")
# 1. 确保 Git Submodule 源码已就绪
    find_package(Git QUIET)
    if(GIT_FOUND)
        message(STATUS "[CineRTX] Initializing FFmpeg submodule at third_party/ffmpeg...")
        execute_process(
            COMMAND ${GIT_EXECUTABLE} submodule update --init --recursive third_party/ffmpeg
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            RESULT_VARIABLE _submod_res
        )
        if(NOT _submod_res EQUAL 0 OR NOT EXISTS "${_ffmpeg_submodule_dir}/configure")
            message(FATAL_ERROR
                "[CineRTX] Failed to checkout third_party/ffmpeg submodule.\n"
                "Please run 'git submodule update --init --recursive third_party/ffmpeg' manually.")
        endif()
    else()
        message(FATAL_ERROR
            "[CineRTX] FFmpeg source tree not found at ${_ffmpeg_submodule_dir} and git executable is not available.")
    endif()
endif()

set(_need_build_ffmpeg FALSE)
# 2. 检查静态物料是否已构建且合规
set(_required_ffmpeg_libs avformat avcodec avutil swresample)

if(NOT EXISTS "${_ffmpeg_lib_dir}/.rtx-static-crt")
# CRT provenance gate.  The product is linked with the static CRT (/MT);
# FFmpeg archives built with /MD carry /DEFAULTLIB:MSVCRT and unresolved
# __imp_* references that the linker cannot satisfy from libucrt.lib.  The
# stamp is written only after a successful build of the current supply
# chain, so an existing build tree populated by the old /MD recipe is
# rebuilt once instead of being silently reused.
        set(_need_build_ffmpeg TRUE)
    endif()

    foreach(_lib_name IN LISTS _required_ffmpeg_libs)
        set(_lib_file "${_ffmpeg_lib_dir}/${_lib_name}.lib")
        if(NOT EXISTS "${_lib_file}")
            set(_lib_file "${_ffmpeg_lib_dir}/lib${_lib_name}.a")
        endif()
        if(NOT EXISTS "${_lib_file}")
            set(_need_build_ffmpeg TRUE)
            break()
        endif()

        if(_lib_name STREQUAL "avformat" OR _lib_name STREQUAL "avcodec")
# 核心防伪熔断：动态库导入桩仅 ~130 KB，真静态归档库必 > 450 KB
            file(SIZE "${_lib_file}" _lib_size_bytes)
            if(_lib_size_bytes LESS 450000)
                set(_need_build_ffmpeg TRUE)
                break()
            endif()
        endif()
    endforeach()

    if(NOT EXISTS "${_ffmpeg_inc_dir}/libavformat/avformat.h")
        set(_need_build_ffmpeg TRUE)
    endif()

    if(_need_build_ffmpeg)
# 3. 若尚未构建，自动触发本地手术刀级静态编译
        message(STATUS "[CineRTX-FFmpeg] Surgical static FFmpeg libraries not found or invalid in ${_ffmpeg_dist_dir}.")
        message(STATUS "[CineRTX-FFmpeg] Triggering automated surgical static build from third_party/ffmpeg...")

        find_program(NASM_EXE NAMES nasm.exe nasm)
# ---- 施工项 A-1: nasm / make 缺失时就地拉取便携版 ----
        if(NOT NASM_EXE)
            rtx_provision_tool(nasm "${_rtx_nasm_url}" "${_rtx_nasm_sha}" nasm.exe "${_rtx_shared_ext_dir}" _nasm_provisioned)
            if(_nasm_provisioned)
                set(NASM_EXE "${_nasm_provisioned}" CACHE FILEPATH "NASM x86 assembler" FORCE)
            else()
                message(FATAL_ERROR
                    "[CineRTX-Bootstrap] Failed to provision nasm.exe from ${_rtx_nasm_url}.\n"
                    "Note: NASM publishes no official GitHub Release mirror; check the "
                    "network or set HTTPS_PROXY/HTTP_PROXY before configuring.")
            endif()
        endif()
        get_filename_component(_nasm_dir "${NASM_EXE}" DIRECTORY)
        message(STATUS "[CineRTX-Bootstrap] nasm: ${NASM_EXE}")

        find_program(MAKE_EXE NAMES make.exe mingw32-make.exe)
        if(NOT MAKE_EXE)
            rtx_provision_tool(make "${_rtx_make_url}" "${_rtx_make_sha}" make.exe "${_rtx_shared_ext_dir}" _make_provisioned)
            if(_make_provisioned)
                set(MAKE_EXE "${_make_provisioned}" CACHE FILEPATH "GNU Make for FFmpeg" FORCE)
            else()
                message(FATAL_ERROR
                    "[CineRTX-Bootstrap] Failed to provision make.exe from ${_rtx_make_url}.")
            endif()
        endif()
        get_filename_component(_make_dir "${MAKE_EXE}" DIRECTORY)
        message(STATUS "[CineRTX-Bootstrap] make: ${MAKE_EXE}")

        set(_child_path "${_nasm_dir};${_make_dir};$ENV{PATH}")
# 局部 PATH 注入: 仅对本次子进程生效，绝不触碰系统 PATH。
# 注意: PATH 值含 ';' (CMake 列表分隔符)，必须以带引号的单一实参传递。
        set(_zig_env "")
        set(_rtx_zig_for_child "")
        if(RTX_ZIG_EXECUTABLE)
            set(_rtx_zig_for_child "${RTX_ZIG_EXECUTABLE}")
# CMake 已选定 Zig 工具链: FFmpeg 必须使用同一 ABI，即使当前环境
# (例如 Visual Studio 的 CMake 集成) 同时提供了 cl.exe。
        else()
            find_program(_cl_probe NAMES cl.exe cl)
            if(NOT _cl_probe)
                find_program(_zig_probe NAMES zig.exe zig)
                if(_zig_probe)
                    set(_rtx_zig_for_child "${_zig_probe}")
                endif()
            endif()
        endif()
        if(_rtx_zig_for_child)
            get_filename_component(_zig_dir "${_rtx_zig_for_child}" DIRECTORY)
            set(_child_path "${_zig_dir};${_child_path}")
            set(_zig_env "RTX_ZIG=${_rtx_zig_for_child}")
        endif()

        file(TO_CMAKE_PATH "${_ffmpeg_submodule_dir}" _src_path)
# 规范化转义 POSIX 风格路径供 bash 使用
        file(TO_CMAKE_PATH "${_ffmpeg_dist_dir}" _dist_path)
        file(TO_CMAKE_PATH "${_ffmpeg_build_dir}" _bld_path)

        file(MAKE_DIRECTORY "${_ffmpeg_scripts_dir}" "${_ffmpeg_build_dir}")
# Write helper scripts into _ffmpeg_scripts_dir (NEVER inside _ffmpeg_build_dir,
# because the build script executes `rm -rf "${BUILD_DIR}"` at startup!).
        rtx_ffmpeg_write_msvc_script("${_ffmpeg_scripts_dir}")
        rtx_ffmpeg_write_zig_script("${_ffmpeg_scripts_dir}")
        rtx_ffmpeg_write_bat_script("${_ffmpeg_scripts_dir}")
        set(_build_bat "${_ffmpeg_scripts_dir}/build_ffmpeg_static.bat")

        find_program(_rtx_bash_exe NAMES bash.exe
            PATHS
                "C:/Program Files/Git/bin"
                "C:/Program Files/Git/usr/bin"
                "$ENV{LOCALAPPDATA}/Programs/Git/bin"
                "C:/msys64/usr/bin"
            NO_DEFAULT_PATH)
        set(_bash_env "")
        if(_rtx_bash_exe)
            file(TO_NATIVE_PATH "${_rtx_bash_exe}" _rtx_bash_native)
            set(_bash_env "RTX_BASH=${_rtx_bash_native}")
        endif()

        execute_process(
            COMMAND "${CMAKE_COMMAND}" -E env "PATH=${_child_path}" ${_zig_env} ${_bash_env}
                    cmd /c call "${_build_bat}" "${_src_path}" "${_dist_path}" "${_bld_path}"
            WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
            RESULT_VARIABLE _build_res
        )

        if(NOT _build_res EQUAL 0)
            message(FATAL_ERROR
                "[CineRTX-FFmpeg] Automated surgical static build failed with exit code: ${_build_res}.\n"
                "MSVC path: ensure VS 2022/2026 toolset; bare-host path: ensure Git Bash and "
                "Zig 0.13 (NASM/make are auto-provisioned under external/tools/).\n"
                "If tool downloads are blocked, set HTTPS_PROXY and HTTP_PROXY before "
                "starting Visual Studio or CMake.")
        endif()

        file(WRITE "${_ffmpeg_lib_dir}/.rtx-static-crt"
            "static CRT supply chain verified\n")
    endif()
# The archives now match the product's /MT runtime; record that fact so
# the next configure can trust this prefix without rebuilding.

    if(NOT EXISTS "${_ffmpeg_inc_dir}/libavformat/avformat.h")
        message(FATAL_ERROR "[CineRTX-FFmpeg] Missing headers at ${_ffmpeg_inc_dir}/libavformat/avformat.h")
    endif()
# 4. 再次严密校验产物完整性与防伪门禁

    foreach(_lib_name IN LISTS _required_ffmpeg_libs)
        set(_lib_file "${_ffmpeg_lib_dir}/${_lib_name}.lib")
        if(NOT EXISTS "${_lib_file}")
            set(_lib_file "${_ffmpeg_lib_dir}/lib${_lib_name}.a")
        endif()
        if(NOT EXISTS "${_lib_file}")
            message(FATAL_ERROR "[CineRTX-FFmpeg] Missing required static archive: ${_ffmpeg_lib_dir}/${_lib_name}.lib")
        endif()

        if(_lib_name STREQUAL "avformat" OR _lib_name STREQUAL "avcodec")
            file(SIZE "${_lib_file}" _lib_size_bytes)
            if(_lib_size_bytes LESS 450000)
                message(FATAL_ERROR
                    "[CineRTX-ArchGuard] CRITICAL VIOLATION: '${_lib_file}' is only ${_lib_size_bytes} bytes (< 450 KB)!\n"
                    "This file is a dynamic DLL import stub, NOT a true static archive.")
            endif()
        endif()

        add_library(rtx::ffmpeg_${_lib_name} STATIC IMPORTED GLOBAL)
        set_target_properties(rtx::ffmpeg_${_lib_name} PROPERTIES
            IMPORTED_LOCATION "${_lib_file}"
            INTERFACE_INCLUDE_DIRECTORIES "${_ffmpeg_inc_dir}"
        )
    endforeach()

    add_library(rtx_ffmpeg_static INTERFACE)
    add_library(rtx::ffmpeg_static ALIAS rtx_ffmpeg_static)

# 声明统一聚合靶标 rtx::ffmpeg_static，严格遵循符号依赖拓扑顺序
    target_include_directories(rtx_ffmpeg_static SYSTEM INTERFACE "${_ffmpeg_inc_dir}")

    target_link_libraries(rtx_ffmpeg_static INTERFACE
        rtx::ffmpeg_avformat
        rtx::ffmpeg_avcodec
# 挂载四大静态库及 Win32 系统依赖库 (0 ws2_32.dll for Gate 4)
        rtx::ffmpeg_swresample
        rtx::ffmpeg_avutil
        bcrypt
        secur32
        shlwapi
        strmiids
        mfuuid
        ole32
        user32
    )

    if(MSVC)
        target_link_options(rtx_ffmpeg_static INTERFACE
            $<$<NOT:$<CONFIG:Debug>>:/OPT:REF /OPT:ICF>
        )
    endif()
