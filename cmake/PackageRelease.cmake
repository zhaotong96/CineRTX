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
# requires its terms to accompany any distribution.
if(EXISTS "${STAGE_DIR}/nvngx_vsr.dll")
    set(_nvidia_eula "${REPO_ROOT}/.vs/build/external/rtx_video_sdk/NVIDIA_RTX_Video_SDK_License.pdf")
    if(NOT EXISTS "${_nvidia_eula}")
        message(FATAL_ERROR "[PackageRelease] RTX Video SDK license missing: ${_nvidia_eula}")
    endif()
    file(COPY_FILE "${_nvidia_eula}" "${STAGE_DIR}/NVIDIA_RTX_Video_SDK_License.pdf")
endif()
if(EXISTS "${BUILD_DIR}/plugins")
    file(COPY "${BUILD_DIR}/plugins" DESTINATION "${STAGE_DIR}")
endif()

foreach(_doc "README.md" "LICENSE" "LICENSE-MIT" "LICENSE-APACHE" "COPYING.EXCEPTION")
    if(EXISTS "${REPO_ROOT}/${_doc}")
        file(COPY "${REPO_ROOT}/${_doc}" DESTINATION "${STAGE_DIR}")
    endif()
endforeach()
# CineRTX.exe statically contains LGPL-2.1-or-later FFmpeg (COPYING.EXCEPTION FFmpeg paragraph);
# the GPLv3 and LGPLv3 texts must accompany the binary.
foreach(_lic "COPYING.GPLv3" "COPYING.LGPLv3")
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

# Generate transparent release notes including rtx_ngx_bridge.dll vendor static IAT disclosure (Ruling 064)
set(_release_notes
"CineRTX v${VERSION} (${PLATFORM}) — Portable Release Notes
========================================================================

1. Included Binaries & Static System DLL Footprint (Phase 13 Audited)
   - CineRTX.exe (Unified Desktop 3+1 Workstation & Headless CLI):
     Physical static IAT == 1 DLL: kernel32.dll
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
   - Included license texts: COPYING.GPLv3, COPYING.LGPLv3, LICENSE, COPYING.EXCEPTION.
   - Third-party notices: THIRD_PARTY_NOTICES.md.
   - Corresponding Source for CineRTX.exe (including the statically linked FFmpeg)
     is available at https://github.com/zhaotong96/CineRTX for version v${VERSION}.
   - FFmpeg source is the pinned third_party/ffmpeg submodule commit of that repository.

4. Integrity Verification
   - Verify SHA-256 digests against SHA256SUMS.txt or manifest.json.
")
file(WRITE "${STAGE_DIR}/RELEASE_NOTES.txt" "${_release_notes}")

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
string(TIMESTAMP _utc_now "%Y-%m-%dT%H:%M:%SZ" UTC)
set(_manifest_json "{\n  \"name\": \"${PKG_NAME}\",\n  \"version\": \"${VERSION}\",\n  \"platform\": \"${PLATFORM}\",\n  \"generated_utc\": \"${_utc_now}\",\n  \"files\": [\n${_manifest_items}\n  ]\n}\n")
file(WRITE "${STAGE_DIR}/manifest.json" "${_manifest_json}")
file(COPY_FILE "${STAGE_DIR}/manifest.json" "${OUTPUT_DIR}/${PKG_NAME}.manifest.json")

set(ZIP_PATH "${OUTPUT_DIR}/${PKG_NAME}.zip")
file(REMOVE "${ZIP_PATH}")
execute_process(
    COMMAND "${CMAKE_COMMAND}" -E tar "cfv" "${ZIP_PATH}" --format=zip "."
    WORKING_DIRECTORY "${STAGE_DIR}"
    RESULT_VARIABLE _zip_rc
    OUTPUT_QUIET)
if(NOT _zip_rc EQUAL 0)
    message(FATAL_ERROR "[PackageRelease] Failed to create archive ${ZIP_PATH}")
endif()

file(SHA256 "${ZIP_PATH}" _zip_sha)
file(WRITE "${ZIP_PATH}.sha256" "${_zip_sha}  ${PKG_NAME}.zip\n")
file(REMOVE_RECURSE "${STAGE_DIR}")

message(STATUS "[PackageRelease] package : ${ZIP_PATH}")
message(STATUS "[PackageRelease] sha256  : ${_zip_sha}")
