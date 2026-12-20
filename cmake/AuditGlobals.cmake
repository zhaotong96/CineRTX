# SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
# Copyright (C) 2026 RTX Transcode Engine contributors
#
# Gate P15-W4-1 (Wave 4 No-Singleton): repo-wide mutable-global-state audit.
#
# Flags, across include/ and src/ (.h/.hpp/.c/.cc/.cpp/.cxx/.cu/.cuh):
#   - namespace-scope mutable variable definitions (including extern
#     declarations, brace-initialised objects and function-pointer tables);
#   - function-local `static` variables that are neither const nor constexpr
#     and hold state across calls (service caches, registries, throttles).
# `constexpr` data is immutable compile-time data and is never flagged.
#
# Every flagged declaration must match a narrow entry of RTX_GLOBAL_ALLOWLIST
# ("<path>|<regex over the whitespace-normalised declaration>"). Each entry
# documents the boundary that justifies it. Anything else is a hard error:
# new service-level mutable global state cannot land.
#
# Run standalone:  cmake -P cmake/AuditGlobals.cmake
# Or as part of configure: include(cmake/AuditGlobals.cmake)

set(RTX_AUDIT_ROOT "${CMAKE_CURRENT_LIST_DIR}/..")
if(DEFINED ROOT AND NOT "${ROOT}" STREQUAL "")
    get_filename_component(RTX_AUDIT_ROOT "${ROOT}" ABSOLUTE)
endif()

# ---------------------------------------------------------------------------
# Allowlist. Categories:
#   OS-Callback       Win32 callbacks receive no user data; one guarded pointer.
#   OS-Dynload        Write-once module / entry-point caches of dynamic loading.
#   Hardware-Boundary CUDA / TensorRT / D3D12 kernel and dispatch caches owned
#                     by the shim DLL for the process lifetime.
#   Toolchain-ABI     MSVC CRT ABI symbols the shim must define.
#   Driver-Export     ABI-mandated export read by the NVIDIA driver.
#   Immutable-Table   const data tables (no constexpr possible: nontrivial or
#                     generated type); never written after initialisation.
#   Playback-Diag     Lock-free playback watchdog stage label (demux/decode/
#                     present phases); read only by the watchdog log.
#   Diagnostic        Rate-limit timestamps for log/preview dumps.
#   GUI-Render        GUI-thread DWrite/D2D OS object caches.
# ---------------------------------------------------------------------------
# Regexes match the whitespace-normalised declaration WITHOUT its trailing
# semicolon, so no entry ever contains a list separator.
set(RTX_GLOBAL_ALLOWLIST
    # -- OS callback boundary: Win32 console control handler (no user data) --
    "src/web/webui_server.cpp|^std::mutex g_console_mutex$"
    "src/web/webui_server.cpp|^WebUiServer\\* g_console_server = nullptr$"

    # -- Playback watchdog diagnostic shared by session and pipeline workers --
    "src/core/playback_pipeline.cpp|^extern std::atomic<const char\\*> g_playback_stage$"
    "src/core/playback_session_video.cpp|^std::atomic<const char\\*> g_playback_stage\\{\"\"\\}$"

    # -- Immutable const tables (generated catalogue / rational constants) --
    "include/rtx/detail/i18n_catalog.h|^extern const char\\* const kStrIdNames\\[kStrIdCount\\]$"
    "include/rtx/rational.h|^inline const Rational k[A-Za-z0-9_]+\\{.*\\}$"
    "include/rtx/time_model.h|^inline const TimecodeFormat kDefaultTimecodeFormat\\{.*\\}$"
    "src/shim/loader/nv_shim_static_table.cpp|^const EmbeddedShimApi kEmbeddedShimApi\\{"
    "src/shim/ngx_bridge/d3d12_interop.cpp|^const GUID kIid"
    "src/shim/ngx_bridge/ngx_d3d12_bridge.cpp|^const GUID kIid"
    "src/shim/ngx_bridge/sdr_blit_rs.h|g_sdr_blit_rs"

    # -- OS dynamic-load boundary: write-once HMODULE / entry-point caches --
    "include/rtx/sys_dynload.h|^static (HMODULE mod = loadSystemDll|Fn fn = )"

    # -- Driver export: NVIDIA Optimus discrete-GPU selection reads it --
    "src/cli/main.cpp|^__declspec\\(dllexport\\) DWORD NvOptimusEnablement = 0x00000001$"

    # -- Toolchain ABI: MSVC CRT symbols the NGX shim must provide --
    "src/shim/ngx_bridge/ngx_msvc_crt_compat.cpp|^extern \"\" (int _fltused|int _Init_thread_epoch|uintptr_t __security_cookie) = "

    # -- Hardware boundary: shim DLL CUDA / TensorRT / D3D12 process state --
    "src/shim/ngx_bridge/bridge_exports.cpp|^std::string g_last_bridge_create_error$"
    "src/shim/ngx_bridge/bridge_exports.cpp|^std::mutex g_bridge_error_mutex$"
    "src/shim/ngx_bridge/bridge_exports.cpp|^thread_local std::string g_bridge_error_text$"
    "src/shim/ngx_bridge/ngx_d3d12_bridge.cpp|^std::mutex g_ngx_process_mutex$"
    "src/shim/ngx_bridge/ngx_d3d12_bridge.cpp|^std::condition_variable g_truehdr_released$"
    "src/shim/ngx_bridge/ngx_d3d12_bridge.cpp|^int g_truehdr_live = 0$"
    "src/shim/ngx_bridge/d3d12_interop.cpp|^(HRESULT\\(WINAPI\\*|CUresult \\(\\*|bool g_d3d12_)"
    "src/shim/ngx_bridge/p010_pack_runtime.cpp|^(std::mutex g_mutex|NvCu[A-Za-z]+ g_[a-z0-9_]+ = nullptr|bool g_[a-z_]+ = false|std::string g_error|thread_local std::string copy)$"
    "src/shim/ngx_bridge/rife_pack_runtime.cpp|^(std::mutex g_mutex|NvCu[A-Za-z]+ g_[a-z0-9_]+ = nullptr|bool g_[a-z_]+ = false|std::string g_error)$"
    "src/shim/ngx_bridge/trt_loader.cpp|^(ScopedDll g_nv|std::wstring g_trt_dir|void\\* g_nv|int32_t g_version = 0|void\\* \\(\\*g_create_|int32_t \\(\\*g_get_version\\)|void\\* \\(\\*g_create_parser)"
    "src/shim/ngx_bridge/rife_builder.cpp|^static struct : nvinfer1::ILogger"

    # -- GUI rendering boundary: GUI-thread DWrite/D2D object caches --
    "src/gui/ui_node.cpp|^static (IDWriteFactory|ID2D1Factory)\\* cached = "
    "src/gui/ui_node.cpp|^static IDWriteTextFormat\\* cached = nullptr$"
    "src/gui/ui_node.cpp|^static IDWriteInlineObject\\* ellipsis = nullptr$"
    "src/gui/ui_node.cpp|^static std::uint32_t cached_dpi = 0$"

    # -- Diagnostic throttles (log aggregation / WebUI preview dump) --
    "src/core/hw_transcode_stages.cpp|^static std::atomic<int64_t> last_dump_ms\\{0\\}$"

    # -- Playback session id: process-unique correlation key for ev= event lines --
    "src/core/playback_session.cpp|^static std::atomic<uint64_t> next\\{1\\}$"
)

# Upper bound on allowlisted declarations per file. The regex entries above are
# deliberately broad, so a new same-shape declaration in an already-registered
# file would otherwise be auto-allowed; the pin makes it a hard error instead.
set(RTX_GLOBAL_ALLOWLIST_MAX
    "include/rtx/rational.h|13"
    "include/rtx/sys_dynload.h|118"
    "include/rtx/time_model.h|1"
    "src/cli/main.cpp|1"
    "src/core/playback_pipeline.cpp|1"
    "src/core/playback_session_video.cpp|1"
    "src/gui/ui_node.cpp|7"
    "src/shim/loader/nv_shim_static_table.cpp|1"
    "src/shim/ngx_bridge/bridge_exports.cpp|3"
    "src/shim/ngx_bridge/d3d12_interop.cpp|49"
    "src/shim/ngx_bridge/ngx_d3d12_bridge.cpp|8"
    "src/shim/ngx_bridge/ngx_msvc_crt_compat.cpp|3"
    "src/shim/ngx_bridge/p010_pack_runtime.cpp|16"
    "src/shim/ngx_bridge/rife_builder.cpp|1"
    "src/shim/ngx_bridge/rife_pack_runtime.cpp|13"
    "src/shim/ngx_bridge/sdr_blit_rs.h|1"
    "src/shim/ngx_bridge/trt_loader.cpp|10"
    "src/web/webui_server.cpp|2"
)

# ---------------------------------------------------------------------------
# Scan
# ---------------------------------------------------------------------------
file(GLOB_RECURSE _rtx_global_files
    "${RTX_AUDIT_ROOT}/include/*.h"
    "${RTX_AUDIT_ROOT}/include/*.hpp"
    "${RTX_AUDIT_ROOT}/include/*.cuh"
    "${RTX_AUDIT_ROOT}/src/*.h"
    "${RTX_AUDIT_ROOT}/src/*.hpp"
    "${RTX_AUDIT_ROOT}/src/*.c"
    "${RTX_AUDIT_ROOT}/src/*.cc"
    "${RTX_AUDIT_ROOT}/src/*.cpp"
    "${RTX_AUDIT_ROOT}/src/*.cxx"
    "${RTX_AUDIT_ROOT}/src/*.cu"
    "${RTX_AUDIT_ROOT}/src/*.cuh")
list(SORT _rtx_global_files)

set(RTX_GLOBAL_VIOLATIONS "")
set(_rtx_global_allowed 0)

foreach(_file IN LISTS _rtx_global_files)
    file(RELATIVE_PATH _rel "${RTX_AUDIT_ROOT}" "${_file}")
    string(REPLACE "\\" "/" _rel "${_rel}")
    file(READ "${_file}" _content)
    string(REGEX REPLACE "\r\n" "\n" _content "${_content}")
    string(REGEX REPLACE "\r" "\n" _content "${_content}")
    string(REPLACE "\\" "\\\\" _content "${_content}")
    string(REPLACE ";" "\\;" _content "${_content}")
    string(REPLACE "\n" ";" _lines "${_content}")

    # Scope stack kinds: ns (namespace / extern "C" / plain block),
    # cls (class/struct/union/enum body), fn (function/lambda/control body),
    # init (brace initialiser: does not change the scope counters).
    set(_stack "")
    set(_fn_depth 0)
    set(_cls_depth 0)
    set(_stmt "")
    set(_stmt_start_line 0)
    set(_stmt_indented FALSE)
    set(_in_block_comment FALSE)
    set(_line_no 0)
    set(_file_allowed 0)

    foreach(_raw_line IN LISTS _lines)
        math(EXPR _line_no "${_line_no} + 1")
        set(_line "${_raw_line}")
        string(REPLACE "\\;" ";" _line "${_line}")
        string(REPLACE "\\\\" "\\" _line "${_line}")

        # -- strip block comments (possibly spanning lines) --
        if(_in_block_comment)
            if(_line MATCHES "\\*/")
                string(REGEX REPLACE "^.*\\*/" "" _line "${_line}")
                set(_in_block_comment FALSE)
            else()
                continue()
            endif()
        endif()
        if(_line MATCHES "/\\*")
            if(_line MATCHES "/\\*.*\\*/")
                string(REGEX REPLACE "/\\*[^*]*\\*/" " " _line "${_line}")
            else()
                string(REGEX REPLACE "/\\*.*$" "" _line "${_line}")
                set(_in_block_comment TRUE)
            endif()
        endif()
        # -- strip line comments, string and character literals --
        string(REGEX REPLACE "//.*$" "" _line "${_line}")
        string(REGEX REPLACE "\"[^\"]*\"" "\"\"" _line "${_line}")
        string(REGEX REPLACE "'[^']*'" "''" _line "${_line}")
        if(_line STREQUAL "")
            continue()
        endif()
        # Preprocessor lines never declare the state we audit.
        string(STRIP "${_line}" _stripped)
        if(_stripped MATCHES "^#")
            continue()
        endif()

        set(_rest "${_line}")
        while(_rest MATCHES "^([^{};]*)([{};])(.*)$")
            set(_segment "${CMAKE_MATCH_1}")
            set(_delim "${CMAKE_MATCH_2}")
            set(_rest "${CMAKE_MATCH_3}")

            if(_segment MATCHES "[^ \t]")
                if(_stmt STREQUAL "")
                    set(_stmt_start_line ${_line_no})
                    if(_segment MATCHES "^[ \t]")
                        set(_stmt_indented TRUE)
                    else()
                        set(_stmt_indented FALSE)
                    endif()
                endif()
                string(APPEND _stmt "${_segment}")
            endif()

            if(_delim STREQUAL ";")
                # ---------------- statement complete ----------------
                string(STRIP "${_stmt}" _decl_text)
                if(NOT _decl_text STREQUAL "")
                    string(REGEX REPLACE "[ \t]+" " " _decl_text "${_decl_text}")
                    set(_is_candidate FALSE)
                    set(_rule "")
                    # Namespace scope is decided by the brace stack, not by
                    # indentation: an indented declaration inside a namespace
                    # is still namespace-scope state.
                    if(_fn_depth EQUAL 0 AND _cls_depth EQUAL 0)
                        # ---- Rule A: namespace-scope definition ----
                        if(NOT _decl_text MATCHES "^(using|typedef|namespace|class|struct|union|enum|template|static_assert|friend|return|if|for|while|switch|break|continue|else)( |$|\\()")
                            if(NOT _decl_text MATCHES "(^| )constexpr( |$)")
                                if(NOT _decl_text MATCHES "^(extern )?template ")
                                    set(_head "${_decl_text}")
                                    if(_head MATCHES "=")
                                        string(REGEX REPLACE "=.*$" "" _head "${_head}")
                                    endif()
                                    string(REGEX REPLACE "__declspec\\([^)]*\\)" "" _head "${_head}")
                                    string(REGEX REPLACE "__attribute__\\(\\([^)]*\\)\\)" "" _head "${_head}")
                                    string(STRIP "${_head}" _head)
                                    set(_is_function_decl FALSE)
                                    set(_is_fnptr FALSE)
                                    if(_head MATCHES "\\(")
                                        if(NOT _head MATCHES "^[^(]*\\([^)]*\\)[ ]*\\(")
                                            set(_is_function_decl TRUE)
                                        else()
                                            set(_is_fnptr TRUE)
                                        endif()
                                    endif()
                                    if(NOT _is_function_decl)
                                        set(_shape "${_head}")
                                        if(_shape MATCHES "\\{")
                                            string(REGEX REPLACE "\\{.*$" "" _shape "${_shape}")
                                        endif()
                                        if(_is_fnptr OR _shape MATCHES "^[A-Za-z_][^;{}]*[ *&][A-Za-z_][A-Za-z0-9_]*(\\[[^]]*\\])?$")
                                            set(_is_candidate TRUE)
                                            set(_rule "global")
                                        endif()
                                    endif()
                                endif()
                            endif()
                        endif()
                    elseif(_fn_depth GREATER 0)
                        # ---- Rule B: function-local static / thread_local ----
                        # thread_local at function scope has static storage
                        # duration, so it is normalised to the `static` form.
                        set(_local_text "${_decl_text}")
                        string(REGEX REPLACE "^(static thread_local|thread_local static|thread_local|static) " "static " _local_text "${_local_text}")
                        if(_local_text MATCHES "^static ")
                            if(NOT _local_text MATCHES "^static (const|constexpr)( |$)")
                                set(_head "${_local_text}")
                                if(_head MATCHES "=")
                                    string(REGEX REPLACE "=.*$" "" _head "${_head}")
                                endif()
                                string(STRIP "${_head}" _head)
                                # Constructor arguments are an initialiser,
                                # not a parameter list: `static Foo f(args);`
                                # is state and must be audited.
                                if(_head MATCHES "\\([^()]*\\)$")
                                    string(REGEX REPLACE "\\([^()]*\\)$" "" _head "${_head}")
                                endif()
                                if(_head MATCHES "^static [A-Za-z_][^;{}]*[ *&][A-Za-z_][A-Za-z0-9_]*(\\[[^]]*\\])?$")
                                    set(_is_candidate TRUE)
                                    set(_rule "static-local")
                                endif()
                            endif()
                        endif()
                    endif()

                    if(_is_candidate)
                        set(_justified FALSE)
                        foreach(_entry IN LISTS RTX_GLOBAL_ALLOWLIST)
                            string(FIND "${_entry}" "|" _pipe)
                            if(_pipe EQUAL -1)
                                continue()
                            endif()
                            math(EXPR _pipe_plus "${_pipe} + 1")
                            string(SUBSTRING "${_entry}" 0 ${_pipe} _entry_path)
                            string(SUBSTRING "${_entry}" ${_pipe_plus} -1 _entry_re)
                            if(_entry_path STREQUAL _rel)
                                if(_decl_text MATCHES "${_entry_re}")
                                    set(_justified TRUE)
                                    break()
                                endif()
                            endif()
                        endforeach()
                        if(_justified)
                            math(EXPR _rtx_global_allowed "${_rtx_global_allowed} + 1")
                            math(EXPR _file_allowed "${_file_allowed} + 1")
                        else()
                            list(APPEND RTX_GLOBAL_VIOLATIONS
                                "${_rel}:${_stmt_start_line}: [${_rule}] ${_decl_text}")
                        endif()
                    endif()
                endif()
                set(_stmt "")
                set(_stmt_indented FALSE)
            elseif(_delim STREQUAL "{")
                # ---------------- scope opens ----------------
                string(STRIP "${_stmt}" _header)
                set(_kind "init")
                if(_header MATCHES "^namespace( |$)" OR _header MATCHES "^extern \"\"$")
                    set(_kind "ns")
                elseif(_header MATCHES "\\)" AND NOT _header MATCHES "= *\\[[^]]*\\]")
                    set(_kind "fn")
                elseif(_header MATCHES "(^|[^A-Za-z0-9_])(class|struct|union|enum)([^A-Za-z0-9_]|$)")
                    set(_kind "cls")
                endif()
                # A `static struct : ... { ... } instance;` declaration: the
                # statement-based Rule B can never see it, so audit it here.
                if(_fn_depth GREATER 0 AND _header MATCHES "^static (struct|class|union)( |:)")
                    set(_decl_text "${_header}")
                    set(_justified FALSE)
                    foreach(_entry IN LISTS RTX_GLOBAL_ALLOWLIST)
                        string(FIND "${_entry}" "|" _pipe)
                        if(_pipe EQUAL -1)
                            continue()
                        endif()
                        math(EXPR _pipe_plus "${_pipe} + 1")
                        string(SUBSTRING "${_entry}" 0 ${_pipe} _entry_path)
                        string(SUBSTRING "${_entry}" ${_pipe_plus} -1 _entry_re)
                        if(_entry_path STREQUAL _rel AND _decl_text MATCHES "${_entry_re}")
                            set(_justified TRUE)
                            break()
                        endif()
                    endforeach()
                    if(_justified)
                        math(EXPR _rtx_global_allowed "${_rtx_global_allowed} + 1")
                        math(EXPR _file_allowed "${_file_allowed} + 1")
                    else()
                        list(APPEND RTX_GLOBAL_VIOLATIONS
                            "${_rel}:${_line_no}: [static-local] ${_decl_text}")
                    endif()
                endif()
                list(APPEND _stack "${_kind}")
                if(_kind STREQUAL "fn")
                    math(EXPR _fn_depth "${_fn_depth} + 1")
                elseif(_kind STREQUAL "cls")
                    math(EXPR _cls_depth "${_cls_depth} + 1")
                endif()
                if(_kind STREQUAL "init")
                    # Brace initialiser / lambda body: transparent for the
                    # statement being accumulated, so the whole declaration is
                    # still audited at its terminating semicolon.
                    string(APPEND _stmt "{")
                else()
                    set(_stmt "")
                    set(_stmt_indented FALSE)
                endif()
            else()
                # ---------------- scope closes ----------------
                set(_kind "")
                list(LENGTH _stack _stack_len)
                if(_stack_len GREATER 0)
                    math(EXPR _last "${_stack_len} - 1")
                    list(GET _stack ${_last} _kind)
                    list(REMOVE_AT _stack ${_last})
                    if(_kind STREQUAL "fn")
                        math(EXPR _fn_depth "${_fn_depth} - 1")
                    elseif(_kind STREQUAL "cls")
                        math(EXPR _cls_depth "${_cls_depth} - 1")
                    endif()
                endif()
                if(_kind STREQUAL "init")
                    string(APPEND _stmt "}")
                else()
                    set(_stmt "")
                    set(_stmt_indented FALSE)
                endif()
            endif()
        endwhile()
        if(NOT _rest STREQUAL "")
            if(_stmt STREQUAL "")
                if(_rest MATCHES "[^ \t]")
                    set(_stmt_start_line ${_line_no})
                    if(_rest MATCHES "^[ \t]")
                        set(_stmt_indented TRUE)
                    else()
                        set(_stmt_indented FALSE)
                    endif()
                endif()
            endif()
            string(APPEND _stmt "${_rest}")
        endif()
    endforeach()

    # Enforce the per-file pin on allowlisted declarations.
    set(_file_max 0)
    foreach(_pin IN LISTS RTX_GLOBAL_ALLOWLIST_MAX)
        string(FIND "${_pin}" "|" _pin_pipe)
        if(_pin_pipe EQUAL -1)
            continue()
        endif()
        math(EXPR _pin_plus "${_pin_pipe} + 1")
        string(SUBSTRING "${_pin}" 0 ${_pin_pipe} _pin_path)
        string(SUBSTRING "${_pin}" ${_pin_plus} -1 _pin_max)
        if(_pin_path STREQUAL _rel)
            set(_file_max ${_pin_max})
            break()
        endif()
    endforeach()
    if(_file_allowed GREATER _file_max)
        list(APPEND RTX_GLOBAL_VIOLATIONS
            "${_rel}: ${_file_allowed} allowlisted declaration(s) exceed the pinned maximum of ${_file_max}")
    endif()
endforeach()

if(RTX_GLOBAL_VIOLATIONS)
    foreach(_v IN LISTS RTX_GLOBAL_VIOLATIONS)
        message(WARNING "[AuditGlobals] ${_v}")
    endforeach()
    list(LENGTH RTX_GLOBAL_VIOLATIONS _violation_count)
    message(FATAL_ERROR
        "[AuditGlobals] ${_violation_count} unallowlisted mutable global(s). "
        "Service-level mutable global state is forbidden (Wave 4 No-Singleton); "
        "own the dependency in a composition root and pass it explicitly.")
endif()

message(STATUS "[AuditGlobals] OK: ${_rtx_global_allowed} mutable global(s), all on documented boundary allowlist")
