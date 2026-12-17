# SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
# Copyright (C) 2026 RTX Transcode Engine contributors
#
# Unified C++ toolchain selector, evaluated from CMakeLists.txt before
# project() (and, through cmake/toolchain-zig.cmake, from the zig-windows
# preset).  This is the single place where the compiler is chosen.
#
# Priority:
#   1. An explicit choice already made by the caller: CMAKE_CXX_COMPILER in
#      the cache (presets) or RTX_ZIG_EXECUTABLE / the RTX_ZIG environment.
#      A cached choice wins until the build directory is cleaned, which is
#      normal CMake cache semantics.
#   2. MSVC  (cl.exe on PATH - build.bat sets up the VS environment).
#   3. Clang (clang++/clang-cl on PATH; MSVC ABI when the MSVC environment is
#      present, which is what the NVIDIA SDK binaries require).
#   4. GCC   (g++/gcc on PATH).
#   5. Provisioned GCC: a pinned archive supplied through RTX_GCC_URL and
#      RTX_GCC_SHA256.  While both are unset the download is skipped (this
#      repository does not pin an unverified upstream archive).
#   6. Provisioned Zig 0.13.0: the portable last-resort kit, SHA-256 pinned.
#   7. Hard error with installation guidance.
#
# Only the compiler lives here.  The Ninja generator is provisioned by
# RtxBootstrap.cmake, and build.bat only supplies CMake itself.

get_filename_component(_rtx_repo_root "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)

# CMake re-includes toolchain files once per language/system detection pass.
if(_rtx_toolchain_done)
    return()
endif()
set(_rtx_toolchain_done TRUE)

include("${_rtx_repo_root}/cmake/RtxProvision.cmake")

set(_rtx_zig_version "0.13.0")
set(_rtx_zig_bootstrap_dir "${_rtx_repo_root}/.vs/build/external/tools/zig")
set(_rtx_zig_url "https://ziglang.org/download/0.13.0/zig-windows-x86_64-0.13.0.zip")
set(_rtx_zig_sha256 "d859994725ef9402381e557c60bb57497215682e355204d754ee3df75ee3c158")

# Pinned portable GCC: winlibs standalone mingw-w64 (GCC 16.2.0, UCRT,
# x86_64, posix threads).  The SHA-256 was verified against the upstream
# release digest.  Both values stay overridable from the command line.
if(NOT DEFINED RTX_GCC_URL)
    set(RTX_GCC_URL
        "https://github.com/brechtsanders/winlibs_mingw/releases/download/16.2.0posix-23.1.3-14.0.0-ucrt-r3/winlibs-x86_64-posix-seh-gcc-16.2.0-mingw-w64ucrt-14.0.0-r3.zip"
        CACHE STRING "Pinned GCC archive URL")
endif()
if(NOT DEFINED RTX_GCC_SHA256)
    set(RTX_GCC_SHA256 "3c69305081e4a647144339a936244fcf7d3d9e558319e1ad7be2cd2886d4b6a1"
        CACHE STRING "Pinned GCC archive SHA-256")
endif()

# mingw-w64 headers (GCC and Zig alike) lack the Windows SDK Minidump API
# declarations used by runtime_env.cpp.  This directory holds the minimal
# faithful shim and is searched only as a standard include, after every user
# -I, so MSVC builds with the real Windows SDK never see it.
macro(_rtx_add_mingw_compat)
    if(CMAKE_HOST_WIN32 AND EXISTS "${_rtx_repo_root}/cmake/mingw-compat/minidumpapiset.h")
        list(APPEND CMAKE_CXX_STANDARD_INCLUDE_DIRECTORIES
            "${_rtx_repo_root}/cmake/mingw-compat")
    endif()
endmacro()

# Locates zig.exe in the portable layout produced by an earlier bootstrap.
function(_rtx_zig_find_bootstrap out_var)
    foreach(_candidate
            "${_rtx_zig_bootstrap_dir}/zig.exe"
            "${_rtx_zig_bootstrap_dir}/zig-windows-x86_64-${_rtx_zig_version}/zig.exe")
        if(EXISTS "${_candidate}")
            set(${out_var} "${_candidate}" PARENT_SCOPE)
            return()
        endif()
    endforeach()
    if(EXISTS "${_rtx_zig_bootstrap_dir}")
        file(GLOB _zig_executables "${_rtx_zig_bootstrap_dir}/*/zig.exe")
        if(_zig_executables)
            list(GET _zig_executables 0 _zig_executable)
            set(${out_var} "${_zig_executable}" PARENT_SCOPE)
        endif()
    endif()
endfunction()

# Locates the lld linker for GCC builds.  GNU ld mishandles the COMDAT
# sections of the MSVC-built vendor archives (nvsdk_ngx_s.lib), so the MinGW
# link path requires lld.  A directory containing `ld.exe` (lld) is passed to
# the GCC driver with -B; RTX_LLD_DIR overrides the default location.
macro(_rtx_gcc_finish)
    if(NOT DEFINED RTX_LLD_DIR AND EXISTS "${_rtx_repo_root}/.vs/build/external/tools/lld-bin/ld.exe")
        set(RTX_LLD_DIR "${_rtx_repo_root}/.vs/build/external/tools/lld-bin")
    endif()
    if(DEFINED RTX_LLD_DIR AND EXISTS "${RTX_LLD_DIR}/ld.exe")
        foreach(_flags CMAKE_EXE_LINKER_FLAGS CMAKE_SHARED_LINKER_FLAGS CMAKE_MODULE_LINKER_FLAGS)
            set(${_flags} "${${_flags}} -B${RTX_LLD_DIR}" CACHE STRING "" FORCE)
        endforeach()
        message(STATUS "[CineRTX-Toolchain] Using lld from '${RTX_LLD_DIR}'.")
    else()
        message(STATUS
            "[CineRTX-Toolchain] lld not found; the NGX bridge link needs it "
            "(pass -DRTX_LLD_DIR=<dir containing ld.exe>).")
    endif()
endmacro()

# ---------------------------------------------------------------------------
# 1. Explicit choice already provided.
# ---------------------------------------------------------------------------
if(CMAKE_CXX_COMPILER)
    message(STATUS
        "[CineRTX-Toolchain] CMAKE_CXX_COMPILER is already set "
        "('${CMAKE_CXX_COMPILER}'); keeping the explicit choice.")
    return()
endif()

# An explicit Zig path that has since disappeared falls through instead of
# failing the configure.
if(RTX_ZIG_EXECUTABLE AND NOT EXISTS "${RTX_ZIG_EXECUTABLE}")
    message(STATUS
        "[CineRTX-Toolchain] Ignoring RTX_ZIG_EXECUTABLE='${RTX_ZIG_EXECUTABLE}' "
        "(the path no longer exists).")
    unset(RTX_ZIG_EXECUTABLE)
    unset(RTX_ZIG_EXECUTABLE CACHE)
endif()
if(NOT RTX_ZIG_EXECUTABLE AND DEFINED ENV{RTX_ZIG})
    if(EXISTS "$ENV{RTX_ZIG}")
        set(RTX_ZIG_EXECUTABLE "$ENV{RTX_ZIG}")
    else()
        message(WARNING
            "RTX_ZIG is set to '$ENV{RTX_ZIG}', which does not exist; ignoring it.")
    endif()
endif()

# ---------------------------------------------------------------------------
# 2. MSVC
# ---------------------------------------------------------------------------
if(NOT RTX_ZIG_EXECUTABLE)
    find_program(_rtx_cl NAMES cl)
    if(_rtx_cl)
        message(STATUS "[CineRTX-Toolchain] MSVC '${_rtx_cl}' found (priority: MSVC).")
        set(CMAKE_CXX_COMPILER "${_rtx_cl}")
        return()
    endif()
endif()

# ---------------------------------------------------------------------------
# 3. Clang
# ---------------------------------------------------------------------------
if(NOT RTX_ZIG_EXECUTABLE)
    find_program(_rtx_clang NAMES clang++ clang-cl)
    if(_rtx_clang)
        message(STATUS "[CineRTX-Toolchain] Clang '${_rtx_clang}' found (priority: Clang).")
        set(CMAKE_CXX_COMPILER "${_rtx_clang}")
        return()
    endif()
endif()

# ---------------------------------------------------------------------------
# 4. GCC
# ---------------------------------------------------------------------------
if(NOT RTX_ZIG_EXECUTABLE)
    find_program(_rtx_gcc NAMES g++ gcc)
    if(_rtx_gcc)
        message(STATUS "[CineRTX-Toolchain] GCC '${_rtx_gcc}' found (priority: GCC).")
        set(CMAKE_CXX_COMPILER "${_rtx_gcc}")
        _rtx_add_mingw_compat()
        _rtx_gcc_finish()
        return()
    endif()
endif()

# ---------------------------------------------------------------------------
# 5. Provisioned GCC (only when a pinned archive is configured).
# ---------------------------------------------------------------------------
if(NOT RTX_ZIG_EXECUTABLE)
    if(RTX_GCC_URL AND RTX_GCC_SHA256)
        message(STATUS "[CineRTX-Toolchain] No local GCC; provisioning from ${RTX_GCC_URL} ...")
        rtx_provision_tool(gcc
            "${RTX_GCC_URL}"
            "${RTX_GCC_SHA256}"
            g++.exe
            "${_rtx_repo_root}/.vs/build/external"
            _rtx_gcc_exe)
        if(_rtx_gcc_exe)
            message(STATUS "[CineRTX-Toolchain] Provisioned GCC '${_rtx_gcc_exe}'.")
            set(CMAKE_CXX_COMPILER "${_rtx_gcc_exe}")
            _rtx_add_mingw_compat()
            _rtx_gcc_finish()
            return()
        endif()
        message(STATUS
            "[CineRTX-Toolchain] GCC provisioning failed; falling back to the Zig kit.")
    else()
        message(STATUS
            "[CineRTX-Toolchain] No local GCC and no pinned GCC archive "
            "(RTX_GCC_URL/RTX_GCC_SHA256 unset); trying the Zig kit.")
    endif()
endif()

# ---------------------------------------------------------------------------
# 6. Zig (clang) portable kit: explicit path, earlier kit, PATH, download.
# ---------------------------------------------------------------------------
if(NOT RTX_ZIG_EXECUTABLE)
    _rtx_zig_find_bootstrap(_rtx_bootstrapped_zig)
    if(_rtx_bootstrapped_zig)
        set(RTX_ZIG_EXECUTABLE "${_rtx_bootstrapped_zig}")
    endif()
endif()
if(NOT RTX_ZIG_EXECUTABLE)
    find_program(RTX_ZIG_EXECUTABLE NAMES zig)
endif()
if(NOT RTX_ZIG_EXECUTABLE AND CMAKE_HOST_WIN32)
    message(STATUS
        "[CineRTX-Toolchain] No C++ compiler found; downloading portable Zig "
        "${_rtx_zig_version} (one-time, SHA-256 pinned) ...")
    rtx_provision_tool(zig
        "${_rtx_zig_url}"
        "${_rtx_zig_sha256}"
        zig.exe
        "${_rtx_repo_root}/.vs/build/external"
        _rtx_provisioned_zig)
    if(_rtx_provisioned_zig)
        set(RTX_ZIG_EXECUTABLE "${_rtx_provisioned_zig}")
    endif()
endif()

if(NOT RTX_ZIG_EXECUTABLE OR NOT EXISTS "${RTX_ZIG_EXECUTABLE}")
    message(FATAL_ERROR
        "No C++ compiler was found (MSVC, GCC) and the portable Zig fallback is unavailable.\n"
        "  - Install MSVC, Clang or GCC and configure again, or\n"
        "  - pass -DRTX_GCC_URL/-DRTX_GCC_SHA256 for a pinned GCC archive, or\n"
        "  - pass -DRTX_ZIG_EXECUTABLE=/path/to/zig or set the RTX_ZIG "
        "environment variable, or\n"
        "  - set HTTPS_PROXY/HTTP_PROXY and configure again so curl can fetch "
        "${_rtx_zig_url}")
endif()

get_filename_component(RTX_ZIG_EXECUTABLE "${RTX_ZIG_EXECUTABLE}" ABSOLUTE)
file(TO_CMAKE_PATH "${RTX_ZIG_EXECUTABLE}" RTX_ZIG_EXECUTABLE)
set(RTX_ZIG_EXECUTABLE "${RTX_ZIG_EXECUTABLE}"
    CACHE FILEPATH "Zig executable" FORCE)
set(CMAKE_CXX_COMPILER "${RTX_ZIG_EXECUTABLE}")
set(CMAKE_CXX_COMPILER_ARG1 "c++")
message(STATUS "[CineRTX-Toolchain] Using Zig (clang) '${RTX_ZIG_EXECUTABLE}'.")
_rtx_add_mingw_compat()

# Zig needs writable cache and temp directories even on a host without
# LOCALAPPDATA/TEMP; keep them inside the repository.
if(NOT DEFINED ENV{ZIG_GLOBAL_CACHE_DIR})
    file(MAKE_DIRECTORY "${_rtx_repo_root}/.vs/build/external/zig-cache")
    set(ENV{ZIG_GLOBAL_CACHE_DIR} "${_rtx_repo_root}/.vs/build/external/zig-cache")
endif()
if(NOT DEFINED ENV{ZIG_LOCAL_CACHE_DIR})
    set(ENV{ZIG_LOCAL_CACHE_DIR} "$ENV{ZIG_GLOBAL_CACHE_DIR}")
endif()
if(CMAKE_HOST_WIN32 AND NOT DEFINED ENV{TEMP})
    file(MAKE_DIRECTORY "${_rtx_repo_root}/.vs/build/external/tmp")
    set(ENV{TEMP} "${_rtx_repo_root}/.vs/build/external/tmp")
endif()
if(CMAKE_HOST_WIN32 AND NOT DEFINED ENV{TMP})
    set(ENV{TMP} "$ENV{TEMP}")
endif()
