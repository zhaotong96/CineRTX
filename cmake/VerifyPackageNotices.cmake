# SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
# Copyright (C) 2026 RTX Transcode Engine contributors
#
# Package inventory against THIRD_PARTY_NOTICES.md.
#
# Usage:
#   cmake -DNOTICE_FILE=<THIRD_PARTY_NOTICES.md> -DSTAGE_DIR=<staged package> \
#         -P cmake/VerifyPackageNotices.cmake
#
# Every third-party binary/model in the staged package must be declared by a
# backticked file token in the notice table.  A required (non-optional) token
# must also exist in the package, so the table cannot promise files the
# package silently omits.  Rows whose Notes or Location column contains
# "optional" are allowed to be absent (for example TensorRT runtime files in a
# build host that has no TensorRT SDK).
#
# Vendor files are the staged *.dll / *.onnx / *.engine files except the
# first-party rtx_ngx_bridge.dll.  License texts, READMEs and manifests are
# documentation, not vendor binaries, and are not matched here.

if(NOT DEFINED NOTICE_FILE OR NOT EXISTS "${NOTICE_FILE}")
    message(FATAL_ERROR "[VerifyPackageNotices] NOTICE_FILE missing: ${NOTICE_FILE}")
endif()
if(NOT DEFINED STAGE_DIR OR NOT EXISTS "${STAGE_DIR}")
    message(FATAL_ERROR "[VerifyPackageNotices] STAGE_DIR missing: ${STAGE_DIR}")
endif()

function(_vpn_file_pattern token out_is_pattern)
    if(token MATCHES "\\.(dll|onnx|engine)$" OR token MATCHES "[*]")
        set(${out_is_pattern} TRUE PARENT_SCOPE)
    else()
        set(${out_is_pattern} FALSE PARENT_SCOPE)
    endif()
endfunction()

function(_vpn_token_matches token rel_path out_match)
    # A token with no slash matches any staged file with that basename;
    # otherwise it is matched against the package-relative path.
    if(token MATCHES "/")
        set(_candidate "${rel_path}")
    else()
        get_filename_component(_candidate "${rel_path}" NAME)
    endif()

    if(token MATCHES "[*]")
        string(REPLACE "." "\\." _regex "${token}")
        string(REPLACE "+" "\\+" _regex "${_regex}")
        string(REPLACE "(" "\\(" _regex "${_regex}")
        string(REPLACE ")" "\\)" _regex "${_regex}")
        string(REPLACE "[" "\\[" _regex "${_regex}")
        string(REPLACE "]" "\\]" _regex "${_regex}")
        string(REPLACE "{" "\\{" _regex "${_regex}")
        string(REPLACE "}" "\\}" _regex "${_regex}")
        string(REPLACE "^" "\\^" _regex "${_regex}")
        string(REPLACE "$" "\\$" _regex "${_regex}")
        string(REPLACE "*" ".*" _regex "${_regex}")
        if(_candidate MATCHES "^${_regex}$")
            set(${out_match} TRUE PARENT_SCOPE)
        else()
            set(${out_match} FALSE PARENT_SCOPE)
        endif()
    elseif(_candidate STREQUAL token)
        set(${out_match} TRUE PARENT_SCOPE)
    else()
        set(${out_match} FALSE PARENT_SCOPE)
    endif()
endfunction()

# --- declared tokens from the notice table --------------------------------
file(READ "${NOTICE_FILE}" _notice_text)
string(REPLACE "\r\n" "\n" _notice_text "${_notice_text}")
string(REPLACE "\n" ";" _notice_lines "${_notice_text}")

set(_required_tokens "")
set(_optional_tokens "")
foreach(_line IN LISTS _notice_lines)
    if(NOT _line MATCHES "^\\|")
        continue()
    endif()
    string(REPLACE "|" ";" _cells "${_line}")
    list(LENGTH _cells _cell_count)
    if(_cell_count LESS 5)
        continue()
    endif()
    list(GET _cells 1 _component)
    list(GET _cells 2 _location)
    list(GET _cells 3 _license)
    list(GET _cells 4 _notes)
    string(STRIP "${_component}" _component)
    if(_component STREQUAL "Component" OR _component MATCHES "^-+$")
        continue()
    endif()

    set(_row_optional FALSE)
    if(_notes MATCHES "[Oo]ptional" OR _location MATCHES "[Oo]ptional")
        set(_row_optional TRUE)
    endif()

    string(REGEX MATCHALL "`[^`]+`" _tokens "${_location}")
    foreach(_token IN LISTS _tokens)
        string(REGEX REPLACE "^`|`$" "" _token "${_token}")
        _vpn_file_pattern("${_token}" _is_pattern)
        if(NOT _is_pattern)
            continue()
        endif()
        if(_row_optional)
            list(APPEND _optional_tokens "${_token}")
        else()
            list(APPEND _required_tokens "${_token}")
        endif()
    endforeach()
endforeach()

# --- staged vendor files ---------------------------------------------------
file(GLOB_RECURSE _staged_files "${STAGE_DIR}/*")
set(_vendor_files "")
foreach(_file IN LISTS _staged_files)
    if(IS_DIRECTORY "${_file}")
        continue()
    endif()
    if(NOT _file MATCHES "\\.(dll|onnx|engine)$")
        continue()
    endif()
    get_filename_component(_name "${_file}" NAME)
    if(_name STREQUAL "rtx_ngx_bridge.dll")
        continue()
    endif()
    file(RELATIVE_PATH _rel "${STAGE_DIR}" "${_file}")
    string(REPLACE "\\" "/" _rel "${_rel}")
    list(APPEND _vendor_files "${_rel}")
endforeach()
list(SORT _vendor_files)

# --- forward check: every vendor file is declared -------------------------
foreach(_rel IN LISTS _vendor_files)
    set(_covered FALSE)
    foreach(_token IN LISTS _required_tokens _optional_tokens)
        _vpn_token_matches("${_token}" "${_rel}" _match)
        if(_match)
            set(_covered TRUE)
            break()
        endif()
    endforeach()
    if(NOT _covered)
        message(FATAL_ERROR
            "[VerifyPackageNotices] Package file not declared in THIRD_PARTY_NOTICES.md: ${_rel}")
    endif()
endforeach()

# --- reverse check: every required declaration exists ---------------------
foreach(_token IN LISTS _required_tokens)
    set(_found FALSE)
    foreach(_rel IN LISTS _vendor_files)
        _vpn_token_matches("${_token}" "${_rel}" _match)
        if(_match)
            set(_found TRUE)
            break()
        endif()
    endforeach()
    if(NOT _found)
        message(FATAL_ERROR
            "[VerifyPackageNotices] THIRD_PARTY_NOTICES.md declares '${_token}' "
            "but the package contains no matching file")
    endif()
endforeach()

list(LENGTH _vendor_files _vendor_count)
message(STATUS "[VerifyPackageNotices] ${_vendor_count} vendor file(s) covered by the notice table")
