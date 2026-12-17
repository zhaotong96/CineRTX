// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors

#include "rtx/logger.h"

#include <atomic>
#include <cstdio>
#include <format>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace rtx {
namespace {

// Logger tuple layout; keep in sync with the alias in logger.h.
constexpr std::size_t kMinLevel = 0;
constexpr std::size_t kConsoleEnabled = 1;
constexpr std::size_t kSinkMutex = 2;
constexpr std::size_t kCallback = 3;

std::atomic<LogLevel>& minLevel(Logger& logger) noexcept { return std::get<kMinLevel>(logger); }
const std::atomic<LogLevel>& minLevel(const Logger& logger) noexcept {
    return std::get<kMinLevel>(logger);
}
std::atomic<bool>& consoleEnabled(Logger& logger) noexcept {
    return std::get<kConsoleEnabled>(logger);
}
const std::atomic<bool>& consoleEnabled(const Logger& logger) noexcept {
    return std::get<kConsoleEnabled>(logger);
}
std::mutex& sinkMutex(Logger& logger) noexcept { return *std::get<kSinkMutex>(logger); }
LogSinkCallback& callback(Logger& logger) noexcept { return std::get<kCallback>(logger); }

constexpr std::string_view shortFileName(std::string_view path) noexcept {
    const size_t slash = path.find_last_of("/\\");
    return slash == std::string_view::npos ? path : path.substr(slash + 1);
}
#if defined(_WIN32)
// Kept local: the logging path must not allocate on the heap, so it uses a stack buffer
// instead of the shared rtx::str converters.
void emitDebugViewUtf8(std::string_view line) noexcept {
    if (line.empty()) {
        return;
    }
    wchar_t wide_stack[1024];
    const int needed = ::MultiByteToWideChar(
        CP_UTF8, 0, line.data(), static_cast<int>(line.size()), nullptr, 0);
    if (needed <= 0) {
        return;
    }
    if (needed + 1 <= static_cast<int>(std::size(wide_stack))) {
        const int written = ::MultiByteToWideChar(
            CP_UTF8, 0, line.data(), static_cast<int>(line.size()),
            wide_stack, static_cast<int>(std::size(wide_stack)) - 1);
        wide_stack[written > 0 ? written : 0] = L'\0';
        ::OutputDebugStringW(wide_stack);
        return;
    }
    try {
        std::wstring wide(static_cast<size_t>(needed), L'\0');
        ::MultiByteToWideChar(CP_UTF8, 0, line.data(), static_cast<int>(line.size()),
                              wide.data(), needed);
        ::OutputDebugStringW(wide.c_str());
    } catch (...) {
    }
}
#endif

}  // namespace

Logger makeLogger() {
    return Logger{LogLevel::Info, true, std::make_unique<std::mutex>(), LogSinkCallback{}};
}

void setLogLevel(Logger& logger, LogLevel min_level) noexcept {
    minLevel(logger).store(min_level, std::memory_order_relaxed);
}
void setConsoleLogEnabled(Logger& logger, bool enabled) noexcept {
    consoleEnabled(logger).store(enabled, std::memory_order_relaxed);
}
bool isConsoleLogEnabled(const Logger& logger) noexcept {
    return consoleEnabled(logger).load(std::memory_order_relaxed);
}
void setLogCallback(Logger& logger, LogSinkCallback cb) {
    std::lock_guard<std::mutex> lock(sinkMutex(logger));
    callback(logger) = std::move(cb);
}
void logWrite(Logger& logger, LogLevel level, std::string_view message,
              std::source_location loc) noexcept {
    const LogLevel threshold = minLevel(logger).load(std::memory_order_relaxed);
    if (level == LogLevel::Silent) {
        return;
    }
    if (level == LogLevel::Debug && threshold > LogLevel::Debug) {
        return;
    }
    try {
        const std::string_view file = shortFileName(loc.file_name());
#if defined(_WIN32)
        const unsigned long pid = static_cast<unsigned long>(::GetCurrentProcessId());
        const unsigned long tid = static_cast<unsigned long>(::GetCurrentThreadId());
        const std::string dbg_line = std::format(
            "[CineRTX][P:{}/T:{}][{}][{}:{}] {}\n",
            pid, tid, logLevelName(level), file, loc.line(), message);
        emitDebugViewUtf8(dbg_line);
#endif

        LogSinkCallback cb_copy;
        {
            std::lock_guard<std::mutex> lock(sinkMutex(logger));
            cb_copy = callback(logger);
        }
        if (cb_copy) {
            cb_copy(level, message);
        }
        if (static_cast<uint8_t>(level) >= static_cast<uint8_t>(threshold) &&
            consoleEnabled(logger).load(std::memory_order_relaxed)) {
            const std::string console_line = std::format(
                "[CineRTX][{}][{}:{}] {}\n",
                logLevelName(level), file, loc.line(), message);
            std::fwrite(console_line.data(), 1, console_line.size(), stderr);
            std::fflush(stderr);
        }
    } catch (...) {
    }
}
}  // namespace rtx
// Logging must never throw across ABI or destructors.
