/* SPDX-License-Identifier: MIT OR Apache-2.0
 * Copyright (c) 2026 RTX Transcode Engine contributors
 *
 * MSVC CRT compatibility layer for linking NVIDIA's nvsdk_ngx_s.lib with the
 * MinGW/Zig toolchain.  The stub is compiled with /MT + /GS and only needs the
 * static-local guard helpers, the stack-cookie helpers, and its operator new /
 * delete, so a handful of shims is sufficient.  Nothing here replaces the
 * vendor binary; it is only the CRT surface the COFF objects reference.
 */

#if !defined(_MSC_VER)

#include <windows.h>

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <stdexcept>

extern "C" int _fltused = 1;

// MSVC models this epoch as a TLS slot; MinGW's PE TLS model is incompatible
// with the vendor objects' SECREL relocations, so a plain process-wide word is
// used instead (only guards magic-static initialisation).
extern "C" int _Init_thread_epoch = 0;

extern "C" void _Init_thread_header(int* guard) {
    for (;;) {
        const LONG state = InterlockedCompareExchange(
            reinterpret_cast<volatile LONG*>(guard), -1, 0);
        if (state == 0 || state != -1) {
            return;
        }
        Sleep(0);
    }
}
extern "C" void _Init_thread_footer(int* guard) {
    InterlockedExchange(reinterpret_cast<volatile LONG*>(guard), 1);
}
extern "C" void _Init_thread_abort(int* guard) {
    InterlockedExchange(reinterpret_cast<volatile LONG*>(guard), 0);
}
extern "C" uintptr_t __security_cookie = 0x2B992DDFA232ULL;

extern "C" void __security_check_cookie(uintptr_t value) {
    if (value != __security_cookie) {
        abort();
    }
}
extern "C" int __GSHandlerCheck(void*, void*, void*, void*) { return 1; }

extern "C" int __GSHandlerCheck_EH(void*, void*, void*, void*) { return 1; }

extern "C" void __report_rangecheckfailure(void) { std::abort(); }

// MSVC stack-probe helper referenced by the MSVC-built static dependencies.
// On x64 it only touches the pages the caller is about to allocate; the
// caller performs the actual `sub rsp, rax`.  rax/rcx are preserved.
__asm__(".text\n"
        ".globl __chkstk\n"
        "__chkstk:\n"
        "  pushq %rcx\n"
        "  pushq %rax\n"
        "  cmpq $0x1000, %rax\n"
        "  leaq 0x18(%rsp), %rcx\n"
        "  jbe 2f\n"
        "1:\n"
        "  subq $0x1000, %rcx\n"
        "  orq $0, (%rcx)\n"
        "  subq $0x1000, %rax\n"
        "  cmpq $0x1000, %rax\n"
        "  ja 1b\n"
        "2:\n"
        "  subq %rax, %rcx\n"
        "  orq $0, (%rcx)\n"
        "  popq %rax\n"
        "  popq %rcx\n"
        "  ret\n");

// Clang (including Zig's clang front end) accepts MSVC-mangled asm labels
// directly.  GNU as rejects `?` in the directives GCC emits for such a label,
// so GCC gets explicit quoted-label trampolines below instead.
#if defined(__clang__)
#define NGX_MSVC_LABEL(name) __asm__(name)
#else
#define NGX_MSVC_LABEL(name)
#endif

extern "C" void* ngx_msvc_operator_new(unsigned long long size)
    NGX_MSVC_LABEL("??2@YAPEAX_K@Z");
extern "C" void* ngx_msvc_operator_new(unsigned long long size) {
    void* memory = std::malloc(size == 0 ? 1 : static_cast<size_t>(size));
    if (memory == nullptr) {
        throw std::bad_alloc();
    }
    return memory;
}
extern "C" void ngx_msvc_operator_delete(void* memory) NGX_MSVC_LABEL("??3@YAXPEAX@Z");
extern "C" void ngx_msvc_operator_delete(void* memory) { std::free(memory); }

extern "C" void ngx_msvc_bad_alloc() NGX_MSVC_LABEL("?_Xbad_alloc@std@@YAXXZ");
extern "C" void ngx_msvc_bad_alloc() { throw std::bad_alloc(); }

extern "C" void ngx_msvc_length_error(const char* message)
    NGX_MSVC_LABEL("?_Xlength_error@std@@YAXPEBD@Z");
extern "C" void ngx_msvc_length_error(const char* message) {
    throw std::length_error(message);
}

#if defined(__GNUC__) && !defined(__clang__)
// GNU as only accepts these COFF symbol names when quoted, and GCC emits the
// asm-label form unquoted.  These trampolines are assembled verbatim, so the
// MSVC-mangled names that nvsdk_ngx_s.lib references still exist.
#define NGX_MSVC_TRAMPOLINE(msvc, target) \
    __asm__(".globl \"" msvc "\"\n"       \
            "\"" msvc "\":\n"            \
            "  jmp " target "\n")
NGX_MSVC_TRAMPOLINE("??2@YAPEAX_K@Z", "ngx_msvc_operator_new");
NGX_MSVC_TRAMPOLINE("??3@YAXPEAX@Z", "ngx_msvc_operator_delete");
NGX_MSVC_TRAMPOLINE("?_Xbad_alloc@std@@YAXXZ", "ngx_msvc_bad_alloc");
NGX_MSVC_TRAMPOLINE("?_Xlength_error@std@@YAXPEBD@Z", "ngx_msvc_length_error");
#endif
#endif  // !defined(_MSC_VER)
