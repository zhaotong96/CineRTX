# SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
# Copyright (C) 2026 RTX Transcode Engine contributors

cmake_minimum_required(VERSION 3.25)

include(cmake/RtxBootstrap.cmake)
include(cmake/RtxToolchain.cmake)

project(CineRTX
    VERSION 0.5.0
    DESCRIPTION "Next-generation pure-GPU video remastering & NLE engine for NVIDIA RTX"
    LANGUAGES CXX)

# C++23 is the language contract, declared once.  CMake maps it to the
# compiler's supported switch; for MSVC >= 19.29 that is /std:c++latest
# (Modules/Compiler/MSVC-CXX.cmake), because cl 19.51 does not accept a literal
# C++23 standard switch.  Never hand-write one here.
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

file(GLOB_RECURSE _RTX_JUNK_FILES
    RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/*.bak"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/*.orig"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/*.tmp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.bak"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.orig"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.tmp"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.bak"
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/*.bak"
    "${CMAKE_CURRENT_SOURCE_DIR}/CMakeLists.txt.*"
)
if(_RTX_JUNK_FILES)
    message(FATAL_ERROR
        "[CineRTX Hygiene Gate] Backup/junk files detected in source tree:\n  ${_RTX_JUNK_FILES}\n"
        "Remove all .bak/.orig/.tmp files immediately before configuring.")
endif()

set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(CMAKE_HOST_WIN32 AND NOT CMAKE_SYSTEM_PROCESSOR)
    set(CMAKE_SYSTEM_PROCESSOR "AMD64" CACHE STRING "Target processor" FORCE)
endif()
if(NOT DEFINED CMAKE_INSTALL_LIBDIR)
    set(CMAKE_INSTALL_LIBDIR "lib" CACHE PATH "Object code libraries")
endif()
include(GNUInstallDirs)
include(CTest)

if(RTX_ZIG_EXECUTABLE)
    set(CMAKE_AR "${RTX_ZIG_EXECUTABLE}" CACHE FILEPATH "Archiver" FORCE)
    set(CMAKE_CXX_ARCHIVE_CREATE
        "\"${RTX_ZIG_EXECUTABLE}\" ar qc <TARGET> <LINK_FLAGS> <OBJECTS>")
    set(CMAKE_CXX_ARCHIVE_APPEND
        "\"${RTX_ZIG_EXECUTABLE}\" ar q <TARGET> <LINK_FLAGS> <OBJECTS>")
    set(CMAKE_CXX_ARCHIVE_FINISH
        "\"${RTX_ZIG_EXECUTABLE}\" ar s <TARGET>")
endif()

if(WIN32 AND NOT MSVC)
    # MSVC static archives (e.g. nvsdk_ngx_s.lib / cached FFmpeg) embed /DEFAULTLIB:{LIBCMT,libcpmt,OLDNAMES,uuid};
    # the stubs below satisfy that search while MinGW/Zig CRT & ngx_msvc_crt_compat.cpp supply runtime symbols.
    set(_rtx_zig_lib_dir "${CMAKE_BINARY_DIR}/zig-compat-libs")
    file(MAKE_DIRECTORY "${_rtx_zig_lib_dir}")
    if(RTX_ZIG_EXECUTABLE)
        # The Zig/lld path accepts bare-magic archives; keep its historical shape.
        foreach(_stub_lib LIBCMT libcpmt OLDNAMES uuid)
            if(NOT EXISTS "${_rtx_zig_lib_dir}/lib${_stub_lib}.a")
                file(WRITE "${_rtx_zig_lib_dir}/lib${_stub_lib}.a" "!<arch>\n")
            endif()
        endforeach()
    else()
        # GCC + lld rejects empty archives, and the real MinGW uuid library
        # must not be shadowed.  Each MSVC CRT name gets a real archive with
        # one harmless member so the /DEFAULTLIB search is satisfied.
        if(NOT EXISTS "${_rtx_zig_lib_dir}/stub.o")
            file(WRITE "${_rtx_zig_lib_dir}/stub.cpp" "extern \"C\" int rtx_crt_stub = 0;\n")
            execute_process(
                COMMAND "${CMAKE_CXX_COMPILER}" -c "${_rtx_zig_lib_dir}/stub.cpp"
                        -o "${_rtx_zig_lib_dir}/stub.o"
                RESULT_VARIABLE _rtx_stub_result)
            if(NOT _rtx_stub_result EQUAL 0)
                message(FATAL_ERROR "[CineRTX] failed to build the CRT stub object")
            endif()
        endif()
        foreach(_stub_lib LIBCMT libcpmt OLDNAMES)
            if(NOT EXISTS "${_rtx_zig_lib_dir}/lib${_stub_lib}.a")
                execute_process(
                    COMMAND "${CMAKE_AR}" crs "${_rtx_zig_lib_dir}/lib${_stub_lib}.a"
                            "${_rtx_zig_lib_dir}/stub.o")
            endif()
        endforeach()
    endif()
    link_directories("${_rtx_zig_lib_dir}")
endif()

set(RTX_VIDEO_SDK_ROOT "" CACHE PATH
    "NVIDIA RTX Video SDK v1.1.0 root containing include/ and lib/Windows/x64/nvsdk_ngx_s.lib")

set(RTX_EXTERNAL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/.vs/build/external")

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

include(cmake/RtxFfmpegStatic.cmake)

set(RTX_NVCODEC_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/nv-codec-headers/include")
if(NOT EXISTS "${RTX_NVCODEC_INCLUDE_DIR}/ffnvcodec/nvEncodeAPI.h")
        message(FATAL_ERROR
            "[CineRTX] nv-codec-headers missing at ${RTX_NVCODEC_INCLUDE_DIR}. "
            "Run 'git submodule update --init --recursive' manually before configuring.")
    endif()

if(WIN32 AND NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/shim/ngx_bridge/ngx_d3d12_bridge.cpp")
    message(FATAL_ERROR
        "The Windows build requires src/shim/ngx_bridge/ngx_d3d12_bridge.cpp and an "
        "installed NVIDIA RTX Video SDK (D3D12 + NGX headers). This source drop ships "
        "the validated stub bridge; restore the SDK sources before configuring.")
endif()

add_library(rtx_project_options INTERFACE)
target_compile_features(rtx_project_options INTERFACE cxx_std_23)
target_include_directories(rtx_project_options INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}")

if(WIN32)
    target_compile_definitions(rtx_project_options INTERFACE NOMINMAX)
endif()

if(MSVC)
    # /Brepro removes the compiler and linker timestamps so rebuilds of the
    # same inputs are byte-identical (see docs/phase17/15 §5.3).
    target_compile_options(rtx_project_options INTERFACE /Brepro /W4 /WX /permissive- /EHsc /utf-8 /arch:AVX2)
    add_link_options(/Brepro)
else()
    target_compile_options(rtx_project_options INTERFACE
        -Wall -Wextra -Wpedantic -Wshadow
        -Wno-unknown-pragmas -Wno-unused-parameter -Wno-missing-field-initializers
        -Wno-unused-const-variable -Wno-deprecated-declarations)
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(rtx_project_options INTERFACE -fexperimental-library)
    endif()
endif()

# under include/ and src/ must carry a valid @rtx-type-justification block or
include(cmake/ContractGuard.cmake)
include(cmake/AuditTypes.cmake)
# Wave 4 No-Singleton gate: every mutable global under include/ and src/ must
# be on the documented boundary allowlist, so new service-level global state
# cannot land.
include(cmake/AuditGlobals.cmake)

# The editable locale JSON files are validated and compiled into the static
# catalogue.  The sorted file order is the Language enum order in
# include/rtx/i18n.h.  CMake watches the assets and StrId definition so edits
# regenerate the source.
file(GLOB _RTX_I18N_LOCALE_FILES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/locales/*.json")
list(SORT _RTX_I18N_LOCALE_FILES)
set(_RTX_I18N_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(_RTX_I18N_GENERATED_SOURCE "${_RTX_I18N_GENERATED_DIR}/i18n_catalog.generated.cpp")
file(MAKE_DIRECTORY "${_RTX_I18N_GENERATED_DIR}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    ${_RTX_I18N_LOCALE_FILES}
    "${CMAKE_CURRENT_SOURCE_DIR}/include/rtx/i18n.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/ValidateLocales.cmake"
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/GenerateI18n.cmake")
execute_process(
    COMMAND "${CMAKE_COMMAND}"
        "-DI18N_LOCALE_FILES=${_RTX_I18N_LOCALE_FILES}"
        "-DI18N_STRID_HEADER=${CMAKE_CURRENT_SOURCE_DIR}/include/rtx/i18n.h"
        "-DI18N_OUTPUT_FILE=${_RTX_I18N_GENERATED_SOURCE}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/GenerateI18n.cmake"
    RESULT_VARIABLE _RTX_I18N_GENERATE_RESULT)
if(NOT _RTX_I18N_GENERATE_RESULT EQUAL 0)
    message(FATAL_ERROR "CineRTX locale validation or catalogue generation failed")
endif()

# The WebUI static assets are embedded at configure time (.rdata), mirroring the
# i18n catalogue generation.  webui/index.html, app.js and app.css are the source.
set(_RTX_WEBUI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/webui")
set(_RTX_WEBUI_GENERATED_HEADER "${_RTX_I18N_GENERATED_DIR}/webui_assets.generated.h")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${_RTX_WEBUI_DIR}/index.html"
    "${_RTX_WEBUI_DIR}/app.js"
    "${_RTX_WEBUI_DIR}/app.css"
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/GenerateWebAssets.cmake")
execute_process(
    COMMAND "${CMAKE_COMMAND}"
        "-DWEBUI_DIR=${_RTX_WEBUI_DIR}"
        "-DOUTPUT_FILE=${_RTX_WEBUI_GENERATED_HEADER}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/GenerateWebAssets.cmake"
    RESULT_VARIABLE _RTX_WEBUI_GENERATE_RESULT)
if(NOT _RTX_WEBUI_GENERATE_RESULT EQUAL 0)
    message(FATAL_ERROR "CineRTX WebUI asset generation failed")
endif()

set(RTX_CORE_SOURCES
    src/core/geometry.cpp
    src/core/hw_transcode.cpp
    src/core/hw_transcode_stages.cpp
    src/core/i18n.cpp
    "${_RTX_I18N_GENERATED_SOURCE}"
    src/core/json.cpp
    src/core/logger.cpp
    src/core/lut3d.cpp
    src/core/param_schema.cpp
    src/core/runtime_env.cpp
    src/core/ngx_remaster.cpp
    src/core/nvidia_shim.cpp
    src/core/rational.cpp
    src/core/sei_synthesizer.cpp
    src/core/status.cpp
    src/core/shot_segmenter.cpp
    src/core/job_queue.cpp
    src/core/gop_seek_scheduler.cpp
    src/core/nle_project.cpp
    src/core/render_graph.cpp
    src/core/audio_mixer_avx2.cpp
    src/core/wsola_stretch.cpp
    src/core/playback_session.cpp
    src/core/playback_session_video.cpp
    src/core/playback_enhance.cpp
    src/core/playback_pipeline.cpp
    src/core/playback_session_audio.cpp
    src/io/ffmpeg_io.cpp
    src/io/ffmpeg_audio_transcode.cpp
    src/io/ffmpeg_codec_map.cpp
    src/io/ffmpeg_demuxer.cpp
    src/io/ffmpeg_muxer.cpp
    src/io/memory_avio.cpp
    src/io/msvc_compat_mt.cpp
    src/io/bitstream.cpp
    src/io/cpu_video_encoder.cpp)

if(WIN32)
    list(APPEND RTX_CORE_SOURCES
        src/core/wasapi_audio_output.cpp
        src/core/instance.cpp)
endif()

# Proxy 4: header-only runtime polymorphism behind VideoFrameSink.
# The vendored test suite must stay off even though the top-level CTest already
# enabled BUILD_TESTING, or the subproject would fetch fmt from the network.
set(_rtx_build_testing_saved ${BUILD_TESTING})
set(BUILD_TESTING OFF)
add_subdirectory(third_party/proxy EXCLUDE_FROM_ALL)
set(BUILD_TESTING ${_rtx_build_testing_saved})
unset(_rtx_build_testing_saved)

add_subdirectory(third_party/magic_enum EXCLUDE_FROM_ALL)
# rtx/enum_reflection.h is a public header, so every target that includes the
# public headers needs the magic_enum include path.
target_link_libraries(rtx_project_options INTERFACE magic_enum::magic_enum)

add_subdirectory(third_party/json EXCLUDE_FROM_ALL)

# Header-only HTTP/SSE transport for the embedded WebUI (webui_server.cpp).
# SYSTEM keeps its warnings out of our /W4 /WX build; the tree is a pinned
# submodule, never add_subdirectory()'d.
add_library(cpp_httplib INTERFACE)
target_include_directories(cpp_httplib SYSTEM INTERFACE
    "${CMAKE_SOURCE_DIR}/third_party/cpp-httplib")

if(WIN32 AND NOT MSVC)
    # Every shipped binary links its C++ runtime statically: a foreign
    # libstdc++/libwinpthread on PATH must never be picked up at run time.
    add_link_options(-static -static-libgcc -static-libstdc++)
endif()

add_library(rtx_core STATIC ${RTX_CORE_SOURCES})
add_library(rtx::core ALIAS rtx_core)
# playback_session.h is a public header exposing pro::proxy, so Proxy is a
# PUBLIC usage requirement of rtx_core (and reaches CineRTX/rtx_tests through it).
target_link_libraries(rtx_core PUBLIC rtx_project_options rtx::ffmpeg_static msft_proxy4::proxy)
# nlohmann/json is needed only where rtx/json.h is included; keep it off
# rtx_project_options so it never leaks into unrelated public headers.
target_link_libraries(rtx_core PRIVATE nlohmann_json::nlohmann_json)
target_include_directories(rtx_core PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src/io"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core")
set_target_properties(rtx_core PROPERTIES
    POSITION_INDEPENDENT_CODE ON
)

set(RTX_SHIM_SOURCES
    src/shim/loader/dyn_library.cpp
    src/shim/loader/nv_backend_shim.cpp
    src/shim/loader/nv_cuda_context.cpp
    src/shim/loader/nv_decoder.cpp
    src/shim/loader/nv_encoder.cpp
    src/shim/loader/nv_func_tables.cpp
    src/shim/loader/nv_runtime.cpp)

list(APPEND RTX_SHIM_SOURCES src/shim/loader/dyn_library_win32.cpp)

add_library(rtx_shim_static STATIC
    ${RTX_SHIM_SOURCES}
    src/shim/loader/nv_shim_static_table.cpp)
add_library(rtx::shim_static ALIAS rtx_shim_static)
target_link_libraries(rtx_shim_static PRIVATE rtx_project_options)
if(CMAKE_DL_LIBS)
    target_link_libraries(rtx_shim_static PRIVATE ${CMAKE_DL_LIBS})
endif()
target_compile_definitions(rtx_shim_static PUBLIC RTX_SHIM_STATIC=1)
target_include_directories(rtx_shim_static
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src/shim/loader"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/shim")
target_include_directories(rtx_shim_static
    SYSTEM PRIVATE
        "${RTX_NVCODEC_INCLUDE_DIR}")
set_target_properties(rtx_shim_static PROPERTIES
    POSITION_INDEPENDENT_CODE ON
)
target_link_libraries(rtx_core PUBLIC rtx_shim_static)
target_compile_definitions(rtx_core PUBLIC
    RTX_EMBEDDED_SHIM=1
    RTX_SHIM_STATIC=1)

set(RTX_GENERATED_DIR "${CMAKE_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${RTX_GENERATED_DIR}")
set(RTX_PTX_HEADER "${RTX_GENERATED_DIR}/p010_pack_ptx.h")
set(RTX_RIFE_PTX_HEADER "${RTX_GENERATED_DIR}/rife_pack_ptx.h")
# S-9 source-of-truth declaration: the handwritten .ptx files are the controlled
# source for these CUDA kernels.  The .cu files are reference documentation and
# are not build inputs (no nvcc on the supported build hosts).  Each digest pins
# the PTX that is embedded; an unreviewed edit fails the configure step.
set(RTX_P010_PTX_SHA256 "b017f46c2468fac36fd483dc86cd4b56221abbacd32cb59ffcde20b3ee888f03")
set(RTX_RIFE_PTX_SHA256 "ea047f880785ecafdfb1773dcddad274471ee230b7eb567d6dbee68af860f643")

add_custom_command(
    OUTPUT "${RTX_PTX_HEADER}"
    COMMAND "${CMAKE_COMMAND}"
            "-DINPUT_PTX=${CMAKE_CURRENT_SOURCE_DIR}/src/shim/ngx_bridge/p010_pack.ptx"
            "-DOUTPUT_HEADER=${RTX_PTX_HEADER}"
            "-DVAR_NAME=kP010PackPtx"
            "-DEXPECTED_SHA256=${RTX_P010_PTX_SHA256}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedPtx.cmake"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/shim/ngx_bridge/p010_pack.ptx"
            "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedPtx.cmake"
    COMMENT "Generating p010_pack_ptx.h in build tree (native CMake)"
    VERBATIM)

add_custom_command(
    OUTPUT "${RTX_RIFE_PTX_HEADER}"
    COMMAND "${CMAKE_COMMAND}"
            "-DINPUT_PTX=${CMAKE_CURRENT_SOURCE_DIR}/src/shim/ngx_bridge/rife_pack.ptx"
            "-DOUTPUT_HEADER=${RTX_RIFE_PTX_HEADER}"
            "-DVAR_NAME=kRifePackPtx"
            "-DEXPECTED_SHA256=${RTX_RIFE_PTX_SHA256}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedPtx.cmake"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/shim/ngx_bridge/rife_pack.ptx"
            "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedPtx.cmake"
    COMMENT "Generating rife_pack_ptx.h in build tree (native CMake)"
    VERBATIM)

if(WIN32)
    find_program(FXC_EXECUTABLE fxc.exe HINTS
        "$ENV{WindowsSdkVerBinPath}/x64"
        "$ENV{WindowsSdkDir}/bin/x64"
    )
    if(NOT FXC_EXECUTABLE)
        file(GLOB WIN10_SDK_BINS "C:/Program Files (x86)/Windows Kits/10/bin/*/x64")
        list(SORT WIN10_SDK_BINS ORDER DESCENDING)
        find_program(FXC_EXECUTABLE fxc.exe HINTS ${WIN10_SDK_BINS})
    endif()
    if(NOT FXC_EXECUTABLE)
        message(FATAL_ERROR "fxc.exe not found! Please install Windows 10/11 SDK.")
    endif()
    message(STATUS "[CineRTX] fxc.exe: ${FXC_EXECUTABLE}")

    set(RTX_SHADER_HEADER "${RTX_GENERATED_DIR}/preview_tone_map_cs.h")
    add_custom_command(
        OUTPUT "${RTX_SHADER_HEADER}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${RTX_GENERATED_DIR}"
        COMMAND ${FXC_EXECUTABLE} /T cs_5_1 /E CSMain /Fh "${RTX_SHADER_HEADER}"
                /Vn g_preview_tone_map_cs
                "${CMAKE_CURRENT_SOURCE_DIR}/src/gui/shaders/preview_tone_map_cs.hlsl"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/gui/shaders/preview_tone_map_cs.hlsl"
        COMMENT "Compiling preview_tone_map_cs.hlsl -> ${RTX_SHADER_HEADER}"
        VERBATIM)
endif()

set(RTX_TENSORRT_ROOT "${RTX_EXTERNAL_DIR}/tensorrt/TensorRT-10.13.3.9" CACHE PATH "TensorRT SDK root directory")
if(NOT EXISTS "${RTX_TENSORRT_ROOT}/include/NvInfer.h")
    set(_trt_zip "${RTX_EXTERNAL_DIR}/TensorRT-10.13.3.9.Windows.win10.cuda-13.0.zip")
    set(_trt_url "https://developer.nvidia.com/downloads/compute/machine-learning/tensorrt/10.13.3/zip/TensorRT-10.13.3.9.Windows.win10.cuda-13.0.zip")
    set(_trt_sha256 "10ada15b14498e0ec8556cb19433129fd362a8e3debf75db06ccacd8659d9662")
    include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/RtxProvision.cmake")
    rtx_fetch_archive("${_trt_url}" "${_trt_sha256}" "${_trt_zip}" _trt_ready)
    if(_trt_ready)
        message(STATUS "Extracting TensorRT archive: ${_trt_zip}")
        file(ARCHIVE_EXTRACT INPUT "${_trt_zip}" DESTINATION "${RTX_EXTERNAL_DIR}/tensorrt")
    else()
        message(STATUS "[CineRTX] TensorRT 10.13.3.9 archive missing/unverified; download skipped or gated by NVIDIA authentication. Falling back to cmake/cuda_headers.")
    endif()
    file(GLOB _trt_candidates "${RTX_EXTERNAL_DIR}/tensorrt/TensorRT-*")
    if(_trt_candidates)
        list(GET _trt_candidates 0 _first_trt)
        if(EXISTS "${_first_trt}/include/NvInfer.h")
            set(RTX_TENSORRT_ROOT "${_first_trt}")
        endif()
    endif()
endif()
set(RTX_TENSORRT_INCLUDE_DIR "${RTX_TENSORRT_ROOT}/include")
set(RTX_CUDA_HEADERS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/cmake/cuda_headers")

set(RTX_EXTERNAL_MODELS_DIR "${RTX_EXTERNAL_DIR}/models")
file(MAKE_DIRECTORY "${RTX_EXTERNAL_MODELS_DIR}")
set(RTX_CACHED_RIFE_ONNX "${RTX_EXTERNAL_MODELS_DIR}/rife_v4.25.onnx")
# Pinned digest of the verified RIFE v4.25 ONNX (size alone cannot detect a corrupt or substituted file).
set(_rife_onnx_sha256 "6A31074C0F588648982B5E828AEE6C27E005015A712A46EA63DA48C65FA9A26B")
# file(SHA256) yields lowercase hex; normalize so the STREQUAL checks below are case-consistent.
string(TOLOWER "${_rife_onnx_sha256}" _rife_onnx_sha256)
if(WIN32)
    set(_need_rife_onnx TRUE)
    if(EXISTS "${RTX_CACHED_RIFE_ONNX}")
        file(SHA256 "${RTX_CACHED_RIFE_ONNX}" _cached_onnx_hash)
        if(_cached_onnx_hash STREQUAL _rife_onnx_sha256)
            set(_need_rife_onnx FALSE)
        endif()
    endif()
    if(_need_rife_onnx AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/models/rife_v4.25.onnx")
        file(SHA256 "${CMAKE_CURRENT_SOURCE_DIR}/models/rife_v4.25.onnx" _src_onnx_hash)
        if(_src_onnx_hash STREQUAL _rife_onnx_sha256)
            file(COPY_FILE "${CMAKE_CURRENT_SOURCE_DIR}/models/rife_v4.25.onnx" "${RTX_CACHED_RIFE_ONNX}")
            set(_need_rife_onnx FALSE)
        endif()
    endif()
    if(_need_rife_onnx)
        # Immutable revision (main resolved via the Hugging Face API on
        # 2026-12-18); the SHA-256 check below still guards the content.
        set(_rife_onnx_url "https://huggingface.co/FuryTMP/RIFE_fp32/resolve/e780e8114e1d574ba285a2450386141c40b0f6eb/RIFE_fp32.onnx")
        message(STATUS "[CineRTX] Provisioning RIFE v4.25 ONNX weights from ${_rife_onnx_url} ...")
        find_program(_rtx_curl_onnx NAMES curl.exe curl)
        if(_rtx_curl_onnx)
            execute_process(
                COMMAND "${_rtx_curl_onnx}" -fL --retry 3 --retry-delay 2 --connect-timeout 30
                        -o "${RTX_CACHED_RIFE_ONNX}.tmp" "${_rife_onnx_url}"
                RESULT_VARIABLE _curl_onnx_rc
                OUTPUT_QUIET ERROR_QUIET)
            if(_curl_onnx_rc EQUAL 0 AND EXISTS "${RTX_CACHED_RIFE_ONNX}.tmp")
                file(SHA256 "${RTX_CACHED_RIFE_ONNX}.tmp" _dl_onnx_hash)
                if(_dl_onnx_hash STREQUAL _rife_onnx_sha256)
                    file(RENAME "${RTX_CACHED_RIFE_ONNX}.tmp" "${RTX_CACHED_RIFE_ONNX}")
                    set(_need_rife_onnx FALSE)
                else()
                    file(REMOVE "${RTX_CACHED_RIFE_ONNX}.tmp")
                endif()
            else()
                file(REMOVE "${RTX_CACHED_RIFE_ONNX}.tmp")
            endif()
        endif()
        if(_need_rife_onnx)
            file(DOWNLOAD "${_rife_onnx_url}" "${RTX_CACHED_RIFE_ONNX}.tmp"
                 TLS_VERIFY ON STATUS _dl_st)
            list(GET _dl_st 0 _dl_rc)
            if(_dl_rc EQUAL 0 AND EXISTS "${RTX_CACHED_RIFE_ONNX}.tmp")
                file(SHA256 "${RTX_CACHED_RIFE_ONNX}.tmp" _dl_onnx_hash)
                if(_dl_onnx_hash STREQUAL _rife_onnx_sha256)
                    file(RENAME "${RTX_CACHED_RIFE_ONNX}.tmp" "${RTX_CACHED_RIFE_ONNX}")
                    set(_need_rife_onnx FALSE)
                else()
                    message(WARNING "[CineRTX] RIFE ONNX digest mismatch; download rejected.")
                    file(REMOVE "${RTX_CACHED_RIFE_ONNX}.tmp")
                endif()
            else()
                file(REMOVE "${RTX_CACHED_RIFE_ONNX}.tmp")
            endif()
        endif()
        if(NOT _need_rife_onnx)
            message(STATUS "[CineRTX] RIFE v4.25 ONNX cached at ${RTX_CACHED_RIFE_ONNX}")
        else()
            message(STATUS "[CineRTX] Offline/CI host without RIFE ONNX mirror access; runtime will probe local models/ or synthesize when unlocked.")
        endif()
    endif()
    foreach(_eng rife_v4.25_ultra.engine rife_v4.25_wide.engine rife_v4.25_square.engine rife_v4.25_tall.engine)
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/models/${_eng}" AND NOT EXISTS "${RTX_EXTERNAL_MODELS_DIR}/${_eng}")
            file(SIZE "${CMAKE_CURRENT_SOURCE_DIR}/models/${_eng}" _src_eng_sz)
            if(_src_eng_sz GREATER_EQUAL 5242880 AND _src_eng_sz LESS 33554432)
                file(COPY_FILE "${CMAKE_CURRENT_SOURCE_DIR}/models/${_eng}" "${RTX_EXTERNAL_MODELS_DIR}/${_eng}")
            endif()
        endif()
    endforeach()
endif()

if(WIN32)
    set(RTX_NGX_BRIDGE_SOURCES
        src/shim/ngx_bridge/bridge_exports.cpp
        src/shim/ngx_bridge/p010_pack_runtime.cpp
        src/shim/ngx_bridge/rife_pack_runtime.cpp
        src/shim/ngx_bridge/trt_loader.cpp
        src/shim/ngx_bridge/nv_func_tables.cpp
        src/shim/ngx_bridge/rife_engine.cpp
        src/shim/ngx_bridge/rife_builder.cpp
        src/shim/ngx_bridge/d3d12_interop.cpp
        "${RTX_PTX_HEADER}"
        "${RTX_RIFE_PTX_HEADER}")
else()
    set(RTX_NGX_BRIDGE_SOURCES
        src/shim/ngx_bridge/bridge_exports.cpp
        src/shim/ngx_bridge/p010_pack_runtime.cpp
        src/shim/ngx_bridge/rife_pack_runtime.cpp
        src/shim/ngx_bridge/trt_loader.cpp
        src/shim/ngx_bridge/nv_func_tables.cpp
        src/shim/ngx_bridge/rife_engine.cpp
        src/shim/ngx_bridge/rife_builder.cpp
        "${RTX_PTX_HEADER}"
        "${RTX_RIFE_PTX_HEADER}")
endif()

# WO-047 任务 3（开源合规隔离网）：rtx_ngx_bridge 构建为独立 SHARED 动态库（rtx_ngx_bridge.dll），
# 专有 nvsdk_ngx_s.lib 仅允许被本 DLL 私有链接，绝不静态编入 GPL 主程序 CineRTX.exe。
add_library(rtx_ngx_bridge SHARED ${RTX_NGX_BRIDGE_SOURCES}
    $<$<PLATFORM_ID:Windows>:src/shim/ngx_bridge/ngx_d3d12_bridge.cpp>)
add_library(rtx::ngx_bridge ALIAS rtx_ngx_bridge)
if(WIN32)
    set_target_properties(rtx_ngx_bridge PROPERTIES PREFIX "")
endif()
target_link_libraries(rtx_ngx_bridge PRIVATE rtx_project_options)
target_compile_definitions(rtx_ngx_bridge PRIVATE RTX_SHIM_EXPORTS=1)
if(NOT MSVC)
    target_compile_options(rtx_ngx_bridge PRIVATE
        -Wno-deprecated-declarations -Wno-unused-const-variable)
endif()
target_include_directories(rtx_ngx_bridge PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/shim"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/shim/ngx_bridge"
    "${RTX_GENERATED_DIR}")
target_include_directories(rtx_ngx_bridge SYSTEM PRIVATE
    "${RTX_NVCODEC_INCLUDE_DIR}"
    "${RTX_CUDA_HEADERS_DIR}"
    "${RTX_TENSORRT_INCLUDE_DIR}")
set_target_properties(rtx_ngx_bridge PROPERTIES
    OUTPUT_NAME "rtx_ngx_bridge"
    POSITION_INDEPENDENT_CODE ON)

if(WIN32)
    set(RTX_NGX_ROOT_DIR "")

    if(RTX_VIDEO_SDK_ROOT AND EXISTS "${RTX_VIDEO_SDK_ROOT}/include/nvsdk_ngx.h")
        set(RTX_NGX_ROOT_DIR "${RTX_VIDEO_SDK_ROOT}")
    elseif(DEFINED ENV{RTX_VIDEO_SDK_ROOT} AND EXISTS "$ENV{RTX_VIDEO_SDK_ROOT}/include/nvsdk_ngx.h")
        set(RTX_NGX_ROOT_DIR "$ENV{RTX_VIDEO_SDK_ROOT}")
    endif()

    if(NOT RTX_NGX_ROOT_DIR)
        set(_rtx_sdk_cache "${RTX_EXTERNAL_DIR}")
        set(_rtx_sdk_build_dir "${_rtx_sdk_cache}/rtx_video_sdk")
        set(_rtx_sdk_zip "${_rtx_sdk_cache}/RTX_Video_SDK_v1.1.0.zip")
        set(_rtx_sdk_url "https://developer.download.nvidia.com/rtx/sdk/RTX_Video_SDK_v1.1.0.zip")

        set(_rtx_sdk_sha256 "abf4f34e2b5a618e355b0d5a0365d8ecc3db4396e756e4c850a867e1ae2ed69e")

        if(NOT EXISTS "${_rtx_sdk_build_dir}/include/nvsdk_ngx.h")
            include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/RtxProvision.cmake")
            rtx_fetch_archive("${_rtx_sdk_url}" "${_rtx_sdk_sha256}" "${_rtx_sdk_zip}" _rtx_sdk_ready)
            if(NOT _rtx_sdk_ready)
                message(FATAL_ERROR
                    "Failed to obtain NVIDIA RTX Video SDK. Place a valid archive at "
                    "${_rtx_sdk_zip}, set -DRTX_VIDEO_SDK_ROOT=<path>, or set "
                    "HTTPS_PROXY/HTTP_PROXY so curl can reach ${_rtx_sdk_url}.")
            endif()

            message(STATUS "Extracting RTX Video SDK into ${_rtx_sdk_build_dir} ...")
            file(MAKE_DIRECTORY "${_rtx_sdk_build_dir}")
            file(ARCHIVE_EXTRACT
                INPUT "${_rtx_sdk_zip}"
                DESTINATION "${_rtx_sdk_build_dir}")
        endif()

        if(EXISTS "${_rtx_sdk_build_dir}/include/nvsdk_ngx.h")
            set(RTX_NGX_ROOT_DIR "${_rtx_sdk_build_dir}")
        endif()
    endif()

    set(RTX_NGX_INCLUDE_DIR "")
    set(RTX_NGX_LIBRARY "")
    if(EXISTS "${RTX_NGX_ROOT_DIR}/include/nvsdk_ngx.h")
        set(RTX_NGX_INCLUDE_DIR "${RTX_NGX_ROOT_DIR}/include")
        if(EXISTS "${RTX_NGX_ROOT_DIR}/lib/Windows/x64/nvsdk_ngx_s.lib")
            if(EXISTS "${RTX_NGX_ROOT_DIR}/lib/Windows/x64/nvsdk_ngx_s_dbg.lib")
                set(RTX_NGX_LIBRARY "$<IF:$<CONFIG:Debug>,${RTX_NGX_ROOT_DIR}/lib/Windows/x64/nvsdk_ngx_s_dbg.lib,${RTX_NGX_ROOT_DIR}/lib/Windows/x64/nvsdk_ngx_s.lib>")
            else()
                set(RTX_NGX_LIBRARY "${RTX_NGX_ROOT_DIR}/lib/Windows/x64/nvsdk_ngx_s.lib")
            endif()
        elseif(EXISTS "${RTX_NGX_ROOT_DIR}/lib/x64/nvsdk_ngx_s.lib")
            set(RTX_NGX_LIBRARY "${RTX_NGX_ROOT_DIR}/lib/x64/nvsdk_ngx_s.lib")
        endif()
    endif()

    if(NOT RTX_NGX_INCLUDE_DIR OR NOT RTX_NGX_LIBRARY)
        message(FATAL_ERROR
            "NVIDIA RTX Video SDK could not be configured; VSR and TrueHDR are "
            "mandatory, so the build cannot continue. Check the network connection "
            "or set -DRTX_VIDEO_SDK_ROOT=<path>.")
    endif()

    message(STATUS
        "RTX Video SDK: ${RTX_NGX_INCLUDE_DIR} (static stub ${RTX_NGX_LIBRARY})")

    set(RTX_NGX_VSR_DLL "")
    set(RTX_NGX_TRUEHDR_DLL "")
    foreach(_bin_sub "bin/Windows/x64/rel" "bin/Windows/x64/dev" "bin/x64/rel" "bin/x64/dev" "bin/x64" "bin")
        if(EXISTS "${RTX_NGX_ROOT_DIR}/${_bin_sub}/nvngx_vsr.dll")
            set(RTX_NGX_VSR_DLL "${RTX_NGX_ROOT_DIR}/${_bin_sub}/nvngx_vsr.dll")
            set(RTX_NGX_TRUEHDR_DLL "${RTX_NGX_ROOT_DIR}/${_bin_sub}/nvngx_truehdr.dll")
            break()
        endif()
    endforeach()
    if(NOT RTX_NGX_VSR_DLL OR NOT EXISTS "${RTX_NGX_VSR_DLL}" OR
       NOT RTX_NGX_TRUEHDR_DLL OR NOT EXISTS "${RTX_NGX_TRUEHDR_DLL}")
        message(FATAL_ERROR
            "RTX Video SDK at ${RTX_NGX_ROOT_DIR} has no runtime feature DLLs. "
            "Expected bin/Windows/x64/rel/nvngx_vsr.dll and nvngx_truehdr.dll; "
            "VSR and TrueHDR are mandatory, so the build cannot continue. "
            "Delete build/external/rtx_video_sdk and reconfigure to re-extract "
            "the pinned archive, or point RTX_VIDEO_SDK_ROOT at a complete SDK.")
    endif()

    if(NOT MSVC)
        target_sources(rtx_ngx_bridge PRIVATE
            src/shim/ngx_bridge/ngx_msvc_crt_compat.cpp)
    endif()
    target_include_directories(rtx_ngx_bridge SYSTEM PRIVATE "${RTX_NGX_INCLUDE_DIR}")
    target_compile_definitions(rtx_ngx_bridge PRIVATE RTX_HAVE_NGX_SDK=1)
    target_link_libraries(rtx_ngx_bridge PRIVATE "${RTX_NGX_LIBRARY}")
endif()

if(WIN32)
    set(RTX_CINERTX_SOURCES
        src/gui/rtx_gui.cpp
        src/gui/rtx_gui_commands.cpp
        src/gui/rtx_gui_dialogs.cpp
        src/gui/rtx_gui_layout.cpp
        src/gui/preview_viewport.cpp
        src/gui/ui_node.cpp
        src/gui/workstation_canvas.cpp
        src/gui/workstation_canvas_paint.cpp
        src/gui/workstation_controls.cpp
        src/gui/workstation_nle.cpp
        src/gui/workstation_playback.cpp
        src/gui/file_association.cpp
        src/web/webui_server.cpp
        src/web/webui_state.cpp
        src/web/webui_jobs.cpp
        src/web/webui_player.cpp
        src/cli/main.cpp
        src/cli/cli_options.cpp
        src/cli/cli_commands.cpp
        src/cli/playback_cli.cpp
        src/cli/shim_probe.cpp)
else()
    set(RTX_CINERTX_SOURCES
        src/cli/main.cpp
        src/cli/cli_options.cpp
        src/cli/cli_commands.cpp
        src/cli/main_entry.cpp
        src/cli/playback_cli.cpp
        src/cli/shim_probe.cpp)
endif()

add_executable(CineRTX ${RTX_CINERTX_SOURCES})
add_executable(rtx::cinertx ALIAS CineRTX)
if(WIN32)
    target_sources(CineRTX PRIVATE "${RTX_SHADER_HEADER}")
    target_include_directories(CineRTX PRIVATE "${RTX_GENERATED_DIR}")
endif()
target_link_libraries(CineRTX PRIVATE rtx_core)
if(WIN32)
    # cpp-httplib is the WebUI transport; ws2_32 is the approved static import
    # (owner decision A, SPEC §4.3).
    target_link_libraries(CineRTX PRIVATE cpp_httplib ws2_32)
endif()
if(WIN32 AND NOT MSVC)
    # MSVC-built static dependencies (FFmpeg static archives) reference the
    # MSVC CRT security/stack helpers; the shim below provides them for MinGW.
    target_sources(CineRTX PRIVATE src/shim/ngx_bridge/ngx_msvc_crt_compat.cpp)
    target_link_libraries(CineRTX PRIVATE ksguid)
endif()
# src/cli/shim_probe.cpp serializes its probe documents through rtx/json.h.
target_link_libraries(CineRTX PRIVATE nlohmann_json::nlohmann_json)
# Wave D-1/D-3 (80_ Task D-1/D-3): gdi32.dll & user32.dll dynamically loaded via rtx::sys on GUI entry. The WebUI transport (cpp-httplib) is the one approved Winsock exception: Static IAT == 2 (kernel32.dll, ws2_32.dll; SPEC §4.3).
if(CMAKE_DL_LIBS)
    target_link_libraries(CineRTX PRIVATE ${CMAKE_DL_LIBS})
endif()
target_include_directories(CineRTX PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include/shim"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/cli"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/gui"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/web")
target_compile_definitions(CineRTX PRIVATE
    RTX_VERSION_STRING="${PROJECT_VERSION}")
if(WIN32)
    if(MSVC)
        target_compile_options(CineRTX PRIVATE /Gy $<$<CONFIG:RelWithDebInfo>:/O1>)
        target_link_options(CineRTX PRIVATE
            /SUBSYSTEM:WINDOWS /ENTRY:wWinMainCRTStartup /OPT:REF /OPT:ICF /INCREMENTAL:NO
            "/MAP:$<TARGET_FILE_DIR:CineRTX>/CineRTX.exe.map")
    else()
        target_compile_options(CineRTX PRIVATE
            -Os -ffunction-sections -fdata-sections)
        target_link_options(CineRTX PRIVATE
            -municode
            -Wl,--subsystem,windows
            -static -static-libgcc -static-libstdc++
            -Wl,--gc-sections -Wl,--strip-all)
    endif()
endif()
set_target_properties(CineRTX PROPERTIES
    OUTPUT_NAME "CineRTX"

    PDB_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/symbols"
    COMPILE_PDB_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/symbols")

if(WIN32)
    set(_rtx_ngx_root_files "")
    if(RTX_NGX_VSR_DLL AND EXISTS "${RTX_NGX_VSR_DLL}")
        list(APPEND _rtx_ngx_root_files "${RTX_NGX_VSR_DLL}" "${RTX_NGX_TRUEHDR_DLL}")
    endif()
    set(_trt_lib_dir "${RTX_TENSORRT_ROOT}/lib")
    set(_rtx_trt_plugin_files "")
    foreach(_trt_dll nvinfer_10.dll nvinfer_builder_resource_10.dll nvonnxparser_10.dll)
        if(EXISTS "${_trt_lib_dir}/${_trt_dll}")
            list(APPEND _rtx_trt_plugin_files "${_trt_lib_dir}/${_trt_dll}")
        endif()
    endforeach()
    set(_rtx_stage_trt_command "")
    if(_rtx_trt_plugin_files)
        set(_rtx_stage_trt_command
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                ${_rtx_trt_plugin_files}
                "$<TARGET_FILE_DIR:CineRTX>/plugins/nvidia_rtx/")
    endif()
    set(_rtx_model_files "")
    if(EXISTS "${RTX_EXTERNAL_MODELS_DIR}/rife_v4.25.onnx")
        list(APPEND _rtx_model_files "${RTX_EXTERNAL_MODELS_DIR}/rife_v4.25.onnx")
    endif()
    foreach(_eng rife_v4.25_ultra.engine rife_v4.25_wide.engine rife_v4.25_square.engine rife_v4.25_tall.engine)
        if(EXISTS "${RTX_EXTERNAL_MODELS_DIR}/${_eng}")
            list(APPEND _rtx_model_files "${RTX_EXTERNAL_MODELS_DIR}/${_eng}")
        endif()
    endforeach()
    set(_rtx_stage_models_command "")
    if(_rtx_model_files)
        set(_rtx_stage_models_command
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                ${_rtx_model_files}
                "$<TARGET_FILE_DIR:CineRTX>/models/")
    endif()
    add_custom_command(TARGET CineRTX POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory
            "$<TARGET_FILE_DIR:CineRTX>"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${_rtx_ngx_root_files}
            "$<TARGET_FILE_DIR:CineRTX>/"
        COMMAND ${CMAKE_COMMAND} -E make_directory
            "$<TARGET_FILE_DIR:CineRTX>/plugins/nvidia_rtx"
        COMMAND ${CMAKE_COMMAND} -E make_directory
            "$<TARGET_FILE_DIR:CineRTX>/models"
        ${_rtx_stage_trt_command}
        ${_rtx_stage_models_command}
        COMMAND ${CMAKE_COMMAND}
            -DEXE_DIR=$<TARGET_FILE_DIR:CineRTX>
            -DEXT_MODELS_DIR=${RTX_EXTERNAL_MODELS_DIR}
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EnsureRifeEngine.cmake"
        VERBATIM)
    get_target_property(_rtx_ngx_runtime_dir CineRTX RUNTIME_OUTPUT_DIRECTORY)
    if(NOT _rtx_ngx_runtime_dir)
        if(CMAKE_CONFIGURATION_TYPES)
            set(_rtx_ngx_runtime_dir "${CMAKE_BINARY_DIR}/$<CONFIG>")
        else()
            set(_rtx_ngx_runtime_dir "${CMAKE_BINARY_DIR}")
        endif()
    endif()
    set(_rtx_ngx_product_plugin_dir "${_rtx_ngx_runtime_dir}")
    add_custom_target(rtx_stage_ngx_plugin ALL
        COMMAND ${CMAKE_COMMAND} -E make_directory "${_rtx_ngx_product_plugin_dir}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${_rtx_ngx_root_files}
            "${_rtx_ngx_product_plugin_dir}/"
        COMMAND ${CMAKE_COMMAND} -E make_directory
            "${_rtx_ngx_product_plugin_dir}/plugins/nvidia_rtx"
        COMMAND ${CMAKE_COMMAND}
            "-DPLUGIN_DIR=${_rtx_ngx_product_plugin_dir}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/VerifyNgxStaging.cmake"
        COMMENT "Staging the RTX NGX plugin beside CineRTX.exe"
        VERBATIM)
    add_custom_command(TARGET CineRTX POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:rtx_ngx_bridge>"
            "$<TARGET_FILE_DIR:CineRTX>/"
        VERBATIM)
    add_dependencies(CineRTX rtx_ngx_bridge rtx_stage_ngx_plugin)
endif()

# Phase 13 (Wave 0-A / 76_ Ruling): Single-EXE convergence — rtx_headless_cli physically removed.
# CineRTX.exe (/SUBSYSTEM:WINDOWS) handles both GUI and --headless / CLI invocations.

set(RTX_TEST_SOURCES
    tests/test_flicks_timebase.cpp
    tests/test_fuzz_resilience.cpp
    tests/test_gui_workstation_player_pipeline.cpp
    tests/test_gui_workstation_ui_queue.cpp
    tests/test_hdr.cpp
    tests/test_i18n.cpp
    tests/test_io.cpp
    tests/test_json.cpp
    tests/test_lut3d.cpp
    tests/test_main.cpp
    tests/test_rife_core.cpp
    tests/test_rife_engine.cpp
    tests/test_shim.cpp
    tests/test_types.cpp
    tests/test_raii_retirement.cpp
    tests/test_param_schema_reflection.cpp
    tests/test_flicks_semantics.cpp
    tests/test_playback_session_core.cpp
    tests/test_playback_session_lifecycle.cpp
    tests/test_playback_session_runtime.cpp
    tests/test_nle_vertical_slice.cpp
    tests/test_audio_mixer_avx2.cpp
    tests/test_geometry.cpp
    tests/test_webui_server.cpp
    tests/test_instance.cpp
    tests/test_rife_scale05.cpp)

add_executable(rtx_tests ${RTX_TEST_SOURCES}
    src/cli/shim_probe.cpp)
target_link_libraries(rtx_tests PRIVATE rtx_core rtx_project_options nlohmann_json::nlohmann_json msft_proxy4::proxy)
if(WIN32 AND NOT MSVC)
    target_sources(rtx_tests PRIVATE src/shim/ngx_bridge/ngx_msvc_crt_compat.cpp)
    target_link_libraries(rtx_tests PRIVATE ksguid)
endif()
if(WIN32)
    target_sources(rtx_tests PRIVATE "${RTX_SHADER_HEADER}")
    target_include_directories(rtx_tests PRIVATE "${RTX_GENERATED_DIR}")
endif()
if(WIN32)
    add_dependencies(rtx_tests rtx_ngx_bridge)
    target_link_libraries(rtx_tests PRIVATE rtx_ngx_bridge)
    target_sources(rtx_tests PRIVATE
        src/shim/ngx_bridge/nv_func_tables.cpp
        src/shim/ngx_bridge/rife_pack_runtime.cpp)
    add_custom_command(TARGET rtx_tests POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:rtx_ngx_bridge>"
            "$<TARGET_FILE_DIR:rtx_tests>/"
        VERBATIM)
    target_sources(rtx_tests PRIVATE src/gui/preview_viewport.cpp src/gui/ui_node.cpp src/gui/file_association.cpp)
    target_link_libraries(rtx_tests PRIVATE user32)
endif()
add_custom_command(TARGET rtx_tests POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory
        "$<TARGET_FILE_DIR:rtx_tests>/fixtures/"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/h264_25fps_gop12.mkv"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/hevc_25fps_gop12.mkv"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/av1_25fps_gop12.mkv"
        "$<TARGET_FILE_DIR:rtx_tests>/fixtures/"
    COMMENT "Deploying physical .mkv playback fixtures beside rtx_tests"
    VERBATIM)
if(CMAKE_DL_LIBS)
    target_link_libraries(rtx_tests PRIVATE ${CMAKE_DL_LIBS})
endif()
target_include_directories(rtx_tests PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/tests"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/cli"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/io"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/gui"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/shim/loader"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/shim/ngx_bridge"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/shim")
if(MSVC)
    target_link_options(rtx_tests PRIVATE "/INCREMENTAL:NO")
    # MSVC reuses the link PDB and bumps its age/signature on every link; the
    # signature is embedded in the image's debug directory, so otherwise
    # identical links produce different bytes.  Starting each link with a
    # fresh PDB (together with /Brepro) makes consecutive builds identical.
    foreach(_rtx_pdb_target CineRTX rtx_ngx_bridge rtx_tests)
        add_custom_command(TARGET ${_rtx_pdb_target} PRE_LINK
            COMMAND "${CMAKE_COMMAND}" -E rm -f "$<TARGET_PDB_FILE:${_rtx_pdb_target}>"
            VERBATIM)
    endforeach()
endif()
set_target_properties(rtx_tests PROPERTIES

    PDB_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/symbols"
    COMPILE_PDB_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/symbols")

add_test(NAME rtx_unit_tests COMMAND rtx_tests)
set_tests_properties(rtx_unit_tests PROPERTIES
    WORKING_DIRECTORY "$<TARGET_FILE_DIR:rtx_tests>"
    TIMEOUT 300)

# ---------------------------------------------------------------------------
# Auditor self-tests (Phase 17 ARCH-02, docs/phase17/14 §5.2).
#
# Fixtures are generated with file(WRITE) into the build tree, so they never
# enter AuditSloc/AuditSpdx/AuditPrivacy/AuditTypes scan sets.  Negative cases
# assert the expected diagnostic with PASS_REGULAR_EXPRESSION; WILL_FAIL is
# deliberately not combined with it (that would invert a matching case back
# into a failure).
# ---------------------------------------------------------------------------
set(_RTX_AUDIT_SELFTEST_DIR "${CMAKE_BINARY_DIR}/audit-selftest")

# -- AuditTypes: positive (justified type + alias inventory) -----------------
set(_case "${_RTX_AUDIT_SELFTEST_DIR}/types/positive")
file(MAKE_DIRECTORY "${_case}/include")
file(WRITE "${_case}/include/sample.h"
"// @rtx-type-justification
// Category: Domain-Model
// Why-Std-Fails: self-test needs one named type with its own reason
// Invariant: the type name is never empty
struct SelfTestType {};
using SelfTestTuple = std::tuple<int, float>;
")
add_test(NAME audit_types_positive
    COMMAND "${CMAKE_COMMAND}" "-DROOT=${_case}" -P "${CMAKE_SOURCE_DIR}/cmake/AuditTypes.cmake")
add_test(NAME audit_types_inventory_report_only
    COMMAND "${CMAKE_COMMAND}" "-DROOT=${_case}" -P "${CMAKE_SOURCE_DIR}/cmake/AuditTypes.cmake")
set_tests_properties(audit_types_inventory_report_only PROPERTIES
    PASS_REGULAR_EXPRESSION "aliases: tuple=1 variant=0 pair=0 function=0")

# -- AuditTypes: negative (missing justification must still fail) ------------
set(_case "${_RTX_AUDIT_SELFTEST_DIR}/types/negative")
file(MAKE_DIRECTORY "${_case}/include")
file(WRITE "${_case}/include/bad.h" "struct MissingJustification {};
")
add_test(NAME audit_types_negative
    COMMAND "${CMAKE_COMMAND}" "-DROOT=${_case}" -P "${CMAKE_SOURCE_DIR}/cmake/AuditTypes.cmake")
set_tests_properties(audit_types_negative PROPERTIES
    PASS_REGULAR_EXPRESSION "rtx-type-justification")

# -- AuditTypes: anonymous aggregate typedef guard ---------------------------
set(_case "${CMAKE_SOURCE_DIR}/tests/audit_fixtures/typedef/tagged")
add_test(NAME audit_types_typedef_tagged
    COMMAND "${CMAKE_COMMAND}" "-DROOT=${_case}" -P "${CMAKE_SOURCE_DIR}/cmake/AuditTypes.cmake")

set(_case "${CMAKE_SOURCE_DIR}/tests/audit_fixtures/typedef/anonymous")
add_test(NAME audit_types_typedef_anonymous
    COMMAND "${CMAKE_COMMAND}" "-DROOT=${_case}" -P "${CMAKE_SOURCE_DIR}/cmake/AuditTypes.cmake")
set_tests_properties(audit_types_typedef_anonymous PROPERTIES
    PASS_REGULAR_EXPRESSION "anonymous aggregate typedef")

# -- AuditGlobals: fixture-based positive/negative ----------------------------
set(_case "${CMAKE_SOURCE_DIR}/tests/audit_fixtures/globals/clean")
add_test(NAME audit_globals_clean
    COMMAND "${CMAKE_COMMAND}" "-DROOT=${_case}" -P "${CMAKE_SOURCE_DIR}/cmake/AuditGlobals.cmake")

set(_case "${CMAKE_SOURCE_DIR}/tests/audit_fixtures/globals/violation")
add_test(NAME audit_globals_violation
    COMMAND "${CMAKE_COMMAND}" "-DROOT=${_case}" -P "${CMAKE_SOURCE_DIR}/cmake/AuditGlobals.cmake")
set_tests_properties(audit_globals_violation PROPERTIES
    PASS_REGULAR_EXPRESSION "unallowlisted mutable global")

# -- AuditSloc: `#` lines are preprocessor, not comments ----------------------
set(_case "${_RTX_AUDIT_SELFTEST_DIR}/sloc/preproc")
file(MAKE_DIRECTORY "${_case}/src")
file(WRITE "${_case}/src/sample.cpp" "#include <vector>
// line comment
int value = 0;
")
add_test(NAME audit_sloc_preproc
    COMMAND "${CMAKE_COMMAND}" "-DROOT=${_case}" -P "${CMAKE_SOURCE_DIR}/cmake/AuditSloc.cmake")
set_tests_properties(audit_sloc_preproc PROPERTIES
    PASS_REGULAR_EXPRESSION "Preprocessor Lines: *1 ")
add_test(NAME audit_sloc_preproc_not_comment
    COMMAND "${CMAKE_COMMAND}" "-DROOT=${_case}" -P "${CMAKE_SOURCE_DIR}/cmake/AuditSloc.cmake")
set_tests_properties(audit_sloc_preproc_not_comment PROPERTIES
    PASS_REGULAR_EXPRESSION "Semantic Comments: *1 ")

# -- AuditSloc: a block comment opened after code is tracked ------------------
set(_case "${_RTX_AUDIT_SELFTEST_DIR}/sloc/block-comment")
file(MAKE_DIRECTORY "${_case}/src")
file(WRITE "${_case}/src/block.cpp" "int a; /* open
continued
*/
int b;
")
add_test(NAME audit_sloc_block_comment
    COMMAND "${CMAKE_COMMAND}" "-DROOT=${_case}" -P "${CMAKE_SOURCE_DIR}/cmake/AuditSloc.cmake")
set_tests_properties(audit_sloc_block_comment PROPERTIES
    PASS_REGULAR_EXPRESSION "Pure SLOC \\(Full Repo\\): *2 ")

# -- AuditGlobals: positive (no mutable state) --------------------------------
set(_case "${_RTX_AUDIT_SELFTEST_DIR}/globals/positive")
file(MAKE_DIRECTORY "${_case}/src")
file(WRITE "${_case}/src/clean.cpp" "int add(int a, int b) { return a + b; }
")
add_test(NAME audit_globals_positive
    COMMAND "${CMAKE_COMMAND}" "-DROOT=${_case}" -P "${CMAKE_SOURCE_DIR}/cmake/AuditGlobals.cmake")

# -- AuditGlobals: negative (unallowlisted namespace-scope global) ------------
set(_case "${_RTX_AUDIT_SELFTEST_DIR}/globals/unlisted")
file(MAKE_DIRECTORY "${_case}/src")
file(WRITE "${_case}/src/unlisted.cpp" "int g_state = 0;
")
add_test(NAME audit_globals_unlisted
    COMMAND "${CMAKE_COMMAND}" "-DROOT=${_case}" -P "${CMAKE_SOURCE_DIR}/cmake/AuditGlobals.cmake")
set_tests_properties(audit_globals_unlisted PROPERTIES
    PASS_REGULAR_EXPRESSION "unallowlisted")

# -- AuditGlobals: negative (function-local thread_local is static state) ----
set(_case "${_RTX_AUDIT_SELFTEST_DIR}/globals/thread-local")
file(MAKE_DIRECTORY "${_case}/src")
file(WRITE "${_case}/src/thread_local.cpp" "void f() {
    thread_local int tls_state = 0;
}
")
add_test(NAME audit_globals_thread_local
    COMMAND "${CMAKE_COMMAND}" "-DROOT=${_case}" -P "${CMAKE_SOURCE_DIR}/cmake/AuditGlobals.cmake")
set_tests_properties(audit_globals_thread_local PROPERTIES
    PASS_REGULAR_EXPRESSION "static-local")

# -- AuditGlobals: negative (constructor arguments are not a parameter list) --
set(_case "${_RTX_AUDIT_SELFTEST_DIR}/globals/static-ctor")
file(MAKE_DIRECTORY "${_case}/src")
file(WRITE "${_case}/src/static_ctor.cpp" "struct Foo { Foo(int); };
void f() {
    static Foo instance(42);
}
")
add_test(NAME audit_globals_static_ctor
    COMMAND "${CMAKE_COMMAND}" "-DROOT=${_case}" -P "${CMAKE_SOURCE_DIR}/cmake/AuditGlobals.cmake")
set_tests_properties(audit_globals_static_ctor PROPERTIES
    PASS_REGULAR_EXPRESSION "static-local")

# -- AuditGlobals: negative (seeding a registered file exceeds its pin) ------
set(_case "${_RTX_AUDIT_SELFTEST_DIR}/globals/seeded-registered")
file(MAKE_DIRECTORY "${_case}/src/shim/ngx_bridge")
file(READ "${CMAKE_SOURCE_DIR}/src/shim/ngx_bridge/p010_pack_runtime.cpp" _seeded_source)
file(WRITE "${_case}/src/shim/ngx_bridge/p010_pack_runtime.cpp" "${_seeded_source}
bool g_new_flag = false;
")
add_test(NAME audit_globals_seeded_registered_file
    COMMAND "${CMAKE_COMMAND}" "-DROOT=${_case}" -P "${CMAKE_SOURCE_DIR}/cmake/AuditGlobals.cmake")
set_tests_properties(audit_globals_seeded_registered_file PROPERTIES
    PASS_REGULAR_EXPRESSION "pinned")

# -- AuditLayers: positive (current tree respects the L4/L3/L1 boundaries) ---
add_test(NAME audit_layers_positive
    COMMAND "${CMAKE_COMMAND}" "-DROOT=${CMAKE_SOURCE_DIR}" -P "${CMAKE_SOURCE_DIR}/cmake/AuditLayers.cmake")

# -- AuditLayers: negative (L4 relative include crosses gui -> web) -----------
set(_case "${_RTX_AUDIT_SELFTEST_DIR}/layers/r1-relative")
file(MAKE_DIRECTORY "${_case}/src/gui" "${_case}/src/web")
file(WRITE "${_case}/src/web/b.h" "")
file(WRITE "${_case}/src/gui/a.h" "#include \"../web/b.h\"
")
add_test(NAME audit_layers_r1_relative
    COMMAND "${CMAKE_COMMAND}" "-DROOT=${_case}" -P "${CMAKE_SOURCE_DIR}/cmake/AuditLayers.cmake")
set_tests_properties(audit_layers_r1_relative PROPERTIES
    PASS_REGULAR_EXPRESSION "L4 gui includes L4 web")

# -- AuditLayers: negative (L4 include-dir form crosses cli -> web) -----------
set(_case "${_RTX_AUDIT_SELFTEST_DIR}/layers/r1-include-dir")
file(MAKE_DIRECTORY "${_case}/src/cli" "${_case}/src/web")
file(WRITE "${_case}/src/web/b.h" "")
file(WRITE "${_case}/src/cli/a.cpp" "#include <web/b.h>
")
add_test(NAME audit_layers_r1_include_dir
    COMMAND "${CMAKE_COMMAND}" "-DROOT=${_case}" -P "${CMAKE_SOURCE_DIR}/cmake/AuditLayers.cmake")
set_tests_properties(audit_layers_r1_include_dir PROPERTIES
    PASS_REGULAR_EXPRESSION "L4 cli includes L4 web")

# -- AuditLayers: negative (L1 shim reaches up into L4 gui) -------------------
set(_case "${_RTX_AUDIT_SELFTEST_DIR}/layers/r1-low-to-l4")
file(MAKE_DIRECTORY "${_case}/src/shim" "${_case}/src/gui")
file(WRITE "${_case}/src/gui/z.h" "")
file(WRITE "${_case}/src/shim/y.cpp" "#include <gui/z.h>
")
add_test(NAME audit_layers_r1_low_to_l4
    COMMAND "${CMAKE_COMMAND}" "-DROOT=${_case}" -P "${CMAKE_SOURCE_DIR}/cmake/AuditLayers.cmake")
set_tests_properties(audit_layers_r1_low_to_l4 PROPERTIES
    PASS_REGULAR_EXPRESSION "shim includes L4 gui")

# -- AuditLayers: negative (public include/rtx header includes src/) ----------
set(_case "${_RTX_AUDIT_SELFTEST_DIR}/layers/r2-public-to-src")
file(MAKE_DIRECTORY "${_case}/include/rtx" "${_case}/src/core")
file(WRITE "${_case}/src/core/impl.h" "")
file(WRITE "${_case}/include/rtx/pub.h" "#include <core/impl.h>
")
add_test(NAME audit_layers_r2_public_to_src
    COMMAND "${CMAKE_COMMAND}" "-DROOT=${_case}" -P "${CMAKE_SOURCE_DIR}/cmake/AuditLayers.cmake")
set_tests_properties(audit_layers_r2_public_to_src PROPERTIES
    PASS_REGULAR_EXPRESSION "R2 include/rtx -> src: FAIL")

# -- AuditLayers: negative (C ABI header includes a C++ header) ---------------
set(_case "${_RTX_AUDIT_SELFTEST_DIR}/layers/r3-c-abi")
file(MAKE_DIRECTORY "${_case}/include/shim")
file(WRITE "${_case}/include/shim/rtx_shim_abi.h" "#include <string>
")
add_test(NAME audit_layers_r3_c_abi
    COMMAND "${CMAKE_COMMAND}" "-DROOT=${_case}" -P "${CMAKE_SOURCE_DIR}/cmake/AuditLayers.cmake")
set_tests_properties(audit_layers_r3_c_abi PROPERTIES
    PASS_REGULAR_EXPRESSION "R3 C ABI headers include/shim: FAIL")

# -- AuditLayers: negative (new windows.h owner in include/rtx) ---------------
set(_case "${_RTX_AUDIT_SELFTEST_DIR}/layers/r4-windows")
file(MAKE_DIRECTORY "${_case}/include/rtx")
file(WRITE "${_case}/include/rtx/new_owner.h" "#include <windows.h>
")
add_test(NAME audit_layers_r4_windows
    COMMAND "${CMAKE_COMMAND}" "-DROOT=${_case}" -P "${CMAKE_SOURCE_DIR}/cmake/AuditLayers.cmake")
set_tests_properties(audit_layers_r4_windows PROPERTIES
    PASS_REGULAR_EXPRESSION "R4 windows.h owners in include/rtx: FAIL")

# -- AuditLayers: negative (same basename in two dirs is ambiguous) -----------
set(_case "${_RTX_AUDIT_SELFTEST_DIR}/layers/ambiguous")
file(MAKE_DIRECTORY "${_case}/src/gui" "${_case}/src/core" "${_case}/src/io")
file(WRITE "${_case}/src/core/dup.h" "")
file(WRITE "${_case}/src/io/dup.h" "")
file(WRITE "${_case}/src/gui/x.cpp" "#include \"dup.h\"
")
add_test(NAME audit_layers_ambiguous
    COMMAND "${CMAKE_COMMAND}" "-DROOT=${_case}" -P "${CMAKE_SOURCE_DIR}/cmake/AuditLayers.cmake")
set_tests_properties(audit_layers_ambiguous PROPERTIES
    PASS_REGULAR_EXPRESSION "ambiguous include")

install(TARGETS CineRTX rtx_ngx_bridge RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
if(RTX_NGX_VSR_DLL AND EXISTS "${RTX_NGX_VSR_DLL}")
    install(FILES "${RTX_NGX_VSR_DLL}" "${RTX_NGX_TRUEHDR_DLL}"
        DESTINATION "${CMAKE_INSTALL_BINDIR}/plugins/nvidia_rtx")
endif()
install(DIRECTORY include/rtx DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
    FILES_MATCHING PATTERN "*.h")
install(DIRECTORY include/shim DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
    FILES_MATCHING PATTERN "*.h")
install(FILES LICENSE LICENSE-MIT LICENSE-APACHE COPYING.EXCEPTION
    DESTINATION "${CMAKE_INSTALL_DATADIR}/cinertx")
