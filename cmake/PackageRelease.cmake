# SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
# Copyright (C) 2026 RTX Transcode Engine contributors
#
# Native CMake portable release packager (Ruling 064 / Wave 12.4 hardened).
# Usage:
#   cmake -DBUILD_DIR=.vs/build/cmake/windows-msvc-ninja -P cmake/PackageRelease.cmake

get_filename_component(REPO_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
if(NOT DEFINED OUTPUT_DIR OR "${OUTPUT_DIR}" STREQUAL "")
    set(OUTPUT_DIR "${REPO_ROOT}/.vs/build/dist")
endif()
get_filename_component(OUTPUT_DIR "${OUTPUT_DIR}" ABSOLUTE BASE_DIR "${CMAKE_BINARY_DIR}")

if(NOT DEFINED BUILD_DIR OR "${BUILD_DIR}" STREQUAL "")
    set(BUILD_DIR "${REPO_ROOT}/.vs/build/cmake/windows-msvc-ninja")
endif()
get_filename_component(BUILD_DIR "${BUILD_DIR}" ABSOLUTE BASE_DIR "${CMAKE_BINARY_DIR}")

if(NOT DEFINED VERSION OR "${VERSION}" STREQUAL "")
    file(READ "${REPO_ROOT}/CMakeLists.txt" _cmake_txt)
    if(_cmake_txt MATCHES "project[ \t\r\n]*\\([ \t\r\n]*CineRTX[ \t\r\n]+VERSION[ \t\r\n]+([0-9]+\\.[0-9]+\\.[0-9]+)")
        set(VERSION "${CMAKE_MATCH_1}")
    else()
        set(VERSION "0.4.0")
    endif()
endif()

set(PLATFORM "windows-x64")
set(EXE_NAME "CineRTX.exe")

if(NOT EXISTS "${BUILD_DIR}/${EXE_NAME}")
    message(FATAL_ERROR "[PackageRelease] Primary executable not found: ${BUILD_DIR}/${EXE_NAME}")
endif()

# Toolchain provenance for the release manifest's "components" object.
# Versions only: host paths and user names must never reach manifest.json.
# Sources are CMake artifacts under BUILD_DIR (CMakeCache.txt and
# CMakeFiles/*/CMakeCXXCompiler.cmake), plus `ninja --version` and the fxc
# PE file version.  Every value is mandatory: a missing version aborts the
# package instead of silently emitting an empty component.
set(_cmake_version "${CMAKE_VERSION}")
if(_cmake_version STREQUAL "")
    message(FATAL_ERROR "[PackageRelease] Component 'cmake' unavailable: CMAKE_VERSION is empty")
endif()

set(_cmake_cache "${BUILD_DIR}/CMakeCache.txt")
if(NOT EXISTS "${_cmake_cache}")
    message(FATAL_ERROR "[PackageRelease] Component versions unavailable: missing ${_cmake_cache}")
endif()
function(_pkg_cache_value _name _out)
    file(STRINGS "${_cmake_cache}" _entries REGEX "^${_name}:[^=]*=")
    if(NOT _entries)
        set(${_out} "" PARENT_SCOPE)
        return()
    endif()
    list(GET _entries 0 _entry)
    string(REGEX REPLACE "^[^=]*=" "" _value "${_entry}")
    set(${_out} "${_value}" PARENT_SCOPE)
endfunction()

# MSVC cl: CMake records the compiler id and version in the build tree.
file(GLOB _cxx_compiler_files "${BUILD_DIR}/CMakeFiles/*/CMakeCXXCompiler.cmake")
list(SORT _cxx_compiler_files)
if(NOT _cxx_compiler_files)
    message(FATAL_ERROR "[PackageRelease] Component 'msvc_cl' unavailable: no CMakeCXXCompiler.cmake under ${BUILD_DIR}/CMakeFiles")
endif()
list(GET _cxx_compiler_files 0 _cxx_compiler_file)
file(STRINGS "${_cxx_compiler_file}" _cxx_compiler_id_line REGEX "^set\\(CMAKE_CXX_COMPILER_ID \"[^\"]+\"\\)$")
file(STRINGS "${_cxx_compiler_file}" _msvc_cl_line REGEX "^set\\(CMAKE_CXX_COMPILER_VERSION \"[^\"]+\"\\)$")
if(NOT _cxx_compiler_id_line MATCHES "\"MSVC\"" OR NOT _msvc_cl_line)
    message(FATAL_ERROR "[PackageRelease] Component 'msvc_cl' unavailable: build compiler is not MSVC")
endif()
list(GET _msvc_cl_line 0 _msvc_cl_line)
string(REGEX REPLACE "^set\\(CMAKE_CXX_COMPILER_VERSION \"([^\"]+)\"\\)$" "\\1" _msvc_cl_version "${_msvc_cl_line}")

# Ninja: the exact executable this build tree uses, queried for its version.
_pkg_cache_value(CMAKE_MAKE_PROGRAM _ninja_exe)
if(_ninja_exe STREQUAL "")
    message(FATAL_ERROR "[PackageRelease] Component 'ninja' unavailable: CMAKE_MAKE_PROGRAM missing from CMakeCache.txt")
endif()
execute_process(
    COMMAND "${_ninja_exe}" --version
    OUTPUT_VARIABLE _ninja_version
    ERROR_VARIABLE _ninja_error
    RESULT_VARIABLE _ninja_rc
    OUTPUT_STRIP_TRAILING_WHITESPACE)
string(STRIP "${_ninja_version}" _ninja_version)
if(NOT _ninja_rc EQUAL 0 OR NOT _ninja_version MATCHES "^[0-9]+\\.[0-9]+")
    message(FATAL_ERROR "[PackageRelease] Component 'ninja' unavailable: '${_ninja_exe} --version' failed (rc=${_ninja_rc})")
endif()

# Windows SDK: the version directory of the resource compiler (or mt.exe).
_pkg_cache_value(CMAKE_RC_COMPILER _sdk_tool)
if(_sdk_tool STREQUAL "")
    _pkg_cache_value(CMAKE_MT _sdk_tool)
endif()
string(REPLACE "\\" "/" _sdk_tool "${_sdk_tool}")
if(NOT _sdk_tool MATCHES "Windows Kits/[0-9]+/bin/([0-9]+\\.[0-9]+\\.[0-9]+\\.[0-9]+)/")
    message(FATAL_ERROR "[PackageRelease] Component 'windows_sdk' unavailable from CMAKE_RC_COMPILER/CMAKE_MT")
endif()
set(_windows_sdk_version "${CMAKE_MATCH_1}")

# fxc: PE file version of the compiler the build actually configured.
_pkg_cache_value(FXC_EXECUTABLE _fxc_exe)
if(_fxc_exe STREQUAL "")
    message(FATAL_ERROR "[PackageRelease] Component 'fxc' unavailable: FXC_EXECUTABLE missing from CMakeCache.txt")
endif()
execute_process(
    COMMAND powershell.exe -NoProfile -NonInteractive -Command
        "[System.Diagnostics.FileVersionInfo]::GetVersionInfo('${_fxc_exe}').FileVersion"
    OUTPUT_VARIABLE _fxc_version_raw
    ERROR_VARIABLE _fxc_error
    RESULT_VARIABLE _fxc_rc
    OUTPUT_STRIP_TRAILING_WHITESPACE)
string(REGEX MATCH "[0-9]+\\.[0-9]+\\.[0-9]+\\.[0-9]+" _fxc_version "${_fxc_version_raw}")
if(NOT _fxc_rc EQUAL 0 OR _fxc_version STREQUAL "")
    message(FATAL_ERROR "[PackageRelease] Component 'fxc' unavailable: cannot read the file version of FXC_EXECUTABLE")
endif()

set(_components_json "  \"components\": {\n")
string(APPEND _components_json "    \"msvc_cl\": \"${_msvc_cl_version}\",\n")
string(APPEND _components_json "    \"cmake\": \"${_cmake_version}\",\n")
string(APPEND _components_json "    \"ninja\": \"${_ninja_version}\",\n")
string(APPEND _components_json "    \"windows_sdk\": \"${_windows_sdk_version}\",\n")
string(APPEND _components_json "    \"fxc\": \"${_fxc_version}\"\n")
string(APPEND _components_json "  },\n")

# Run Phase 13 hard audit gates before packaging
foreach(_audit_script "AuditSpdx.cmake" "AuditTypes.cmake" "AuditSloc.cmake" "AuditPrivacy.cmake" "ContractGuard.cmake")
    if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/${_audit_script}")
        execute_process(
            COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_CURRENT_LIST_DIR}/${_audit_script}"
            WORKING_DIRECTORY "${REPO_ROOT}"
            RESULT_VARIABLE _audit_rc)
        if(NOT _audit_rc EQUAL 0)
            message(FATAL_ERROR "[PackageRelease] Pre-package gate failed: ${_audit_script} (rc=${_audit_rc})")
        endif()
    endif()
endforeach()

file(GLOB _i18n_locale_files "${REPO_ROOT}/locales/*.json")
list(SORT _i18n_locale_files)
execute_process(
    COMMAND "${CMAKE_COMMAND}"
        "-DI18N_LOCALE_FILES=${_i18n_locale_files}"
        "-DI18N_STRID_HEADER=${REPO_ROOT}/include/rtx/i18n.h"
        -DI18N_REQUIRE_FINAL=ON
        -DI18N_VALIDATE_ONLY=ON
        -P "${CMAKE_CURRENT_LIST_DIR}/GenerateI18n.cmake"
    WORKING_DIRECTORY "${REPO_ROOT}"
    RESULT_VARIABLE _i18n_rc)
if(NOT _i18n_rc EQUAL 0)
    message(FATAL_ERROR "[PackageRelease] Locale validation failed; active messages must be reviewed and marked final")
endif()

if(PLATFORM STREQUAL "windows-x64" AND EXISTS "${CMAKE_CURRENT_LIST_DIR}/AuditImports.cmake")
    execute_process(
        COMMAND "${CMAKE_COMMAND}"
            "-DTARGET_BIN=${BUILD_DIR}/${EXE_NAME}"
            -P "${CMAKE_CURRENT_LIST_DIR}/AuditImports.cmake"
        WORKING_DIRECTORY "${REPO_ROOT}"
        RESULT_VARIABLE _gui_imp_rc)
    if(NOT _gui_imp_rc EQUAL 0)
        message(FATAL_ERROR "[PackageRelease] Single-EXE AuditImports gate failed for ${EXE_NAME} (rc=${_gui_imp_rc})")
    endif()
endif()

set(PKG_NAME "CineRTX-v${VERSION}-${PLATFORM}")
set(STAGE_DIR "${OUTPUT_DIR}/${PKG_NAME}")
get_filename_component(STAGE_DIR "${STAGE_DIR}" ABSOLUTE)

file(REMOVE_RECURSE "${STAGE_DIR}")
file(MAKE_DIRECTORY "${STAGE_DIR}" "${OUTPUT_DIR}")

file(COPY "${BUILD_DIR}/${EXE_NAME}" DESTINATION "${STAGE_DIR}")
if(EXISTS "${BUILD_DIR}/rtx_ngx_bridge.dll")
    file(COPY "${BUILD_DIR}/rtx_ngx_bridge.dll" DESTINATION "${STAGE_DIR}")
endif()
if(EXISTS "${BUILD_DIR}/nvngx_vsr.dll")
    file(COPY "${BUILD_DIR}/nvngx_vsr.dll" DESTINATION "${STAGE_DIR}")
endif()
if(EXISTS "${BUILD_DIR}/nvngx_truehdr.dll")
    file(COPY "${BUILD_DIR}/nvngx_truehdr.dll" DESTINATION "${STAGE_DIR}")
endif()
# The NVIDIA DLLs ship unmodified as separate files; the RTX Video SDK EULA (section 2c)
# requires its terms to accompany any distribution.  The CI package job has no
# configure step, so the EULA travels with the portable artifact and is found
# next to the binaries first; the SDK cache directory is the local-build fallback.
if(EXISTS "${STAGE_DIR}/nvngx_vsr.dll")
    set(_nvidia_eula_candidates
        "${BUILD_DIR}/NVIDIA_RTX_Video_SDK_License.pdf"
        "${REPO_ROOT}/.vs/build/external/rtx_video_sdk/NVIDIA_RTX_Video_SDK_License.pdf")
    _pkg_cache_value(RTX_VIDEO_SDK_ROOT _rtx_video_sdk_root)
    if(NOT _rtx_video_sdk_root STREQUAL "")
        list(APPEND _nvidia_eula_candidates "${_rtx_video_sdk_root}/NVIDIA_RTX_Video_SDK_License.pdf")
    endif()
    set(_nvidia_eula "")
    foreach(_candidate IN LISTS _nvidia_eula_candidates)
        if(EXISTS "${_candidate}")
            set(_nvidia_eula "${_candidate}")
            break()
        endif()
    endforeach()
    if(_nvidia_eula STREQUAL "")
        message(FATAL_ERROR "[PackageRelease] RTX Video SDK license missing; looked in: ${_nvidia_eula_candidates}")
    endif()
    file(COPY_FILE "${_nvidia_eula}" "${STAGE_DIR}/NVIDIA_RTX_Video_SDK_License.pdf")
endif()
if(EXISTS "${BUILD_DIR}/plugins")
    file(COPY "${BUILD_DIR}/plugins" DESTINATION "${STAGE_DIR}")
endif()
# TensorRT runtime DLLs are staged under plugins/nvidia_rtx when the build host
# provides the SDK.  Their license text is not part of the extracted SDK, so a
# missing text is reported instead of silently shipping unlicensed binaries.
if(EXISTS "${STAGE_DIR}/plugins/nvidia_rtx")
    _pkg_cache_value(RTX_TENSORRT_ROOT _trt_root)
    set(_trt_license "")
    foreach(_candidate "${_trt_root}/LICENSE.txt" "${_trt_root}/license.txt" "${_trt_root}/doc/LICENSE.txt")
        if(EXISTS "${_candidate}")
            set(_trt_license "${_candidate}")
            break()
        endif()
    endforeach()
    if(_trt_license STREQUAL "")
        message(WARNING
            "[PackageRelease] TensorRT runtime staged under plugins/nvidia_rtx but no TensorRT "
            "license text exists under '${_trt_root}'; redistribution stays subject to NVIDIA's terms")
    else()
        file(COPY_FILE "${_trt_license}" "${STAGE_DIR}/TensorRT-LICENSE.txt")
    endif()
endif()

foreach(_doc "README.md" "LICENSE" "LICENSE-MIT" "LICENSE-APACHE" "COPYING.EXCEPTION")
    if(EXISTS "${REPO_ROOT}/${_doc}")
        file(COPY "${REPO_ROOT}/${_doc}" DESTINATION "${STAGE_DIR}")
    endif()
endforeach()
# CineRTX.exe statically contains LGPL-2.1-or-later FFmpeg (COPYING.EXCEPTION FFmpeg paragraph);
# the matching LGPL-2.1 text plus the GPLv3/LGPLv3 texts for the "or later" option must accompany the binary.
foreach(_lic "COPYING.GPLv3" "COPYING.LGPLv3" "COPYING.LGPLv2.1")
    if(NOT EXISTS "${REPO_ROOT}/third_party/ffmpeg/${_lic}")
        message(FATAL_ERROR "[PackageRelease] License text missing: third_party/ffmpeg/${_lic}")
    endif()
    file(COPY_FILE "${REPO_ROOT}/third_party/ffmpeg/${_lic}" "${STAGE_DIR}/${_lic}")
endforeach()
# ISSUE-047: the third-party notice register ships with every package.
if(NOT EXISTS "${REPO_ROOT}/THIRD_PARTY_NOTICES.md")
    message(FATAL_ERROR "[PackageRelease] Third-party notices missing: THIRD_PARTY_NOTICES.md")
endif()
file(COPY_FILE "${REPO_ROOT}/THIRD_PARTY_NOTICES.md" "${STAGE_DIR}/THIRD_PARTY_NOTICES.md")
if(EXISTS "${REPO_ROOT}/docs/readme/README_zh.md")
    file(COPY_FILE "${REPO_ROOT}/docs/readme/README_zh.md" "${STAGE_DIR}/README_zh.md")
endif()

if(EXISTS "${REPO_ROOT}/include")
    file(COPY "${REPO_ROOT}/include" DESTINATION "${STAGE_DIR}")
endif()

# RA-5: every third-party binary in the package must be declared in the notice
# table, and every required declaration must exist in the package.
execute_process(
    COMMAND "${CMAKE_COMMAND}"
        "-DNOTICE_FILE=${STAGE_DIR}/THIRD_PARTY_NOTICES.md"
        "-DSTAGE_DIR=${STAGE_DIR}"
        -P "${CMAKE_CURRENT_LIST_DIR}/VerifyPackageNotices.cmake"
    WORKING_DIRECTORY "${REPO_ROOT}"
    RESULT_VARIABLE _notices_rc)
if(NOT _notices_rc EQUAL 0)
    message(FATAL_ERROR "[PackageRelease] Package/notice verification failed (rc=${_notices_rc})")
endif()

# RA-6: durable FFmpeg build record.  A prebuilt prefix keeps no config.mak, so
# the pinned configure recipe in cmake/RtxFfmpegScriptMsvc.cmake is extracted
# verbatim rather than transcribed by hand.
set(_ffmpeg_configure_text "<configure block not found in cmake/RtxFfmpegScriptMsvc.cmake>")
if(EXISTS "${REPO_ROOT}/cmake/RtxFfmpegScriptMsvc.cmake")
    file(READ "${REPO_ROOT}/cmake/RtxFfmpegScriptMsvc.cmake" _ffmpeg_recipe)
    # Build the markers without expanding ${...}: ASCII 36 is '$'.
    string(ASCII 36 _dollar)
    set(_configure_begin_marker "sh \"${_dollar}{SRC_DIR}/configure\"")
    set(_configure_end_marker "--extra-ldflags=\"${_dollar}{RTX_EXTRA_LDFLAGS}\"")
    string(FIND "${_ffmpeg_recipe}" "${_configure_begin_marker}" _configure_begin)
    string(FIND "${_ffmpeg_recipe}" "${_configure_end_marker}" _configure_end)
    if(_configure_begin GREATER -1 AND _configure_end GREATER _configure_begin)
        string(LENGTH "${_configure_end_marker}" _configure_end_len)
        math(EXPR _configure_len "${_configure_end} - ${_configure_begin} + ${_configure_end_len}")
        string(SUBSTRING "${_ffmpeg_recipe}" ${_configure_begin} ${_configure_len} _ffmpeg_configure_text)
    endif()
endif()
set(_ffmpeg_commit "<unavailable: submodule not checked out>")
find_package(Git QUIET)
if(GIT_FOUND AND EXISTS "${REPO_ROOT}/third_party/ffmpeg/.git")
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" -C "${REPO_ROOT}/third_party/ffmpeg" rev-parse HEAD
        OUTPUT_VARIABLE _ffmpeg_commit
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
        RESULT_VARIABLE _ffmpeg_git_rc)
    if(NOT _ffmpeg_git_rc EQUAL 0)
        set(_ffmpeg_commit "<unavailable: git rev-parse failed>")
    endif()
endif()
file(WRITE "${STAGE_DIR}/FFMPEG_BUILD_RECORD.txt"
"FFmpeg build record for CineRTX v${VERSION} (${PLATFORM})
======================================================================
FFmpeg is statically linked into CineRTX.exe.
Declared license: LGPL-2.1-or-later (GPL-2.0-or-later if configured with --enable-gpl).
Submodule commit: ${_ffmpeg_commit}

Configure recipe (verbatim from cmake/RtxFfmpegScriptMsvc.cmake):
${_ffmpeg_configure_text}

Notes:
- This record reproduces the pinned recipe.  A prebuilt FFmpeg prefix supplied
  by the build host keeps no ffbuild/config.mak, so the codecs actually enabled
  in that binary cannot be reconstructed from the package alone.
- The package ships COPYING.LGPLv2.1 (the declared license), plus
  COPYING.GPLv3 and COPYING.LGPLv3 for the \"or later\" option.
")

# Generate transparent release notes including rtx_ngx_bridge.dll vendor static IAT disclosure (Ruling 064)
set(_release_notes
"CineRTX v${VERSION} (${PLATFORM}) — Portable Release Notes
========================================================================

1. Included Binaries & Static System DLL Footprint (Phase 13 Audited)
   - CineRTX.exe (Unified Desktop 3+1 Workstation & Headless CLI):
     Physical static IAT == 2 DLLs: kernel32.dll + ws2_32.dll (WebUI transport, SPEC §4.3)
     + 1 MSVC STL C++20/26 synchronization API Set: api-ms-win-core-synch-l1-2-0.dll
     (All GUI/D3D12/Audio/NVOF/NGX APIs are loaded dynamically via LoadLibraryExW with LOAD_LIBRARY_SEARCH_SYSTEM32; headless CLI invocations load zero GUI DLLs.)

2. Vendor Boundary Disclosure (rtx_ngx_bridge.dll, nvngx_vsr.dll, nvngx_truehdr.dll)
   - rtx_ngx_bridge.dll is the isolated dynamic bridge for NVIDIA RTX Video SDK
     and TensorRT RIFE, licensed under MIT OR Apache-2.0 (its C ABI boundary),
     while the CineRTX core that loads it remains GPL-3.0-or-later WITH Plugin-Exception.
   - nvngx_vsr.dll and nvngx_truehdr.dll are NVIDIA RTX Video SDK runtime files,
     redistributed unmodified as separate files under NVIDIA_RTX_Video_SDK_License.pdf.
   - Its static import table contains 3 Windows system DLLs required by NVIDIA's
     proprietary static stub library (nvsdk_ngx_s.lib, e.g. NGXGetPathFromRegistry):
       1) KERNEL32.dll
       2) USER32.dll
       3) ADVAPI32.dll
   - CineRTX.exe remains strictly isolated from nvsdk_ngx_s.lib and carries zero
     static ADVAPI32.dll, USER32.dll, GDI32.dll, or BCRYPT.dll imports.

3. Source Availability (GPL-3.0-or-later WITH Plugin-Exception; FFmpeg under LGPL-2.1-or-later)
   - Included license texts: COPYING.GPLv3, COPYING.LGPLv3, COPYING.LGPLv2.1, LICENSE, COPYING.EXCEPTION.
   - Third-party notices: THIRD_PARTY_NOTICES.md. SBOM: SBOM.cdx.json.
   - FFmpeg build record: FFMPEG_BUILD_RECORD.txt.
   - Corresponding Source for CineRTX.exe (including the statically linked FFmpeg)
     is available at https://github.com/zhaotong96/CineRTX for version v${VERSION}.
   - FFmpeg source is the pinned third_party/ffmpeg submodule commit of that repository.
   - Written offer: for at least three years from the release date, the
     Corresponding Source is available from the same repository tag, or on
     request through the repository issue tracker.

4. Integrity Verification
   - Verify SHA-256 digests against SHA256SUMS.txt or manifest.json.
")
file(WRITE "${STAGE_DIR}/RELEASE_NOTES.txt" "${_release_notes}")

# RA-9: CycloneDX SBOM covering every staged file and the known third-party
# components.  Deterministic: sorted files, no timestamp, no random serial.
set(_sbom_components "")
if(EXISTS "${REPO_ROOT}/third_party/ffmpeg/RELEASE")
    file(READ "${REPO_ROOT}/third_party/ffmpeg/RELEASE" _ffmpeg_release)
    string(STRIP "${_ffmpeg_release}" _ffmpeg_release)
else()
    set(_ffmpeg_release "")
endif()
list(APPEND _sbom_components
    "FFmpeg|${_ffmpeg_release}|LGPL-2.1-or-later|https://ffmpeg.org|Statically linked into CineRTX.exe")
list(APPEND _sbom_components
    "SVT-AV1||BSD-3-Clause-Clear|https://gitlab.com/AOMediaCodec/SVT-AV1|Linked only when the FFmpeg static prefix provides SvtAv1Enc.lib")
if(EXISTS "${STAGE_DIR}/nvngx_vsr.dll")
    list(APPEND _sbom_components
        "NVIDIA RTX Video SDK runtime||NVIDIA RTX Video SDK License|https://developer.nvidia.com/rtx-video-sdk|Proprietary runtime redistributed under the NVIDIA RTX Video SDK License")
endif()
if(EXISTS "${STAGE_DIR}/plugins/nvidia_rtx")
    _pkg_cache_value(RTX_TENSORRT_ROOT _trt_root_for_sbom)
    set(_trt_version "")
    if(_trt_root_for_sbom MATCHES "TensorRT-([0-9]+(\\.[0-9]+)+)")
        set(_trt_version "${CMAKE_MATCH_1}")
    endif()
    list(APPEND _sbom_components
        "NVIDIA TensorRT|${_trt_version}|NVIDIA TensorRT License Agreement|https://developer.nvidia.com/tensorrt|Runtime libraries staged under plugins/nvidia_rtx")
endif()
execute_process(
    COMMAND "${CMAKE_COMMAND}"
        "-DSTAGE_DIR=${STAGE_DIR}"
        "-DOUTPUT_FILE=${STAGE_DIR}/SBOM.cdx.json"
        -DPRODUCT_NAME=CineRTX
        "-DVERSION=${VERSION}"
        "-DPLATFORM=${PLATFORM}"
        "-DCOMPONENTS=${_sbom_components}"
        -P "${CMAKE_CURRENT_LIST_DIR}/GenerateSbom.cmake"
    WORKING_DIRECTORY "${REPO_ROOT}"
    RESULT_VARIABLE _sbom_rc)
if(NOT _sbom_rc EQUAL 0)
    message(FATAL_ERROR "[PackageRelease] SBOM generation failed (rc=${_sbom_rc})")
endif()
file(COPY_FILE "${STAGE_DIR}/SBOM.cdx.json" "${OUTPUT_DIR}/${PKG_NAME}.cdx.json")

file(GLOB_RECURSE _staged_files "${STAGE_DIR}/*")
list(SORT _staged_files)

set(_sums_text "")
set(_manifest_items "")
foreach(_f IN LISTS _staged_files)
    if(NOT IS_DIRECTORY "${_f}")
        file(RELATIVE_PATH _rel "${STAGE_DIR}" "${_f}")
        file(SIZE "${_f}" _fsize)
        file(SHA256 "${_f}" _fsha)
        string(APPEND _sums_text "${_fsha}  ${_rel}\n")
        if(NOT "${_manifest_items}" STREQUAL "")
            string(APPEND _manifest_items ",\n")
        endif()
        string(APPEND _manifest_items "    {\"path\": \"${_rel}\", \"size\": ${_fsize}, \"sha256\": \"${_fsha}\"}")
    endif()
endforeach()

file(WRITE "${STAGE_DIR}/SHA256SUMS.txt" "${_sums_text}")
# No generated_utc: a wall-clock field would make two packages of the same
# inputs differ.  Consumers read path/size/sha256 only.
set(_manifest_json "{\n  \"name\": \"${PKG_NAME}\",\n  \"version\": \"${VERSION}\",\n  \"platform\": \"${PLATFORM}\",\n${_components_json}  \"files\": [\n${_manifest_items}\n  ]\n}\n")
file(WRITE "${STAGE_DIR}/manifest.json" "${_manifest_json}")
file(COPY_FILE "${STAGE_DIR}/manifest.json" "${OUTPUT_DIR}/${PKG_NAME}.manifest.json")

# ZIP entry mtimes come from the files unless an explicit MTIME is given.
# SOURCE_DATE_EPOCH (seconds) wins; the default is 1980-01-01T00:00:00Z,
# the earliest timestamp ZIP can store.
set(_zip_mtime "315532800")
if(DEFINED ENV{SOURCE_DATE_EPOCH} AND "$ENV{SOURCE_DATE_EPOCH}" MATCHES "^[0-9]+$")
    set(_zip_mtime "$ENV{SOURCE_DATE_EPOCH}")
endif()

set(ZIP_PATH "${OUTPUT_DIR}/${PKG_NAME}.zip")
file(REMOVE "${ZIP_PATH}")
file(ARCHIVE_CREATE OUTPUT "${ZIP_PATH}"
    PATHS .
    FORMAT zip
    WORKING_DIRECTORY "${STAGE_DIR}"
    MTIME "@${_zip_mtime}")
if(NOT EXISTS "${ZIP_PATH}")
    message(FATAL_ERROR "[PackageRelease] Failed to create archive ${ZIP_PATH}")
endif()

file(SHA256 "${ZIP_PATH}" _zip_sha)
file(WRITE "${ZIP_PATH}.sha256" "${_zip_sha}  ${PKG_NAME}.zip\n")
file(REMOVE_RECURSE "${STAGE_DIR}")

message(STATUS "[PackageRelease] package : ${ZIP_PATH}")
message(STATUS "[PackageRelease] sha256  : ${_zip_sha}")
