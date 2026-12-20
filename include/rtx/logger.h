// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors
//
// Zero-dependency C++26 runtime telemetry and diagnostic logger.
//
// Design principles (KISS & Occam's Razor):
//   - Zero external dependencies (no spdlog, no fmtlib, no heap-heavy sinks).
//   - Native Win32 kernel debugger / Sysinternals DebugView & Remote DebugView
//     (OutputDebugStringW) output with unified "[CineRTX]" filter prefix, PID,
//     TID, severity, and source location.
//   - Optional stderr console output (automatically suppressed in pure JSON /
//     --session-stdio mode so stdout/stderr pipes remain machine-clean).
//   - Optional callback hook so Win32 GUI and WebUI (--session-stdio) receive
//     structured real-time log lines without regex scraping.
//   - Explicit ownership: the composition root (CLI/GUI/WebUI entry point)
//     creates one rtx::Logger and hands it to every component that logs. There
//     is no process-wide mutable logger state, no singleton and no service
//     locator.

#pragma once

#include <atomic>
#include <cstdint>
#include <format>
#include <functional>
#include <iterator>
#include <memory>
#include <mutex>
#include <source_location>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>

#include "rtx/enum_reflection.h"

namespace rtx {

enum class LogLevel : uint8_t {
    Debug = 0,
    Info = 1,
    Warn = 2,
    Error = 3,
    Silent = 4,
};

// Wire names of LogLevel: the session-stdio JSONL protocol and the DebugView
// lines carry these exact tokens. One table drives the lookup, and magic_enum
// checks at compile time that no enumerator is missing from it.
inline constexpr std::pair<LogLevel, const char*> kLogLevelWireNames[] = {
    {LogLevel::Debug, "DEBUG"}, {LogLevel::Info, "INFO"}, {LogLevel::Warn, "WARN"},
    {LogLevel::Error, "ERROR"}, {LogLevel::Silent, "SILENT"},
};
static_assert(magic_enum::enum_count<LogLevel>() == std::size(kLogLevelWireNames),
              "LogLevel wire-name table must cover every enumerator");
// Severity is compared numerically and the token is serialized as a string.
static_assert(static_cast<uint8_t>(LogLevel::Debug) == 0 &&
                  static_cast<uint8_t>(LogLevel::Info) == 1 &&
                  static_cast<uint8_t>(LogLevel::Warn) == 2 &&
                  static_cast<uint8_t>(LogLevel::Error) == 3 &&
                  static_cast<uint8_t>(LogLevel::Silent) == 4,
              "LogLevel integer values are part of the diagnostic contract");

[[nodiscard]] constexpr const char* logLevelName(LogLevel level) noexcept {
    for (const auto& [value, name] : kLogLevelWireNames) {
        if (value == level) return name;
    }
    return "INFO";
}
using LogSinkCallback = std::function<void(LogLevel level, std::string_view message)>;

// The owned logging dependency. One instance per process, created by the
// composition root and passed by reference (or through an owning aggregate) to
// every component that logs.
//
// Layout: (minimum level, console enabled, sink mutex, callback).
// The tuple is opaque to callers: only the free functions below touch its
// elements, and the mutex always guards the callback.
//
// This is a std::tuple alias rather than a named struct because the project's
// named-type budget is at its hard cap (35/35, cmake/AuditTypes.cmake); the
// std-first tuple idiom is the same one used by WebUiServer, PlaybackOptions and
// PlaybackClockState. std::mutex is neither movable nor constructible in place
// inside std::tuple, so the logger owns it through std::unique_ptr.
using Logger = std::tuple<std::atomic<LogLevel>, std::atomic<bool>,
                          std::unique_ptr<std::mutex>, LogSinkCallback>;

// Creates a logger with the historical defaults: Info threshold, console on,
// no callback.
[[nodiscard]] Logger makeLogger();

void setLogLevel(Logger& logger, LogLevel min_level) noexcept;
// Controls minimum severity for stderr console emission (DebugView always
// receives Info/Warn/Error, and Debug when min_level <= LogLevel::Debug).

void setConsoleLogEnabled(Logger& logger, bool enabled) noexcept;
// Enables or disables stderr console emission (e.g. disabled during --json or
// --session-stdio when logs are routed as JSONL events on stdout).
[[nodiscard]] bool isConsoleLogEnabled(const Logger& logger) noexcept;

void setLogCallback(Logger& logger, LogSinkCallback callback);
// Registers an optional in-process listener (GUI status/telemetry or
// --session-stdio JSONL emitter). Pass nullptr / empty function to clear.

void logWrite(Logger& logger, LogLevel level, std::string_view message,
// Core non-template sink entry point.
              std::source_location loc = std::source_location::current()) noexcept;

// Sanitises and caps one free-form event value (path, error detail, note): quotes and
// control characters are replaced so the event stays on a single line, and the text is
// truncated so a line stays inside the 512-character budget of doc 13 §5.1.
[[nodiscard]] inline std::string logEventText(std::string_view text, std::size_t max_length = 160) {
    const std::size_t limit = text.size() < max_length ? text.size() : max_length;
    std::string out;
    out.reserve(limit);
    for (std::size_t i = 0; i < limit; ++i) {
        const char c = text[i];
        out.push_back(c == '"' ? '\'' : (c == '\n' || c == '\r' || c == '\t') ? ' ' : c);
    }
    return out;
}

inline void logInfo(Logger& logger, std::string_view message,
                    std::source_location loc = std::source_location::current()) noexcept {
    logWrite(logger, LogLevel::Info, message, loc);
}

// Structured single-line event: "ev=<namespace>.<event> <key>=<value> ...". The grammar
// (lowercase keys, no spaces in values, fixed key order, missing fields omitted, detail
// last) is the observability contract in docs/phase17/13 §5.1. Free-form values must go
// through logEventText. This is a function template, not a type: the type budget is
// untouched (cmake/AuditTypes.cmake).
template <typename... Args>
void logEvent(Logger& logger, std::string_view event,
              std::format_string<Args...> fmt, Args&&... args) {
    logInfo(logger, std::format("ev={} ", event) + std::format(fmt, std::forward<Args>(args)...));
}

inline void logWarn(Logger& logger, std::string_view message,
                    std::source_location loc = std::source_location::current()) noexcept {
    logWrite(logger, LogLevel::Warn, message, loc);
}
inline void logError(Logger& logger, std::string_view message,
                     std::source_location loc = std::source_location::current()) noexcept {
    logWrite(logger, LogLevel::Error, message, loc);
}
}  // namespace rtx
