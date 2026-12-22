// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors
//
// D-3: shared service surface of the embedded WebUI backend. The transport
// (webui_server.cpp) maps HTTP onto these calls; the service units
// (webui_state.cpp, webui_jobs.cpp, webui_player.cpp) own the business logic
// and never see a socket, HTTP status text or a client handle.

#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#include "rtx/i18n.h"
#include "rtx/job_queue.h"
#include "rtx/json.h"
#include "rtx/logger.h"
#include "rtx/status.h"

namespace httplib {
class Server;
}  // namespace httplib

namespace rtx::web {

// ---------------------------------------------------------------------------
// Server instance. The service state is one aggregate of standard types owned
// by runWebUiServer; there are no module-level service variables. Named
// class/struct declarations are capped by cmake/AuditTypes.cmake, so the
// subsystems are std::tuple aliases (the same std-first idiom as
// rtx::gui::DeferredRetirementPool) and the instance is their aggregate.
// ---------------------------------------------------------------------------

// (mutex, document, path on disk, temp directory)
using StateDocument =
    std::tuple<std::mutex, rtx::json::Json, std::filesystem::path, std::filesystem::path>;
// (mutex, document, last SSE publish time)
using RuntimeDocument =
    std::tuple<std::mutex, rtx::json::Json, std::chrono::steady_clock::time_point>;
// (mutex, wake-up, per-client event queues)
using EventBus = std::tuple<std::mutex, std::condition_variable,
                            std::vector<std::shared_ptr<std::deque<std::string>>>>;
// (mutex, canonical paths a real in-process action allowed)
using MediaAllowlist = std::tuple<std::mutex, std::vector<std::filesystem::path>>;
// (control mutex, borrowed process queue, event token, live event flag)
using JobService = std::tuple<std::mutex, EncoderJobQueue*, std::uint64_t,
                             std::shared_ptr<std::atomic<bool>>>;
// (control mutex, state mutex, worker, stop request, running, exit code, has
//  exit, error, input, gears)
using PlayerService = std::tuple<std::mutex, std::mutex, std::jthread, std::atomic<bool>,
                                 std::atomic<bool>, int, bool, std::string, std::string,
                                 rtx::json::Json>;
// (mutex, HTTP transport, accepted client sockets)
using SocketSet = std::tuple<std::mutex, httplib::Server*, std::vector<std::uintptr_t>>;

// (shutdown request, state document, runtime document, SSE bus, media
//  allowlist, job queue, player, sockets, borrowed logger, borrowed language
//  state)
using WebUiServer =
    std::tuple<std::atomic<bool>, StateDocument, RuntimeDocument, EventBus, MediaAllowlist,
               JobService, PlayerService, SocketSet, Logger*, LanguageState*>;

inline std::atomic<bool>& shutdownFlag(WebUiServer& server) noexcept { return std::get<0>(server); }
inline StateDocument& stateOf(WebUiServer& server) noexcept { return std::get<1>(server); }
inline RuntimeDocument& runtimeOf(WebUiServer& server) noexcept { return std::get<2>(server); }
inline EventBus& busOf(WebUiServer& server) noexcept { return std::get<3>(server); }
inline MediaAllowlist& mediaOf(WebUiServer& server) noexcept { return std::get<4>(server); }
inline JobService& jobsOf(WebUiServer& server) noexcept { return std::get<5>(server); }
inline PlayerService& playerOf(WebUiServer& server) noexcept { return std::get<6>(server); }
inline SocketSet& socketsOf(WebUiServer& server) noexcept { return std::get<7>(server); }
// Borrowed, never owned: points at the composition root's logger for the whole
// server lifetime.
inline Logger& loggerOf(WebUiServer& server) noexcept { return *std::get<8>(server); }
// Borrowed, never owned: the composition root's language state, shared with the
// profile ingestion path (ui.lang) and readable from every request thread.
inline LanguageState& languageOf(WebUiServer& server) noexcept { return *std::get<9>(server); }

inline std::mutex& stateMutex(StateDocument& state) noexcept { return std::get<0>(state); }
inline rtx::json::Json& stateDocument(StateDocument& state) noexcept { return std::get<1>(state); }
inline std::filesystem::path& statePath(StateDocument& state) noexcept { return std::get<2>(state); }
inline std::filesystem::path& tempDirectory(StateDocument& state) noexcept { return std::get<3>(state); }

inline std::mutex& runtimeMutex(RuntimeDocument& runtime) noexcept { return std::get<0>(runtime); }
inline rtx::json::Json& runtimeDocument(RuntimeDocument& runtime) noexcept { return std::get<1>(runtime); }
inline std::chrono::steady_clock::time_point& lastPublish(RuntimeDocument& runtime) noexcept {
    return std::get<2>(runtime);
}

inline std::mutex& busMutex(EventBus& bus) noexcept { return std::get<0>(bus); }
inline std::condition_variable& busCondition(EventBus& bus) noexcept { return std::get<1>(bus); }
inline std::vector<std::shared_ptr<std::deque<std::string>>>& busClients(EventBus& bus) noexcept {
    return std::get<2>(bus);
}

inline std::mutex& mediaMutex(MediaAllowlist& media) noexcept { return std::get<0>(media); }
inline std::vector<std::filesystem::path>& mediaPaths(MediaAllowlist& media) noexcept {
    return std::get<1>(media);
}

inline std::mutex& jobControlMutex(JobService& jobs) noexcept { return std::get<0>(jobs); }
inline EncoderJobQueue*& jobQueue(JobService& jobs) noexcept { return std::get<1>(jobs); }
inline std::uint64_t& jobEventToken(JobService& jobs) noexcept { return std::get<2>(jobs); }
inline std::shared_ptr<std::atomic<bool>>& jobEventLive(JobService& jobs) noexcept {
    return std::get<3>(jobs);
}

inline std::mutex& playerControlMutex(PlayerService& player) noexcept { return std::get<0>(player); }
inline std::mutex& playerMutex(PlayerService& player) noexcept { return std::get<1>(player); }
inline std::jthread& playerThread(PlayerService& player) noexcept { return std::get<2>(player); }
inline std::atomic<bool>& playerStop(PlayerService& player) noexcept { return std::get<3>(player); }
inline std::atomic<bool>& playerRunning(PlayerService& player) noexcept { return std::get<4>(player); }
inline int& playerExitCode(PlayerService& player) noexcept { return std::get<5>(player); }
inline bool& playerHasExit(PlayerService& player) noexcept { return std::get<6>(player); }
inline std::string& playerError(PlayerService& player) noexcept { return std::get<7>(player); }
inline std::string& playerInput(PlayerService& player) noexcept { return std::get<8>(player); }
inline rtx::json::Json& playerGears(PlayerService& player) noexcept { return std::get<9>(player); }

inline std::mutex& socketMutex(SocketSet& sockets) noexcept { return std::get<0>(sockets); }
inline httplib::Server*& transportOf(SocketSet& sockets) noexcept { return std::get<1>(sockets); }
inline std::vector<std::uintptr_t>& clientSockets(SocketSet& sockets) noexcept {
    return std::get<2>(sockets);
}

// ---------------------------------------------------------------------------
// State document, runtime document and media allowlist (webui_state.cpp).
// ---------------------------------------------------------------------------

std::string readWholeFile(const std::filesystem::path& path);
rtx::json::Json stateSnapshot(StateDocument& state);
bool stateMutate(Logger& logger, StateDocument& state,
                 std::move_only_function<void(rtx::json::Json&)> fn, bool persist = true);
const rtx::json::Json* jsonMember(const rtx::json::Json& object, std::string_view key);
std::string jsonStringOr(const rtx::json::Json& object, std::string_view key,
                         std::string_view fallback = {});
bool jsonIsObject(const rtx::json::Json& value);
void trimArray(rtx::json::Json& array, std::size_t max_items);
rtx::json::Json job0Json();
rtx::json::Json runtimeSnapshot(RuntimeDocument& runtime);
void publishEvent(EventBus& bus, const rtx::json::Json& event);
void house(WebUiServer& server, std::move_only_function<void(rtx::json::Json&)> fn,
           bool force = false, bool persist = false);
rtx::json::Json sectionsJson(const rtx::json::Json& doc);
void attachPipelinePlan(rtx::json::Json& doc, LanguageState& language);
rtx::json::Json outgoingState(WebUiServer& server);
void publishStateFile(WebUiServer& server);
void seedRuntime(WebUiServer& server);
bool validateWebSchema(std::string& problem);

// In-process media allowlist: only paths a real action in this process opened.
std::filesystem::path canonicalMediaPath(const std::filesystem::path& path);
void allowMedia(MediaAllowlist& media, const std::filesystem::path& path);
bool mediaAllowed(MediaAllowlist& media, const std::filesystem::path& canonical);
std::optional<std::pair<std::uint64_t, std::uint64_t>> parseByteRange(std::string_view header,
                                                                     std::uint64_t size);
std::string mediaType(std::string_view path_text);
std::uint64_t completeBoxBoundary(const std::filesystem::path& path, std::uint64_t size);
Result<std::string> listDirectory(std::string_view raw);

// ---------------------------------------------------------------------------
// Job queue control (webui_jobs.cpp).
// ---------------------------------------------------------------------------

void applyJobEvent(WebUiServer& server, const JobQueueEvent& event);
Result<rtx::json::Json> jobAction(WebUiServer& server, std::string_view body);
void restorePendingJobs(WebUiServer& server);
void syncQueueFromEngine(WebUiServer& server);

// ---------------------------------------------------------------------------
// In-process player (webui_player.cpp).
// ---------------------------------------------------------------------------

std::filesystem::path playerOutputPath(StateDocument& state);
void removePlayerOutput(StateDocument& state);
rtx::json::Json playerStatusJson(WebUiServer& server);
void stopPlayer(PlayerService& player);
Result<void> playerStart(WebUiServer& server, std::string_view body);

}  // namespace rtx::web
