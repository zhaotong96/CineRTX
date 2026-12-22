# SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
# Copyright (C) 2026 RTX Transcode Engine contributors
#
# Gate 12.2-1 (Wave 12.2 Hardened Std-First Type Audit):
# Enforces @rtx-type-justification on every named class/struct under include/
# and src/ (excluding forward declarations, enum class, and FnDeleter).
#
# Required block within 6 lines above the definition:
#   // @rtx-type-justification
#   // Category: <C-ABI|Hardware-Layout|NonTrivial-StateMachine|Std-Customization|Domain-Model>
#   // Why-Std-Fails: <substantive, type-specific explanation>
#   // Invariant: <substantive, type-specific invariant>
#
# Hard cap: total justified named types across include/ and src/ MUST be <= 35.

cmake_minimum_required(VERSION 3.25)

set(RTX_AUDIT_ROOT "${CMAKE_CURRENT_LIST_DIR}/..")
if(DEFINED ROOT AND NOT "${ROOT}" STREQUAL "")
    get_filename_component(RTX_AUDIT_ROOT "${ROOT}" ABSOLUTE)
endif()

set(RTX_TYPE_CATEGORIES
    "C-ABI"
    "Hardware-Layout"
    "NonTrivial-StateMachine"
    "Std-Customization"
    "Domain-Model")

set(RTX_TYPE_MAX_COUNT 35)
set(RTX_TYPE_VIOLATIONS "")
set(RTX_TYPE_COUNT 0)
set(_RTX_SEEN_WHY_TEXTS "")
set(_RTX_SEEN_INV_TEXTS "")

# Report-only shape inventory. It never feeds RTX_TYPE_COUNT or the 35 budget;
# it exists so the blind spots of the named class/struct scan stay visible.
set(_inv_tuple 0)
set(_inv_variant 0)
set(_inv_pair 0)
set(_inv_fn_alias 0)
set(_inv_enum 0)
set(_inv_typedef_struct 0)
set(_inv_template 0)
set(_inv_union 0)
set(_inv_hlsl 0)
file(GLOB_RECURSE _inv_ptx_files "${RTX_AUDIT_ROOT}/src/*.ptx")
list(LENGTH _inv_ptx_files _inv_ptx)

file(GLOB_RECURSE _rtx_audit_files
    "${RTX_AUDIT_ROOT}/include/*.h"
    "${RTX_AUDIT_ROOT}/include/*.hpp"
    "${RTX_AUDIT_ROOT}/include/*.cuh"
    "${RTX_AUDIT_ROOT}/src/*.h"
    "${RTX_AUDIT_ROOT}/src/*.hpp"
    "${RTX_AUDIT_ROOT}/src/*.cpp"
    "${RTX_AUDIT_ROOT}/src/*.cu"
    "${RTX_AUDIT_ROOT}/src/*.cuh"
    "${RTX_AUDIT_ROOT}/src/*.hlsl")
list(SORT _rtx_audit_files)

foreach(_file IN LISTS _rtx_audit_files)
    file(READ "${_file}" _content)
    string(REGEX REPLACE "\r\n" "\n" _content "${_content}")
    string(REGEX REPLACE "\r" "\n" _content "${_content}")
    string(REPLACE "\\" "\\\\" _content "${_content}")
    string(REPLACE ";" "\\;" _content "${_content}")
    string(REPLACE "\n" ";" _lines "${_content}")
    list(LENGTH _lines _line_count)
    set(_justified FALSE)
    set(_category "")
    set(_why_text "")
    set(_inv_text "")
    set(_has_why FALSE)
    set(_has_inv FALSE)
    set(_marker_at 0)
    if(_line_count EQUAL 0)
        continue()
    endif()
    math(EXPR _last "${_line_count} - 1")
    set(_is_hlsl FALSE)
    if(_file MATCHES "\\.hlsl$")
        set(_is_hlsl TRUE)
        math(EXPR _inv_hlsl "${_inv_hlsl} + 1")
    endif()
    foreach(_i RANGE 0 ${_last})
        list(GET _lines ${_i} _raw_line)
        string(REPLACE "\\;" ";" _line "${_raw_line}")
        string(REPLACE "\\\\" "\\" _line "${_line}")

        if(_line MATCHES "@rtx-type-justification")
            if(_justified)
                math(EXPR _prev_line "${_marker_at} + 1")
                list(APPEND RTX_TYPE_VIOLATIONS
                    "${_file}:${_prev_line}: orphaned @rtx-type-justification block with no following type")
            endif()
            set(_justified TRUE)
            set(_category "")
            set(_why_text "")
            set(_inv_text "")
            set(_has_why FALSE)
            set(_has_inv FALSE)
            set(_marker_at ${_i})
            continue()
        endif()

        if(_justified)
            if(_line MATCHES "^[ \t]*//[ \t]*Category:[ \t]*([A-Za-z-]+)")
                set(_category "${CMAKE_MATCH_1}")
                continue()
            elseif(_line MATCHES "^[ \t]*//[ \t]*Why-Std-Fails:[ \t]*(.+)$")
                string(STRIP "${CMAKE_MATCH_1}" _why_text)
                string(LENGTH "${_why_text}" _why_len)
                if(_why_len GREATER_EQUAL 12 AND NOT _why_text MATCHES "^(TODO|TBD|N/A|none|placeholder|\\.\\.\\.)")
                    set(_has_why TRUE)
                endif()
                continue()
            elseif(_line MATCHES "^[ \t]*//[ \t]*Invariant:[ \t]*(.+)$")
                string(STRIP "${CMAKE_MATCH_1}" _inv_text)
                string(LENGTH "${_inv_text}" _inv_len)
                if(_inv_len GREATER_EQUAL 10 AND NOT _inv_text MATCHES "^(TODO|TBD|N/A|none|placeholder|\\.\\.\\.)")
                    set(_has_inv TRUE)
                endif()
                continue()
            endif()
        endif()

        # Lexical pre-stripping: remove inline comments, attributes, declspecs, alignas, and final
        set(_clean_line "${_line}")
        string(REGEX REPLACE "//.*$" "" _clean_line "${_clean_line}")
        string(REGEX REPLACE "/\\*[^*]*\\*/" " " _clean_line "${_clean_line}")
        string(REGEX REPLACE "alignas\\([^)]*\\)" "" _clean_line "${_clean_line}")
        string(REGEX REPLACE "\\[\\[[^]]*\\]\\]" "" _clean_line "${_clean_line}")
        string(REGEX REPLACE "__declspec\\([^)]*\\)" "" _clean_line "${_clean_line}")
        string(REGEX REPLACE "(^|[ \t])final([ \t]+|:[ \t]*|\\{|$)" "\\1\\2" _clean_line "${_clean_line}")
        string(REGEX REPLACE "[ \t]+" " " _clean_line "${_clean_line}")
        string(STRIP "${_clean_line}" _clean_line)

        # Report-only shape inventory; RTX_TYPE_COUNT is not touched here.
        if(NOT _is_hlsl)
            if(_clean_line MATCHES "^using [A-Za-z_][A-Za-z0-9_]* = (.*)$")
                set(_alias_rhs "${CMAKE_MATCH_1}")
                if(_alias_rhs MATCHES "std::tuple<")
                    math(EXPR _inv_tuple "${_inv_tuple} + 1")
                elseif(_alias_rhs MATCHES "std::variant<")
                    math(EXPR _inv_variant "${_inv_variant} + 1")
                elseif(_alias_rhs MATCHES "std::pair<")
                    math(EXPR _inv_pair "${_inv_pair} + 1")
                elseif(_alias_rhs MATCHES "\\)[ \t]*;?$")
                    # Heuristic: a using-alias whose RHS ends in ')' names a
                    # function type (`using Fn = HRESULT(WINAPI*)(...)`).
                    math(EXPR _inv_fn_alias "${_inv_fn_alias} + 1")
                endif()
            endif()
            if(_clean_line MATCHES "(^|[^A-Za-z0-9_])enum class [A-Za-z_]")
                math(EXPR _inv_enum "${_inv_enum} + 1")
            endif()
            if(_clean_line MATCHES "^typedef struct( |$)")
                math(EXPR _inv_typedef_struct "${_inv_typedef_struct} + 1")
            endif()
            if(_clean_line MATCHES "^template <[^>]*> (class|struct) [A-Za-z_]")
                math(EXPR _inv_template "${_inv_template} + 1")
            endif()
            if(_clean_line MATCHES "(^|[^A-Za-z0-9_])union ([A-Za-z_]|\\{)")
                math(EXPR _inv_union "${_inv_union} + 1")
            endif()
        endif()

        set(_is_def FALSE)
        set(_name "")
        if(_clean_line MATCHES "^((const|static) )?(class|struct) ([A-Za-z_][A-Za-z0-9_:]*)(( : [^;{]+)? ?\\{.*|( : [^;{]+)?)$")
            set(_is_def TRUE)
            set(_name "${CMAKE_MATCH_4}")
        endif()

        if(_is_def)
            if(_name STREQUAL "FnDeleter")
                set(_justified FALSE)
                continue()
            endif()
            math(EXPR _def_line "${_i} + 1")
            if(_justified AND _category IN_LIST RTX_TYPE_CATEGORIES AND _has_why AND _has_inv)
                # Reject copy-pasted boilerplate Why-Std-Fails / Invariant across distinct types
                if(_why_text IN_LIST _RTX_SEEN_WHY_TEXTS)
                    list(APPEND RTX_TYPE_VIOLATIONS
                        "${_file}:${_def_line}: type '${_name}' reuses duplicate boilerplate Why-Std-Fails text")
                elseif(_inv_text IN_LIST _RTX_SEEN_INV_TEXTS)
                    list(APPEND RTX_TYPE_VIOLATIONS
                        "${_file}:${_def_line}: type '${_name}' reuses duplicate boilerplate Invariant text")
                else()
                    list(APPEND _RTX_SEEN_WHY_TEXTS "${_why_text}")
                    list(APPEND _RTX_SEEN_INV_TEXTS "${_inv_text}")
                    math(EXPR RTX_TYPE_COUNT "${RTX_TYPE_COUNT} + 1")
                endif()
            else()
                list(APPEND RTX_TYPE_VIOLATIONS
                    "${_file}:${_def_line}: type '${_name}' lacks valid @rtx-type-justification (cat='${_category}', why=${_has_why}, inv=${_has_inv})")
            endif()
            set(_justified FALSE)
        elseif(_justified)
            math(EXPR _age "${_i} - ${_marker_at}")
            if(_age GREATER 6)
                math(EXPR _marker_line "${_marker_at} + 1")
                list(APPEND RTX_TYPE_VIOLATIONS
                    "${_file}:${_marker_line}: orphaned @rtx-type-justification block expired (>6 lines) without matching class/struct")
                set(_justified FALSE)
            endif()
        endif()
    endforeach()
    if(_justified)
        math(EXPR _prev_line "${_marker_at} + 1")
        list(APPEND RTX_TYPE_VIOLATIONS
            "${_file}:${_prev_line}: orphaned @rtx-type-justification block at end of file")
    endif()
endforeach()

# Anonymous aggregate typedef guard: `typedef struct { ... } Name;` hides a
# named aggregate from the budget above. Tagged SDK layout mirrors
# (`typedef struct NAME {`) stay allowed; include/shim is C ABI and out of scope.
set(_typedef_guard_violations "")
file(GLOB_RECURSE _typedef_guard_files
    "${RTX_AUDIT_ROOT}/src/*.h"
    "${RTX_AUDIT_ROOT}/src/*.hpp"
    "${RTX_AUDIT_ROOT}/src/*.cpp"
    "${RTX_AUDIT_ROOT}/include/rtx/*.h"
    "${RTX_AUDIT_ROOT}/include/rtx/*.hpp"
    "${RTX_AUDIT_ROOT}/include/rtx/*.cpp")
list(SORT _typedef_guard_files)
foreach(_file IN LISTS _typedef_guard_files)
    file(READ "${_file}" _content)
    string(REGEX REPLACE "\r\n" "\n" _content "${_content}")
    string(REGEX REPLACE "\r" "\n" _content "${_content}")
    # Strip block comments, keeping their line breaks so line numbers stay exact.
    while(TRUE)
        string(FIND "${_content}" "/*" _open)
        if(_open EQUAL -1)
            break()
        endif()
        string(SUBSTRING "${_content}" ${_open} -1 _tail)
        string(FIND "${_tail}" "*/" _rel_close)
        string(SUBSTRING "${_content}" 0 ${_open} _prefix)
        if(_rel_close EQUAL -1)
            string(SUBSTRING "${_content}" ${_open} -1 _comment)
            set(_suffix "")
        else()
            math(EXPR _close_abs "${_open} + ${_rel_close} + 2")
            math(EXPR _comment_len "${_close_abs} - ${_open}")
            string(SUBSTRING "${_content}" ${_open} ${_comment_len} _comment)
            string(SUBSTRING "${_content}" ${_close_abs} -1 _suffix)
        endif()
        string(REGEX REPLACE "[^\n]" "" _comment_newlines "${_comment}")
        set(_content "${_prefix}${_comment_newlines}${_suffix}")
    endwhile()
    string(REPLACE ";" "\\;" _content "${_content}")
    string(REPLACE "\n" ";" _lines "${_content}")
    list(LENGTH _lines _line_count)
    if(_line_count EQUAL 0)
        continue()
    endif()
    math(EXPR _last "${_line_count} - 1")
    foreach(_i RANGE ${_last})
        list(GET _lines ${_i} _raw)
        string(REPLACE "\\;" ";" _line "${_raw}")
        string(REGEX REPLACE "//.*$" "" _line "${_line}")
        if(_line MATCHES "^[ \t]*typedef[ \t]+(struct|class)[ \t]*\\{")
            math(EXPR _lineno "${_i} + 1")
            list(APPEND _typedef_guard_violations "${_file}:${_lineno}: anonymous aggregate typedef")
        endif()
    endforeach()
endforeach()
list(LENGTH _typedef_guard_violations _typedef_guard_count)
if(_typedef_guard_count GREATER 0)
    foreach(_v IN LISTS _typedef_guard_violations)
        message(WARNING "[AuditTypes] ${_v}")
    endforeach()
    message(FATAL_ERROR "[AuditTypes] anonymous aggregate typedef guard FAILED: ${_typedef_guard_count} violation(s); tag the struct or use a named type.")
else()
    message(STATUS "[AuditTypes] anonymous aggregate typedef guard: PASS (0 violation(s))")
endif()

if(NOT DEFINED RTX_AUDIT_TYPES_STRICT)
    set(RTX_AUDIT_TYPES_STRICT ON)
endif()

list(LENGTH RTX_TYPE_VIOLATIONS _violation_count)
if(_violation_count GREATER 0)
    foreach(_v IN LISTS RTX_TYPE_VIOLATIONS)
        message(WARNING "[AuditTypes] ${_v}")
    endforeach()
    if(RTX_AUDIT_TYPES_STRICT)
        message(FATAL_ERROR
            "[AuditTypes] ${_violation_count} violation(s) detected (valid justified types: ${RTX_TYPE_COUNT}/${RTX_TYPE_MAX_COUNT}). See docs/HISTORY_SUMMARY.md (P12).")
    else()
        message(WARNING
            "[AuditTypes] ${_violation_count} Wave 12.2 violation(s) pending (valid=${RTX_TYPE_COUNT}/${RTX_TYPE_MAX_COUNT}); run 'cmake -P cmake/AuditTypes.cmake' for hard-gate enforcement.")
    endif()
endif()

if(RTX_TYPE_COUNT GREATER RTX_TYPE_MAX_COUNT)
    if(RTX_AUDIT_TYPES_STRICT)
        message(FATAL_ERROR
            "[AuditTypes] HARD CAP EXCEEDED: ${RTX_TYPE_COUNT} named types exceed Wave 12.2 limit of ${RTX_TYPE_MAX_COUNT}. See docs/HISTORY_SUMMARY.md (P12).")
    else()
        message(WARNING
            "[AuditTypes] Wave 12.2 type count ${RTX_TYPE_COUNT} exceeds cap ${RTX_TYPE_MAX_COUNT} (Wave 12.2-B pending).")
    endif()
endif()

message(STATUS "[AuditTypes] Shape inventory (report-only, not part of the ${RTX_TYPE_COUNT}/${RTX_TYPE_MAX_COUNT} budget):")
message(STATUS "  aliases: tuple=${_inv_tuple} variant=${_inv_variant} pair=${_inv_pair} function=${_inv_fn_alias}")
message(STATUS "  enum class=${_inv_enum} typedef struct=${_inv_typedef_struct} same-line template=${_inv_template} union=${_inv_union}")
message(STATUS "  .ptx files=${_inv_ptx}  HLSL files excluded from inventory=${_inv_hlsl}")
message(STATUS "[AuditTypes] OK: ${RTX_TYPE_COUNT}/${RTX_TYPE_MAX_COUNT} named types, all uniquely justified (Wave 12.2 Std-First law)")
