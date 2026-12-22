// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors
//
// Single-instance arbitration and the local control pipe (SPEC §3.6, decision
// P18-24): one named mutex elects the instance, one named pipe carries JSON
// lines between the instance and later launches, and every transcode job of
// the process runs through the instance's single EncoderJobQueue.

#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

#include "rtx/i18n.h"
#include "rtx/json.h"
#include "rtx/raii_owners.h"

namespace rtx {
class EncoderJobQueue;
}  // namespace rtx

namespace rtx::instance {

// Production endpoints. Tests inject their own names through the parameters;
// no alias ever points back at the production names.
inline constexpr wchar_t kMutexName[] = L"Local\\CineRTX.SingleInstance";
inline constexpr wchar_t kPipeName[] = L"\\\\.\\pipe\\CineRTX.Instance";

// (open connection, bytes received but not yet consumed)
using Pipe = std::pair<rtx::UniqueHandle, std::string>;

// The whole protocol: one JSON document per line, in both directions.
[[nodiscard]] std::string encodeLine(const rtx::json::Json& document);
[[nodiscard]] std::optional<rtx::json::Json> decodeLine(std::string_view line);

// Takes the named mutex for the rest of the process lifetime (RAII: closing the
// owned handle releases it). An empty handle means another process is the
// instance.
[[nodiscard]] rtx::UniqueHandle acquireMutex(std::wstring_view name);

// Connects to the instance's control pipe. While the pipe does not exist yet
// (the instance creates the mutex before the pipe) or every instance is busy,
// it retries every 100 ms until `timeout` elapses.
[[nodiscard]] Pipe connectPipe(std::wstring_view name,
                               std::chrono::milliseconds timeout = std::chrono::seconds(5));
[[nodiscard]] bool sendLine(const rtx::UniqueHandle& pipe, std::string_view line);
[[nodiscard]] std::optional<std::string> readLine(Pipe& pipe);

// Writes one reply line; false once the peer is gone.
using Emit = std::function<bool(const rtx::json::Json&)>;
// `stop` observes the serve() shutdown request: a long-running handler must
// abandon its work and return when it fires.
using Handler =
    std::function<void(const rtx::json::Json& request, const Emit& emit, std::stop_token stop)>;

// Accepts pipe connections until `stop` is requested. Each connection carries
// one request line and is handled on its own thread, so a blocking transcode
// never stalls window activation or a WebUI handoff. Returns false when the
// owner-only pipe cannot be created; the caller keeps running without
// accepting control requests.
bool serve(std::wstring_view name, Handler handler, std::stop_token stop);

// Stops a serve() thread: requests the stop, wakes the blocking accept with a
// throwaway connection and joins. Every worker handler has returned afterwards.
void stopServer(std::jthread& server, std::wstring_view name);

// Enqueues the request's profile on the process queue (starting its worker)
// and streams queued/waiting/progress replies; the last reply carries the exit
// code, which is also returned. A dead peer or an instance shutdown cancels
// the submitted job.
[[nodiscard]] int runQueuedTranscode(EncoderJobQueue& queue, LanguageState& language,
                                    const rtx::json::Json& request, const Emit& emit,
                                    std::stop_token stop);

// Returns the running WebUI URL when a request matches its port and state
// document; otherwise nullopt, with `error` naming the running endpoint.
[[nodiscard]] std::optional<std::string> reuseWebUi(
    int running_port, const std::filesystem::path& running_state,
    std::string_view running_url, int port, const std::filesystem::path& state,
    std::string& error);

// Dispatches one decoded request. `activate` brings the instance window
// forward and reports whether it exists; a non-empty path is handed to the
// window first (quick-play from a later launch). `webui` starts or reuses the
// WebUI service for the requested port and state document, returns its URL and
// fills `error` when the request cannot be served (nullopt on failure).
void handleRequest(const rtx::json::Json& request, const Emit& emit, EncoderJobQueue& queue,
                   LanguageState& language,
                   const std::function<bool(const std::optional<std::filesystem::path>&)>& activate,
                   const std::function<std::optional<std::string>(int, const std::filesystem::path&,
                                                                 std::string&)>& webui,
                   std::stop_token stop);

}  // namespace rtx::instance
