// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors
//
// D-3: embedded WebUI service. The browser front end (index.html/app.js/app.css,
// generated into .rdata by cmake/GenerateWebAssets.cmake) talks to this loopback
// HTTP/SSE bridge inside CineRTX.exe. Jobs run on the in-process
// EncoderJobQueue and playback on MediaPlaybackSession; no engine subprocess.
//
// Winsock is resolved dynamically through rtx::sys (zero static ws2_32 import,
// AuditImports red line). One accept thread; one std::jthread per connection.
// All service state lives in one WebUiServer aggregate owned by runWebUiServer
// (16 号立项 §4); teardown is explicit and deterministic (shutdownServer).

#include "webui_server.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <cwctype>
#include <deque>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#include "rtx/hw_transcode.h"
#include "rtx/io.h"
#include "rtx/job_queue.h"
#include "rtx/json.h"
#include "rtx/logger.h"
#include "rtx/param_schema.h"
#include "rtx/playback_enhance.h"
#include "rtx/playback_pipeline.h"
#include "rtx/playback_session.h"
#include "rtx/string_utils.h"
#include "rtx/sys_dynload.h"
#include "shim_probe.h"
#include "webui_assets.generated.h"

namespace rtx::web {
namespace {

constexpr std::uintptr_t kInvalidSocket = ~std::uintptr_t{0};
constexpr std::size_t kMaxBody = 4u * 1024u * 1024u;
constexpr std::size_t kChunkBytes = 64u * 1024u;
constexpr std::size_t kMaxEvents = 512;
constexpr std::size_t kMaxLogTail = 400;
constexpr std::size_t kMaxDirectoryEntries = 2000;
constexpr auto kRuntimePublishInterval = std::chrono::milliseconds(250);

// W-11: SO_RCVTIMEO per blocking recv; a silent peer gets readRequest's 400 + close.
// /events never recvs after its request line, so SSE streams are not affected.
constexpr DWORD kClientReadTimeoutMs = 5000;
// W-11: caps live connection threads (several tabs, one SSE stream each); excess gets 503.
constexpr std::size_t kMaxConnections = 64;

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
// (control mutex, queue)
using JobService = std::tuple<std::mutex, std::unique_ptr<EncoderJobQueue>>;
// (control mutex, state mutex, worker, stop request, running, exit code, has
//  exit, error, input, gears)
using PlayerService = std::tuple<std::mutex, std::mutex, std::jthread, std::atomic<bool>,
                                 std::atomic<bool>, int, bool, std::string, std::string,
                                 rtx::json::Json>;
// (mutex, listening socket, accepted client sockets)
using SocketSet = std::tuple<std::mutex, std::uintptr_t, std::vector<std::uintptr_t>>;
// (mutex, connection threads)
using ConnectionSet =
    std::tuple<std::mutex,
               std::deque<std::pair<std::jthread, std::shared_ptr<std::atomic<bool>>>>>;

// (shutdown request, state document, runtime document, SSE bus, media
//  allowlist, job queue, player, sockets, connections, borrowed logger,
//  borrowed language state)
using WebUiServer =
    std::tuple<std::atomic<bool>, StateDocument, RuntimeDocument, EventBus, MediaAllowlist,
               JobService, PlayerService, SocketSet, ConnectionSet, Logger*, LanguageState*>;

std::atomic<bool>& shutdownFlag(WebUiServer& server) noexcept { return std::get<0>(server); }
StateDocument& stateOf(WebUiServer& server) noexcept { return std::get<1>(server); }
RuntimeDocument& runtimeOf(WebUiServer& server) noexcept { return std::get<2>(server); }
EventBus& busOf(WebUiServer& server) noexcept { return std::get<3>(server); }
MediaAllowlist& mediaOf(WebUiServer& server) noexcept { return std::get<4>(server); }
JobService& jobsOf(WebUiServer& server) noexcept { return std::get<5>(server); }
PlayerService& playerOf(WebUiServer& server) noexcept { return std::get<6>(server); }
SocketSet& socketsOf(WebUiServer& server) noexcept { return std::get<7>(server); }
ConnectionSet& connectionsOf(WebUiServer& server) noexcept { return std::get<8>(server); }
// Borrowed, never owned: points at the composition root's logger for the whole
// server lifetime.
Logger& loggerOf(WebUiServer& server) noexcept { return *std::get<9>(server); }
// Borrowed, never owned: the composition root's language state, shared with the
// profile ingestion path (ui.lang) and readable from every request thread.
LanguageState& languageOf(WebUiServer& server) noexcept { return *std::get<10>(server); }

std::mutex& stateMutex(StateDocument& state) noexcept { return std::get<0>(state); }
rtx::json::Json& stateDocument(StateDocument& state) noexcept { return std::get<1>(state); }
std::filesystem::path& statePath(StateDocument& state) noexcept { return std::get<2>(state); }
std::filesystem::path& tempDirectory(StateDocument& state) noexcept { return std::get<3>(state); }

std::mutex& runtimeMutex(RuntimeDocument& runtime) noexcept { return std::get<0>(runtime); }
rtx::json::Json& runtimeDocument(RuntimeDocument& runtime) noexcept { return std::get<1>(runtime); }
std::chrono::steady_clock::time_point& lastPublish(RuntimeDocument& runtime) noexcept {
    return std::get<2>(runtime);
}

std::mutex& busMutex(EventBus& bus) noexcept { return std::get<0>(bus); }
std::condition_variable& busCondition(EventBus& bus) noexcept { return std::get<1>(bus); }
std::vector<std::shared_ptr<std::deque<std::string>>>& busClients(EventBus& bus) noexcept {
    return std::get<2>(bus);
}

std::mutex& mediaMutex(MediaAllowlist& media) noexcept { return std::get<0>(media); }
std::vector<std::filesystem::path>& mediaPaths(MediaAllowlist& media) noexcept {
    return std::get<1>(media);
}

std::mutex& jobControlMutex(JobService& jobs) noexcept { return std::get<0>(jobs); }
std::unique_ptr<EncoderJobQueue>& jobQueue(JobService& jobs) noexcept { return std::get<1>(jobs); }

std::mutex& playerControlMutex(PlayerService& player) noexcept { return std::get<0>(player); }
std::mutex& playerMutex(PlayerService& player) noexcept { return std::get<1>(player); }
std::jthread& playerThread(PlayerService& player) noexcept { return std::get<2>(player); }
std::atomic<bool>& playerStop(PlayerService& player) noexcept { return std::get<3>(player); }
std::atomic<bool>& playerRunning(PlayerService& player) noexcept { return std::get<4>(player); }
int& playerExitCode(PlayerService& player) noexcept { return std::get<5>(player); }
bool& playerHasExit(PlayerService& player) noexcept { return std::get<6>(player); }
std::string& playerError(PlayerService& player) noexcept { return std::get<7>(player); }
std::string& playerInput(PlayerService& player) noexcept { return std::get<8>(player); }
rtx::json::Json& playerGears(PlayerService& player) noexcept { return std::get<9>(player); }

std::mutex& socketMutex(SocketSet& sockets) noexcept { return std::get<0>(sockets); }
std::uintptr_t& listenSocket(SocketSet& sockets) noexcept { return std::get<1>(sockets); }
std::vector<std::uintptr_t>& clientSockets(SocketSet& sockets) noexcept {
    return std::get<2>(sockets);
}

std::mutex& connectionMutex(ConnectionSet& connections) noexcept {
    return std::get<0>(connections);
}
std::deque<std::pair<std::jthread, std::shared_ptr<std::atomic<bool>>>>& connections(
    ConnectionSet& set) noexcept {
    return std::get<1>(set);
}

// Default-initializes the fields whose zero value is not the service value.
// Runs before any thread exists.
void initServer(WebUiServer& server, Logger& logger, LanguageState& language) {
    std::get<9>(server) = &logger;
    std::get<10>(server) = &language;
    shutdownFlag(server).store(false);
    stateDocument(stateOf(server)) = rtx::json::Json::object();
    runtimeDocument(runtimeOf(server)) = rtx::json::Json::object();
    listenSocket(socketsOf(server)) = kInvalidSocket;
    playerStop(playerOf(server)).store(false);
    playerRunning(playerOf(server)).store(false);
    playerGears(playerOf(server)) = rtx::json::Json::object();
}

// ---------------------------------------------------------------------------
// State document: single owner, single mutex, atomic replace on disk.
// ---------------------------------------------------------------------------

std::string readWholeFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

bool writeWholeFile(const std::filesystem::path& path, std::string_view data) {
    std::filesystem::path tmp = path;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out.write(data.data(), static_cast<std::streamsize>(data.size()));
        if (!out) return false;
    }
    std::error_code ec;
    std::filesystem::rename(tmp, path, ec);
    if (ec) {
        std::filesystem::remove(tmp, ec);
        return false;
    }
    return true;
}

rtx::json::Json stateSnapshot(StateDocument& state) {
    std::lock_guard<std::mutex> lock(stateMutex(state));
    return stateDocument(state);
}

// Transactional update: mutate a copy, persist it atomically, and only swap it
// into memory when the disk write succeeded. A failed persist keeps the old
// in-memory document, so memory and disk never diverge.
bool stateMutate(Logger& logger, StateDocument& state,
                 std::move_only_function<void(rtx::json::Json&)> fn, bool persist = true) {
    std::lock_guard<std::mutex> lock(stateMutex(state));
    rtx::json::Json candidate = stateDocument(state);
    fn(candidate);
    if (!persist) {
        stateDocument(state) = std::move(candidate);
        return true;
    }
    const auto text = rtx::json::dumpJson(candidate);
    if (!text) {
        rtx::logError(logger, "webui: state document serialization failed: " + text.error().toString());
        return false;
    }
    if (!writeWholeFile(statePath(state), *text)) {
        rtx::logError(logger, "webui: state document write failed");
        return false;
    }
    stateDocument(state) = std::move(candidate);
    return true;
}

std::filesystem::path playerOutputPath(StateDocument& state);

std::string timestamp() {
    const std::time_t now = std::time(nullptr);
    std::tm tm{};
    localtime_s(&tm, &now);
    std::array<char, 32> buffer{};
    std::strftime(buffer.data(), buffer.size(), "%Y-%m-%dT%H:%M:%S", &tm);
    return buffer.data();
}

std::string clockStamp() {
    const std::time_t now = std::time(nullptr);
    std::tm tm{};
    localtime_s(&tm, &now);
    std::array<char, 16> buffer{};
    std::strftime(buffer.data(), buffer.size(), "%H:%M:%S", &tm);
    return buffer.data();
}

// ---------------------------------------------------------------------------
// JSON accessors over the central DOM boundary (no string surgery).
// ---------------------------------------------------------------------------

const rtx::json::Json* jsonMember(const rtx::json::Json& object, std::string_view key) {
    if (!object.is_object()) return nullptr;
    const auto found = object.find(std::string(key));
    return found == object.end() ? nullptr : &*found;
}

// Non-string members come back as their serialized token so callers can reject
// them instead of silently treating `5` as the text "5".
std::string jsonStringOr(const rtx::json::Json& object, std::string_view key,
                         std::string_view fallback = {}) {
    const rtx::json::Json* value = jsonMember(object, key);
    if (value == nullptr) return std::string(fallback);
    if (value->is_string()) return value->get<std::string>();
    return rtx::json::dumpJson(*value).value_or("null");
}

bool jsonIsObject(const rtx::json::Json& value) { return value.is_object(); }

// Keeps a JSON array bounded by dropping the oldest entries.
void trimArray(rtx::json::Json& array, std::size_t max_items) {
    if (!array.is_array()) return;
    while (array.size() > max_items) array.erase(array.begin());
}

double finiteOrZero(double value) { return std::isfinite(value) ? value : 0.0; }

// ---------------------------------------------------------------------------
// Runtime document (server-owned) + SSE event bus.
// ---------------------------------------------------------------------------

rtx::json::Json job0Json() {
    return rtx::json::Json{
        {"status", "idle"},
        {"startedAt", nullptr},
        {"endedAt", nullptr},
        {"exitCode", nullptr},
        {"error", nullptr},
        {"progress", rtx::json::Json{{"pct", 0.0}, {"frames", 0}, {"total", 0}, {"fps", 0.0}}},
        {"report", nullptr},
        {"logTail", rtx::json::Json::array()}};
}

rtx::json::Json defaultRuntimeJson() {
    return rtx::json::Json{
        {"probe", nullptr},
        {"engine", rtx::json::Json{{"found", false}, {"resolved", ""}, {"version", ""}}},
        {"job", job0Json()}};
}

rtx::json::Json runtimeSnapshot(RuntimeDocument& runtime) {
    std::lock_guard<std::mutex> lock(runtimeMutex(runtime));
    return runtimeDocument(runtime);
}

void publishEvent(EventBus& bus, const rtx::json::Json& event) {
    const std::string text = rtx::json::dumpJson(event).value_or("{}");
    {
        std::lock_guard<std::mutex> lock(busMutex(bus));
        for (auto& queue : busClients(bus)) {
            queue->push_back(text);
            if (queue->size() > kMaxEvents) queue->pop_front();
        }
    }
    busCondition(bus).notify_all();
}

// Mirrors the Python bridge's house(): mutate the runtime document, publish at
// most 4 Hz (unless forced) and optionally persist it into the state document.
// Persistence is transactional: the in-memory state is only replaced when the
// disk write succeeded.
void house(WebUiServer& server, std::move_only_function<void(rtx::json::Json&)> fn, bool force = false,
           bool persist = false) {
    auto& runtime = runtimeOf(server);
    rtx::json::Json snapshot;
    rtx::json::Json persist_doc;
    bool publish = false;
    {
        std::lock_guard<std::mutex> lock(runtimeMutex(runtime));
        fn(runtimeDocument(runtime));
        const auto now = std::chrono::steady_clock::now();
        publish = force || (now - lastPublish(runtime)) >= kRuntimePublishInterval;
        if (publish) {
            lastPublish(runtime) = now;
            snapshot = runtimeDocument(runtime);
        }
        if (persist) persist_doc = runtimeDocument(runtime);
    }
    if (publish) {
        publishEvent(busOf(server), rtx::json::Json{{"type", "runtime"}, {"runtime", snapshot}});
    }
    if (persist) {
        stateMutate(loggerOf(server), stateOf(server),
                    [&persist_doc](rtx::json::Json& candidate) { candidate["runtime"] = persist_doc; });
    }
}

constexpr std::array<std::string_view, 6> kSections{"ui", "profile", "engine", "queue", "player",
                                                   "nle"};

rtx::json::Json sectionsJson(const rtx::json::Json& doc) {
    rtx::json::Json out = rtx::json::Json::object();
    for (const std::string_view key : kSections) {
        const rtx::json::Json* value = jsonMember(doc, key);
        out[std::string(key)] = value != nullptr ? *value : rtx::json::Json(nullptr);
    }
    return out;
}

// ---------------------------------------------------------------------------
// HTTP wire primitives.
// ---------------------------------------------------------------------------

bool sendAll(std::uintptr_t client, std::string_view data) {
    while (!data.empty()) {
        const int chunk = static_cast<int>(std::min<std::size_t>(data.size(), kChunkBytes));
        const int sent = rtx::sys::wsSend(client, data.data(), chunk, 0);
        if (sent <= 0) return false;
        data.remove_prefix(static_cast<std::size_t>(sent));
    }
    return true;
}

std::string_view statusText(int status) {
    switch (status) {
        case 200: return "OK";
        case 204: return "No Content";
        case 206: return "Partial Content";
        case 400: return "Bad Request";
        case 403: return "Forbidden";
        case 404: return "Not Found";
        case 409: return "Conflict";
        case 413: return "Payload Too Large";
        case 416: return "Range Not Satisfiable";
        case 500: return "Internal Server Error";
        case 503: return "Service Unavailable";
        case 504: return "Gateway Timeout";
        default: return "OK";
    }
}

bool sendHeaders(std::uintptr_t client, int status, std::string_view content_type,
                 std::size_t content_length,
                 const std::vector<std::pair<std::string, std::string>>& extra = {}) {
    std::string head = std::format("HTTP/1.1 {} {}\r\n", status, statusText(status));
    head += std::format("Content-Type: {}\r\n", content_type);
    head += std::format("Content-Length: {}\r\n", content_length);
    head += "Connection: close\r\n";
    for (const auto& [name, value] : extra) {
        head += std::format("{}: {}\r\n", name, value);
    }
    head += "\r\n";
    return sendAll(client, head);
}

bool sendJson(std::uintptr_t client, std::string_view body, int status = 200) {
    return sendHeaders(client, status, "application/json; charset=utf-8", body.size(),
                       {{"Cache-Control", "no-store"}}) &&
           sendAll(client, body);
}

bool sendError(std::uintptr_t client, int status, std::string_view message) {
    const std::string body =
        rtx::json::dumpJson(rtx::json::Json{{"ok", false}, {"error", std::string(message)}})
            .value_or("{\"ok\":false,\"error\":\"internal\"}");
    return sendJson(client, body, status);
}

std::string headerValue(const std::vector<std::pair<std::string, std::string>>& headers,
                        std::string_view name) {
    for (const auto& [key, value] : headers) {
        if (key == name) return value;
    }
    return {};
}

bool loopbackHostName(std::string_view host) {
    host = rtx::str::trimAscii(host);
    if (host.empty()) return false;
    std::string_view name = host;
    if (name.front() == '[') {
        const std::size_t close = name.find(']');
        if (close == std::string_view::npos) return false;
        name = name.substr(1, close - 1);
    } else if (const std::size_t colon = name.rfind(':'); colon != std::string_view::npos) {
        name = name.substr(0, colon);
    }
    const std::string lower = rtx::str::toLowerAscii(name);
    return lower == "127.0.0.1" || lower == "localhost" || lower == "::1";
}

bool loopbackOrigin(std::string_view origin) {
    origin = rtx::str::trimAscii(origin);
    const std::size_t scheme_end = origin.find("://");
    if (scheme_end == std::string_view::npos) return false;
    const std::string scheme = rtx::str::toLowerAscii(origin.substr(0, scheme_end));
    if (scheme != "http" && scheme != "https") return false;
    std::string_view authority = origin.substr(scheme_end + 3);
    if (const std::size_t slash = authority.find('/'); slash != std::string_view::npos) {
        authority = authority.substr(0, slash);
    }
    return loopbackHostName(authority);
}

// DNS-rebinding and cross-site guards: the service only speaks to loopback
// clients (Host) and only accepts state-changing requests from its own UI
// (Origin / Sec-Fetch-Site when the browser sends them).
bool requestTrusted(std::string_view method,
                    const std::vector<std::pair<std::string, std::string>>& headers) {
    const std::string host = headerValue(headers, "host");
    if (!host.empty() && !loopbackHostName(host)) return false;
    if (method != "PUT" && method != "POST") return true;
    const std::string origin = headerValue(headers, "origin");
    if (!origin.empty() && !loopbackOrigin(origin)) return false;
    const std::string fetch_site = rtx::str::toLowerAscii(headerValue(headers, "sec-fetch-site"));
    if (!fetch_site.empty() && fetch_site != "same-origin" && fetch_site != "none") return false;
    return true;
}

// Returns 0 on success, otherwise the HTTP status to report.
int readRequest(std::uintptr_t client, std::string& method, std::string& target,
                std::vector<std::pair<std::string, std::string>>& headers, std::string& body) {
    std::string buffer;
    std::array<char, 8192> chunk{};
    std::size_t header_end = std::string::npos;
    while (header_end == std::string::npos) {
        if (buffer.size() > 64u * 1024u) return 400;
        const int received = rtx::sys::wsRecv(client, chunk.data(), static_cast<int>(chunk.size()), 0);
        if (received <= 0) return 400;
        buffer.append(chunk.data(), static_cast<std::size_t>(received));
        header_end = buffer.find("\r\n\r\n");
    }
    const std::string_view head(buffer.data(), header_end);
    const std::size_t first_eol = head.find("\r\n");
    const std::string_view request_line = head.substr(0, first_eol);
    const std::size_t sp1 = request_line.find(' ');
    const std::size_t sp2 = request_line.rfind(' ');
    if (sp1 == std::string_view::npos || sp2 == std::string_view::npos || sp2 <= sp1) return 400;
    method = std::string(request_line.substr(0, sp1));
    target = std::string(request_line.substr(sp1 + 1, sp2 - sp1 - 1));

    std::size_t cursor = (first_eol == std::string_view::npos) ? head.size() : first_eol + 2;
    while (cursor < head.size()) {
        const std::size_t eol = head.find("\r\n", cursor);
        const std::string_view line =
            head.substr(cursor, (eol == std::string_view::npos ? head.size() : eol) - cursor);
        const std::size_t colon = line.find(':');
        if (colon != std::string_view::npos) {
            std::string name = rtx::str::toLowerAscii(rtx::str::trimAscii(line.substr(0, colon)));
            std::string value(rtx::str::trimAscii(line.substr(colon + 1)));
            headers.emplace_back(std::move(name), std::move(value));
        }
        if (eol == std::string_view::npos) break;
        cursor = eol + 2;
    }

    const std::string content_length_text = headerValue(headers, "content-length");
    const std::size_t content_length =
        content_length_text.empty()
            ? 0
            : static_cast<std::size_t>(std::strtoull(content_length_text.c_str(), nullptr, 10));
    if (content_length > kMaxBody) return 413;
    const std::size_t body_start = header_end + 4;
    while (buffer.size() < body_start + content_length) {
        const int received = rtx::sys::wsRecv(client, chunk.data(), static_cast<int>(chunk.size()), 0);
        if (received <= 0) return 400;
        buffer.append(chunk.data(), static_cast<std::size_t>(received));
    }
    body = buffer.substr(body_start, content_length);
    return 0;
}

int hexDigit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

std::string urlDecode(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '+') {
            out.push_back(' ');
            continue;
        }
        if (text[i] == '%' && i + 2 < text.size()) {
            const int hi = hexDigit(text[i + 1]);
            const int lo = hexDigit(text[i + 2]);
            if (hi >= 0 && lo >= 0) {
                out.push_back(static_cast<char>(hi * 16 + lo));
                i += 2;
                continue;
            }
        }
        out.push_back(text[i]);
    }
    return out;
}

std::string queryValue(std::string_view target, std::string_view key) {
    const std::size_t question = target.find('?');
    if (question == std::string_view::npos) return {};
    std::string_view query = target.substr(question + 1);
    while (!query.empty()) {
        const std::size_t amp = query.find('&');
        const std::string_view part = query.substr(0, amp);
        const std::size_t equals = part.find('=');
        const std::string_view name = part.substr(0, equals);
        if (name == key) {
            return equals == std::string_view::npos ? std::string() : urlDecode(part.substr(equals + 1));
        }
        if (amp == std::string_view::npos) break;
        query.remove_prefix(amp + 1);
    }
    return {};
}

std::string routeOf(std::string_view target) {
    return std::string(target.substr(0, target.find('?')));
}

int httpStatusFor(ErrorCode code) {
    switch (code) {
        case ErrorCode::InvalidArgument: return 400;
        case ErrorCode::NotFound: return 404;
        case ErrorCode::Unsupported: return 400;
        case ErrorCode::Timeout: return 504;
        default: return 500;
    }
}

// ---------------------------------------------------------------------------
// Static assets (embedded at build time).
// ---------------------------------------------------------------------------

std::pair<std::string_view, std::string_view> staticAsset(std::string_view route) {
    if (route == "/" || route == "/index.html") {
        return {webui_assets::kIndexHtml, "text/html; charset=utf-8"};
    }
    if (route == "/app.js") return {webui_assets::kAppJs, "text/javascript; charset=utf-8"};
    if (route == "/app.css") return {webui_assets::kAppCss, "text/css; charset=utf-8"};
    return {};
}

// ---------------------------------------------------------------------------
// Filesystem browsing and media streaming (read-only).
// ---------------------------------------------------------------------------

bool pathWithin(const std::filesystem::path& child, const std::filesystem::path& root) {
    auto child_it = child.begin();
    for (auto root_it = root.begin(); root_it != root.end(); ++root_it, ++child_it) {
        if (child_it == child.end()) return false;
        std::wstring lhs = child_it->wstring();
        std::wstring rhs = root_it->wstring();
        const auto lower = [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); };
        std::transform(lhs.begin(), lhs.end(), lhs.begin(), lower);
        std::transform(rhs.begin(), rhs.end(), rhs.begin(), lower);
        if (lhs != rhs) return false;
    }
    return true;
}

// In-process media allowlist: only paths a real user/engine action in this
// process opened (player start, job enqueue/restore, explicit UI selection) are
// streamable. The browser-writable state document is not an authority.
std::filesystem::path canonicalMediaPath(const std::filesystem::path& path) {
    std::error_code ec;
    auto canonical = std::filesystem::weakly_canonical(path, ec);
    return ec ? path.lexically_normal() : canonical;
}

void allowMedia(MediaAllowlist& media, const std::filesystem::path& path) {
    if (path.empty()) return;
    const std::filesystem::path canonical = canonicalMediaPath(path);
    std::lock_guard<std::mutex> lock(mediaMutex(media));
    auto& allowed = mediaPaths(media);
    if (std::find(allowed.begin(), allowed.end(), canonical) != allowed.end()) {
        return;
    }
    allowed.push_back(canonical);
    if (allowed.size() > 256) allowed.erase(allowed.begin());
}

bool mediaAllowed(MediaAllowlist& media, const std::filesystem::path& canonical) {
    std::lock_guard<std::mutex> lock(mediaMutex(media));
    const auto& allowed = mediaPaths(media);
    return std::find(allowed.begin(), allowed.end(), canonical) != allowed.end();
}

std::optional<std::pair<std::uint64_t, std::uint64_t>> parseByteRange(std::string_view header,
                                                                     std::uint64_t size) {
    if (size == 0 || !header.starts_with("bytes=")) return std::nullopt;
    std::string_view spec = header.substr(6);
    const std::size_t comma = spec.find(',');
    if (comma != std::string_view::npos) spec = spec.substr(0, comma);
    spec = rtx::str::trimAscii(spec);
    const std::size_t dash = spec.find('-');
    if (dash == std::string_view::npos) return std::nullopt;
    const std::string_view first = spec.substr(0, dash);
    const std::string_view last = spec.substr(dash + 1);
    std::uint64_t start = 0;
    std::uint64_t end = 0;
    if (!first.empty()) {
        const auto parsed = rtx::str::parseInt<std::uint64_t>(first);
        if (!parsed) return std::nullopt;
        start = *parsed;
        if (!last.empty()) {
            const auto parsed_end = rtx::str::parseInt<std::uint64_t>(last);
            if (!parsed_end) return std::nullopt;
            end = *parsed_end;
        } else {
            end = size - 1;
        }
    } else {
        if (last.empty()) return std::nullopt;
        const auto suffix = rtx::str::parseInt<std::uint64_t>(last);
        if (!suffix) return std::nullopt;
        start = size > *suffix ? size - *suffix : 0;
        end = size - 1;
    }
    if (start >= size || end < start) return std::nullopt;
    return std::pair{start, std::min(end, size - 1)};
}

std::string mediaType(std::string_view path_text) {
    const std::string ext =
        rtx::str::toLowerAscii(rtx::str::pathToUtf8(std::filesystem::path(path_text).extension()));
    if (ext == ".mp4" || ext == ".m4v") return "video/mp4";
    if (ext == ".mov") return "video/quicktime";
    if (ext == ".mkv") return "video/x-matroska";
    if (ext == ".webm") return "video/webm";
    if (ext == ".avi") return "video/x-msvideo";
    return "application/octet-stream";
}

// End of the last complete top-level box of a file that is still being written (the live fMP4).
// The player muxer appends fragments continuously; serving up to the current file size would hand
// the browser half-written fragments and it decodes them into corrupted blocks. Scans from the
// last known boundary and caches it, so the cost per request is one fragment.
std::uint64_t completeBoxBoundary(const std::filesystem::path& path, std::uint64_t size) {
    std::uint64_t offset = 0;
    std::uint64_t boundary = 0;
    std::ifstream in(path, std::ios::binary);
    if (!in) return 0;
    while (offset + 8 <= size) {
        in.seekg(static_cast<std::streamoff>(offset));
        std::array<std::uint8_t, 16> head{};
        in.read(reinterpret_cast<char*>(head.data()), 8);
        if (in.gcount() != 8) break;
        std::uint64_t box_size = (static_cast<std::uint64_t>(head[0]) << 24) |
                                 (static_cast<std::uint64_t>(head[1]) << 16) |
                                 (static_cast<std::uint64_t>(head[2]) << 8) | head[3];
        const std::string_view type(reinterpret_cast<const char*>(head.data()) + 4, 4);
        if (box_size == 1) {
            in.read(reinterpret_cast<char*>(head.data()), 8);
            if (in.gcount() != 8) break;
            box_size = 0;
            for (int i = 0; i < 8; ++i) box_size = (box_size << 8) | head[i];
        } else if (box_size == 0) {
            break;  // extends to end of file: never complete while the file grows
        }
        if (box_size < 8 || offset + box_size > size) break;
        offset += box_size;
        // A fragment is moof + mdat: only an mdat end is a safe cut (a moof without its mdat
        // would leave the browser waiting). Before any mdat, the header (ftyp + moov) is safe.
        if (type == "mdat" || (type == "moov" && boundary == 0)) boundary = offset;
    }
    return boundary;
}

void serveMedia(WebUiServer& server, std::uintptr_t client, std::string_view raw_path,
                const std::vector<std::pair<std::string, std::string>>& headers) {
    std::error_code ec;
    const std::filesystem::path resolved = canonicalMediaPath(rtx::str::utf8ToPath(raw_path));
    const std::filesystem::path player_output =
        canonicalMediaPath(playerOutputPath(stateOf(server)));
    // The player's own output under %TEMP%, plus paths registered by a real
    // action in this process (see allowMedia).
    const bool allowed = resolved == player_output || mediaAllowed(mediaOf(server), resolved);
    if (!allowed) {
        sendError(client, 403, "media outside the allowed roots: " + std::string(raw_path));
        return;
    }
    if (!std::filesystem::is_regular_file(resolved, ec)) {
        sendError(client, 404, "media not found: " + std::string(raw_path));
        return;
    }
    std::uint64_t size = static_cast<std::uint64_t>(std::filesystem::file_size(resolved, ec));
    if (ec) {
        sendError(client, 500, "media size unavailable: " + std::string(raw_path));
        return;
    }
    if (resolved == player_output && playerRunning(playerOf(server)).load()) {
        // Live fragmented MP4: expose only complete fragments (see completeBoxBoundary).
        size = completeBoxBoundary(resolved, size);
    }
    if (size == 0) {
        const std::string head =
            "HTTP/1.1 416 Range Not Satisfiable\r\nContent-Range: bytes */0\r\n"
            "Content-Length: 0\r\nConnection: close\r\n\r\n";
        (void)sendAll(client, head);
        return;
    }
    std::uint64_t start = 0;
    std::uint64_t end = size == 0 ? 0 : size - 1;
    int status = 200;
    const std::string range_header = headerValue(headers, "range");
    std::string content_range;
    std::vector<std::pair<std::string, std::string>> extra{{"Accept-Ranges", "bytes"}};
    if (!range_header.empty()) {
        const auto window = parseByteRange(range_header, size);
        if (!window) {
            const std::string head =
                std::format("HTTP/1.1 416 Range Not Satisfiable\r\nContent-Range: bytes */{}\r\n"
                            "Content-Length: 0\r\nConnection: close\r\n\r\n",
                            size);
            (void)sendAll(client, head);
            return;
        }
        start = window->first;
        end = window->second;
        status = 206;
        content_range = std::format("bytes {}-{}/{}", start, end, size);
        extra.emplace_back("Content-Range", content_range);
    }
    const std::uint64_t length = size == 0 ? 0 : end - start + 1;
    if (!sendHeaders(client, status, mediaType(raw_path), static_cast<std::size_t>(length), extra)) {
        return;
    }
    std::ifstream source(resolved, std::ios::binary);
    if (!source) return;
    source.seekg(static_cast<std::streamoff>(start));
    std::array<char, kChunkBytes> buffer{};
    std::uint64_t remaining = length;
    while (remaining > 0) {
        const auto want = static_cast<std::streamsize>(std::min<std::uint64_t>(remaining, buffer.size()));
        source.read(buffer.data(), want);
        const auto got = static_cast<std::size_t>(source.gcount());
        if (got == 0) break;
        if (!sendAll(client, std::string_view(buffer.data(), got))) break;
        remaining -= static_cast<std::uint64_t>(got);
    }
}

Result<std::string> listDirectory(std::string_view raw) {
    rtx::json::Json entries = rtx::json::Json::array();
    const auto append = [&](std::string_view name, std::string_view path_text, bool is_dir,
                            std::optional<std::uint64_t> size) {
        entries.push_back(rtx::json::Json{
            {"name", std::string(name)},
            {"path", std::string(path_text)},
            {"type", is_dir ? "dir" : "file"},
            {"size", size ? rtx::json::Json(*size) : rtx::json::Json(nullptr)},
            {"mtime", nullptr}});
    };
    if (raw.empty() || raw == "roots") {
        for (int code = 'A'; code <= 'Z'; ++code) {
            const std::string root = std::format("{}:\\", static_cast<char>(code));
            std::error_code ec;
            if (std::filesystem::exists(rtx::str::utf8ToPath(root), ec)) {
                append(root, root, true, std::nullopt);
            }
        }
        return rtx::json::dumpJson(
                   rtx::json::Json{{"path", ""}, {"parent", nullptr}, {"entries", entries}})
            .value_or("");
    }
    std::filesystem::path target = rtx::str::utf8ToPath(raw);
    std::error_code ec;
    if (!std::filesystem::exists(target, ec)) {
        return err(ErrorCode::NotFound, "path not found: " + std::string(raw));
    }
    if (std::filesystem::is_regular_file(target, ec)) target = target.parent_path();
    std::vector<std::filesystem::directory_entry> children;
    std::filesystem::directory_iterator iterator(target, ec);
    if (ec) {
        return err(ErrorCode::InvalidArgument,
                   "cannot list " + rtx::str::pathToUtf8(target) + ": " + ec.message());
    }
    std::error_code step_ec;
    for (; iterator != std::filesystem::directory_iterator(); iterator.increment(step_ec)) {
        if (step_ec) break;
        children.push_back(*iterator);
    }
    std::sort(children.begin(), children.end(), [](const auto& a, const auto& b) {
        std::error_code ea;
        std::error_code eb;
        const bool a_dir = a.is_directory(ea);
        const bool b_dir = b.is_directory(eb);
        if (a_dir != b_dir) return a_dir;
        return rtx::str::toLowerAscii(rtx::str::pathToUtf8(a.path().filename())) <
               rtx::str::toLowerAscii(rtx::str::pathToUtf8(b.path().filename()));
    });
    std::size_t count = 0;
    for (const auto& child : children) {
        if (count >= kMaxDirectoryEntries) break;
        std::error_code dir_ec;
        const bool is_dir = child.is_directory(dir_ec);
        std::optional<std::uint64_t> size;
        if (!is_dir) {
            std::error_code size_ec;
            const auto file_size = child.file_size(size_ec);
            if (!size_ec) size = file_size;
        }
        append(rtx::str::pathToUtf8(child.path().filename()), rtx::str::pathToUtf8(child.path()),
               is_dir, size);
        ++count;
    }
    rtx::json::Json parent = nullptr;
    if (target.has_parent_path() && target.parent_path() != target) {
        parent = rtx::str::pathToUtf8(target.parent_path());
    }
    return rtx::json::dumpJson(rtx::json::Json{{"path", rtx::str::pathToUtf8(target)},
                                              {"parent", parent},
                                              {"entries", entries}})
        .value_or("");
}

// ---------------------------------------------------------------------------
// Job queue: EncoderJobQueue is the executor; state.queue is its projection.
// ---------------------------------------------------------------------------

rtx::json::Json queueEntryJson(const EncoderJob& job) {
    const auto& [id, name, inputs, explicit_output, output_dir, profile, status, file_index,
                 file_pct, total_pct, fps, elapsed, error, reports] = job;
    (void)output_dir;
    (void)elapsed;
    (void)reports;
    rtx::json::Json input_list = rtx::json::Json::array();
    for (const auto& input : inputs) input_list.push_back(rtx::str::pathToUtf8(input));
    const std::string first = inputs.empty() ? std::string() : rtx::str::pathToUtf8(inputs.front());
    const std::string output = !explicit_output.empty()
                                   ? rtx::str::pathToUtf8(explicit_output)
                                   : rtx::deriveOutputPath(first, profile.codec);
    const rtx::json::Json profile_doc =
        rtx::json::parseJson(profileToJson(profile)).value_or(rtx::json::Json::object());
    return rtx::json::Json{
        {"id", std::format("{}", id)},
        {"name", name},
        {"inputs", input_list},
        {"input", first},
        {"output", output},
        {"presetName", "当前配置"},
        {"codec", profile.codec},
        {"rateControl", profile.rate_control},
        {"qp", profile.qp},
        {"resolution", profile.resolution},
        {"fpsMode", profile.fps_mode},
        {"pipelineOrder", profile.pipeline_order},
        {"peakNits", profile.peak_nits},
        {"status", jobStatusName(status)},
        {"fileCount", std::max<std::size_t>(1, inputs.size())},
        {"currentFileIndex", file_index},
        {"currentFilePct", finiteOrZero(file_pct)},
        {"totalJobPct", finiteOrZero(total_pct)},
        {"pct", finiteOrZero(total_pct)},
        {"fps", finiteOrZero(fps)},
        {"error", error.empty() ? rtx::json::Json(nullptr) : rtx::json::Json(error)},
        {"profile", profile_doc}};
}

void syncQueueFromEngine(WebUiServer& server) {
    auto& queue = jobQueue(jobsOf(server));
    const std::vector<EncoderJob> jobs = queue->snapshotJobs();
    rtx::json::Json array = rtx::json::Json::array();
    for (const auto& job : jobs) array.push_back(queueEntryJson(job));
    stateMutate(loggerOf(server), stateOf(server),
                [&array](rtx::json::Json& candidate) { candidate["queue"] = array; });
    publishEvent(busOf(server),
                 rtx::json::Json{{"type", "state-file"},
                                 {"state", sectionsJson(stateSnapshot(stateOf(server)))}});
}

void applyJobEvent(WebUiServer& server, const JobQueueEvent& event) {
    const JobQueueEventKind kind = std::get<0>(event);
    const EncoderJob& job = std::get<2>(event);
    const auto& id = std::get<0>(job);
    const auto& status = std::get<6>(job);
    const auto& total_pct = std::get<9>(job);
    const auto& fps = std::get<10>(job);
    const auto& error = std::get<12>(job);
    const auto& reports = std::get<13>(job);

    switch (kind) {
        case JobQueueEventKind::JobStarted: {
            const rtx::json::Json started{
                {"status", "running"},
                {"startedAt", timestamp()},
                {"endedAt", nullptr},
                {"exitCode", nullptr},
                {"error", nullptr},
                {"progress",
                 rtx::json::Json{{"pct", 0.0}, {"frames", 0}, {"total", 0}, {"fps", 0.0}}},
                {"report", nullptr},
                {"logTail", rtx::json::Json::array()}};
            house(server, [&](rtx::json::Json& runtime) { runtime["job"] = started; }, true, true);
            break;
        }
        case JobQueueEventKind::JobProgress: {
            house(server, [&](rtx::json::Json& runtime) {
                rtx::json::Json& job_doc = runtime["job"];
                if (!job_doc.is_object()) job_doc = job0Json();
                job_doc["progress"] = rtx::json::Json{{"pct", finiteOrZero(total_pct)},
                                                     {"frames", 0},
                                                     {"total", 0},
                                                     {"fps", finiteOrZero(fps)}};
            });
            break;
        }
        case JobQueueEventKind::JobFinished: {
            const std::string status_name(jobStatusName(status));
            int exit_code = 1;
            if (status == JobStatus::Completed) exit_code = 0;
            if (status == JobStatus::Cancelled) exit_code = 130;
            rtx::json::Json report = nullptr;
            if (!reports.empty()) {
                const auto parsed = rtx::json::parseJson(reports.back().toJson());
                report = parsed ? *parsed : rtx::json::Json(nullptr);
            }
            const rtx::json::Json log_entry{{"t", clockStamp()},
                                            {"src", "INFO"},
                                            {"text", std::format("job {} {}", id, status_name)}};
            house(
                server,
                [&](rtx::json::Json& runtime) {
                    rtx::json::Json& job_doc = runtime["job"];
                    if (!job_doc.is_object()) job_doc = job0Json();
                    job_doc["status"] = status_name;
                    job_doc["exitCode"] = exit_code;
                    job_doc["error"] =
                        error.empty() ? rtx::json::Json(nullptr) : rtx::json::Json(error);
                    job_doc["report"] = report;
                    job_doc["endedAt"] = timestamp();
                    if (status == JobStatus::Completed) {
                        if (!job_doc.contains("progress") || !job_doc["progress"].is_object()) {
                            job_doc["progress"] = rtx::json::Json::object();
                        }
                        job_doc["progress"]["pct"] = 100.0;
                    }
                    if (!job_doc.contains("logTail") || !job_doc["logTail"].is_array()) {
                        job_doc["logTail"] = rtx::json::Json::array();
                    }
                    job_doc["logTail"].push_back(log_entry);
                    trimArray(job_doc["logTail"], kMaxLogTail);
                },
                true, true);
            break;
        }
        default:
            break;
    }
    syncQueueFromEngine(server);
}

std::optional<std::uint64_t> parseJobId(std::string_view text) {
    const auto parsed = rtx::str::parseInt<std::uint64_t>(text);
    if (!parsed) return std::nullopt;
    return *parsed;
}

Result<std::vector<std::filesystem::path>> parseInputs(const rtx::json::Json& raw_array) {
    if (!raw_array.is_array()) return err(ErrorCode::InvalidArgument, "inputs must be an array");
    std::vector<std::filesystem::path> inputs;
    for (const auto& item : raw_array) {
        if (!item.is_string()) return err(ErrorCode::InvalidArgument, "inputs must hold strings");
        const std::string_view trimmed = rtx::str::trimAscii(item.get_ref<const std::string&>());
        if (!trimmed.empty()) inputs.push_back(rtx::str::utf8ToPath(trimmed));
    }
    return inputs;
}

Result<TranscodeProfile> profileFromMembers(StateDocument& state, const rtx::json::Json& members,
                                            LanguageState& language) {
    if (const rtx::json::Json* raw_profile = jsonMember(members, "profile")) {
        if (!raw_profile->is_object()) {
            return err(ErrorCode::InvalidArgument, "profile must be an object");
        }
        return parseProfileFromJson(rtx::json::dumpJson(*raw_profile).value_or("{}"), language);
    }
    return parseProfileFromJson(rtx::json::dumpJson(stateSnapshot(state)).value_or("{}"), language);
}

Result<rtx::json::Json> jobAction(WebUiServer& server, std::string_view body) {
    const auto parsed = rtx::json::parseJson(body);
    if (!parsed || !parsed->is_object()) {
        return err(ErrorCode::InvalidArgument, "job payload must be a JSON object");
    }
    const rtx::json::Json& members = *parsed;
    std::string action = "start";
    if (const rtx::json::Json* action_value = jsonMember(members, "action")) {
        if (!action_value->is_string()) {
            return err(ErrorCode::InvalidArgument, "action must be a string");
        }
        action = action_value->get<std::string>();
    }
    const auto job_id_text = [&]() -> Result<std::string> {
        if (const rtx::json::Json* value = jsonMember(members, "jobId")) {
            if (!value->is_string()) {
                return err(ErrorCode::InvalidArgument, "jobId must be a string");
            }
            return value->get<std::string>();
        }
        return std::string();
    };
    std::lock_guard<std::mutex> control(jobControlMutex(jobsOf(server)));
    auto& queue = jobQueue(jobsOf(server));
    auto& media = mediaOf(server);

    if (action == "enqueue" || action == "update") {
        std::vector<std::filesystem::path> inputs;
        if (const rtx::json::Json* raw = jsonMember(members, "inputs")) {
            if (!raw->is_array()) return err(ErrorCode::InvalidArgument, "inputs must be an array");
            auto parsed_inputs = parseInputs(*raw);
            if (!parsed_inputs) return err(ErrorCode::InvalidArgument, parsed_inputs.error().message);
            inputs = std::move(*parsed_inputs);
        }

        if (action == "enqueue") {
            auto profile_result = profileFromMembers(stateOf(server), members, languageOf(server));
            if (!profile_result) return std::unexpected(profile_result.error());
            TranscodeProfile profile = std::move(*profile_result);
            if (inputs.empty() && !profile.input.empty()) {
                inputs.push_back(rtx::str::utf8ToPath(profile.input));
            }
            if (inputs.empty()) {
                return err(ErrorCode::InvalidArgument,
                           "enqueue requires at least one non-empty input file");
            }
            profile.input = rtx::str::pathToUtf8(inputs.front());
            const bool explicit_output =
                inputs.size() == 1 && !profile.output.empty() && profile.output != profile.input;
            if (explicit_output) {
                profile.auto_output = false;
            } else {
                profile.output = deriveOutputPath(profile.input, profile.codec);
                profile.auto_output = true;
            }
            auto valid = validateAndNormalizeProfile(profile, true);
            if (!valid) return err(ErrorCode::InvalidArgument, valid.error().toString());
            std::filesystem::path output_dir;
            if (!profile.output.empty()) {
                output_dir = rtx::str::utf8ToPath(profile.output).parent_path();
            }
            auto id = queue->enqueueJob(inputs, profile, output_dir);
            if (!id) return std::unexpected(id.error());
            for (const auto& input : inputs) allowMedia(media, input);
            syncQueueFromEngine(server);
            return rtx::json::Json{
                {"ok", true}, {"enqueued", true}, {"jobId", std::format("{}", *id)}};
        }

        const auto job_id = job_id_text();
        if (!job_id) return std::unexpected(job_id.error());
        const auto id = parseJobId(*job_id);
        if (!id) return err(ErrorCode::InvalidArgument, "jobId is required for update");
        const auto existing = queue->findJob(*id);
        if (!existing) return err(ErrorCode::NotFound, std::format("job not found: {}", *id));
        TranscodeProfile profile = std::get<TranscodeProfile>(*existing);
        if (jsonMember(members, "profile") != nullptr) {
            auto profile_result = profileFromMembers(stateOf(server), members, languageOf(server));
            if (!profile_result) return std::unexpected(profile_result.error());
            profile = std::move(*profile_result);
        }
        std::optional<std::vector<std::filesystem::path>> new_inputs;
        if (!inputs.empty()) {
            profile.input = rtx::str::pathToUtf8(inputs.front());
            new_inputs = std::move(inputs);
        }
        auto valid = validateAndNormalizeProfile(profile, true);
        if (!valid) return err(ErrorCode::InvalidArgument, valid.error().toString());
        if (new_inputs) {
            for (const auto& input : *new_inputs) allowMedia(media, input);
        }
        auto updated = queue->updatePendingJob(*id, profile, new_inputs);
        if (!updated) return std::unexpected(updated.error());
        syncQueueFromEngine(server);
        return rtx::json::Json{{"ok", true}, {"updated", true}, {"jobId", std::format("{}", *id)}};
    }

    if (action == "remove" || action == "move" || action == "retry") {
        const auto job_id = job_id_text();
        if (!job_id) return std::unexpected(job_id.error());
        const auto id = parseJobId(*job_id);
        if (action == "remove") {
            if (!id) return err(ErrorCode::InvalidArgument, "jobId is required for remove");
            auto removed = queue->removeJob(*id);
            if (!removed) return std::unexpected(removed.error());
            syncQueueFromEngine(server);
            return rtx::json::Json{
                {"ok", true}, {"removed", true}, {"jobId", std::format("{}", *id)}};
        }
        if (action == "move") {
            if (!id) return err(ErrorCode::InvalidArgument, "jobId is required for move");
            int delta = 0;
            if (const rtx::json::Json* value = jsonMember(members, "delta")) {
                if (!value->is_number_integer()) {
                    return err(ErrorCode::InvalidArgument, "delta must be an integer");
                }
                delta = value->get<int>();
            }
            auto moved = queue->moveJob(*id, delta);
            if (!moved) return std::unexpected(moved.error());
            syncQueueFromEngine(server);
            return rtx::json::Json{
                {"ok", true}, {"moved", true}, {"jobId", std::format("{}", *id)}};
        }
        std::size_t retried = 0;
        if (id) {
            auto result = queue->retryJob(*id);
            if (!result) return std::unexpected(result.error());
            retried = 1;
        } else {
            for (const auto& queued : queue->snapshotJobs()) {
                const JobStatus queued_status = encoderJobStatus(queued);
                if (queued_status != JobStatus::Failed && queued_status != JobStatus::Cancelled) {
                    continue;
                }
                auto result = queue->retryJob(encoderJobId(queued));
                if (result) ++retried;
            }
        }
        syncQueueFromEngine(server);
        return rtx::json::Json{{"ok", true}, {"retried", retried}};
    }

    if (action == "clear") {
        bool completed_only = true;
        if (const rtx::json::Json* value = jsonMember(members, "completedOnly")) {
            if (!value->is_boolean()) {
                return err(ErrorCode::InvalidArgument, "completedOnly must be a boolean");
            }
            completed_only = value->get<bool>();
        }
        queue->clearNonRunningJobs(completed_only);
        syncQueueFromEngine(server);
        return rtx::json::Json{{"ok", true}, {"cleared", true}};
    }

    if (action == "skip") {
        queue->skipCurrentJob();
        return rtx::json::Json{{"ok", true}, {"skipped", true}};
    }

    if (action == "stop" || action == "cancel") {
        queue->stopQueue(true);
        syncQueueFromEngine(server);
        return rtx::json::Json{{"ok", true}, {"cancelled", true}, {"stopped", true}};
    }

    if (action == "start") {
        if (queue->isWorkerRunning()) {
            return err(ErrorCode::State, "a job is already running");
        }
        const std::vector<EncoderJob> queued = queue->snapshotJobs();
        const bool has_pending =
            std::any_of(queued.begin(), queued.end(), [](const EncoderJob& entry) {
                return encoderJobStatus(entry) == JobStatus::Pending;
            });
        if (!has_pending) {
            auto profile_result = profileFromMembers(stateOf(server), members, languageOf(server));
            if (!profile_result) return std::unexpected(profile_result.error());
            TranscodeProfile profile = std::move(*profile_result);
            if (profile.input.empty()) {
                return err(ErrorCode::InvalidArgument, "profile.input is empty");
            }
            if (profile.output.empty()) {
                profile.output = deriveOutputPath(profile.input, profile.codec);
                profile.auto_output = true;
            }
            auto valid = validateAndNormalizeProfile(profile, true);
            if (!valid) return err(ErrorCode::InvalidArgument, valid.error().toString());
            allowMedia(media, rtx::str::utf8ToPath(profile.input));
            std::filesystem::path output_dir;
            if (!profile.output.empty()) {
                output_dir = rtx::str::utf8ToPath(profile.output).parent_path();
            }
            auto id = queue->enqueueJob({rtx::str::utf8ToPath(profile.input)}, profile, output_dir);
            if (!id) return std::unexpected(id.error());
        }
        queue->startWorker();
        syncQueueFromEngine(server);
        return rtx::json::Json{{"ok", true}, {"started", true}};
    }

    return err(ErrorCode::InvalidArgument,
               "action must be one of: enqueue, update, remove, move, skip, retry, clear, start, stop, cancel");
}

// ---------------------------------------------------------------------------
// In-process player: PlaybackPipeline + MediaPlaybackSession in a jthread.
// ---------------------------------------------------------------------------

constexpr const char* kPlayerOutputName = "cinertx_player_out.mp4";

std::filesystem::path playerOutputPath(StateDocument& state) {
    return tempDirectory(state) / kPlayerOutputName;
}

void removePlayerOutput(StateDocument& state) {
    const std::filesystem::path path = playerOutputPath(state);
    std::error_code ec;
    std::filesystem::remove(path, ec);
    if (!ec) return;
    // Windows denies delete while a browser range response still holds the file open;
    // truncating gives the engine a clean start and leaves no stale bytes to serve.
    std::ofstream truncated(path, std::ios::binary | std::ios::trunc);
}

rtx::json::Json playerStatusJson(WebUiServer& server) {
    auto& player = playerOf(server);
    std::lock_guard<std::mutex> lock(playerMutex(player));
    const bool running = playerRunning(player).load();
    const bool has_exit = !running && playerHasExit(player);
    const std::filesystem::path output = playerOutputPath(stateOf(server));
    std::error_code ec;
    const bool playable = std::filesystem::is_regular_file(output, ec) &&
                          std::filesystem::file_size(output, ec) > 0 && !ec;
    return rtx::json::Json{
        {"running", running},
        {"exitCode", has_exit ? rtx::json::Json(playerExitCode(player)) : rtx::json::Json(nullptr)},
        {"error", playerError(player)},
        {"input", playerInput(player)},
        {"gears", playerGears(player)},
        {"output", playable ? rtx::str::pathToUtf8(output) : std::string()}};
}

void playerWorker(PlayerService& player, Logger& logger, std::filesystem::path media,
                  PlayerEnhancement gears, std::string output_path) {
    playerRunning(player).store(true);
    int exit_code = 0;
    std::string error;
    [&] {
        auto demuxer = makeFfmpegDemuxer();
        if (!demuxer) {
            exit_code = 1;
            error = "demuxer unavailable";
            return;
        }
        auto info = demuxer->open(media);
        if (!info) {
            exit_code = 1;
            error = "demuxer open failed: " + info.error().toString();
            return;
        }
        auto pipeline_result = PlaybackPipeline::create(logger, info.value(), {}, gears, /*headless=*/true);
        if (!pipeline_result) {
            exit_code = 1;
            error = "playback pipeline unavailable: " + pipeline_result.error().toString();
            return;
        }
        auto pipeline = std::move(pipeline_result.value());
        pipeline->setOutput(std::filesystem::path(output_path));
        PlaybackOptions options = defaultPlaybackOptions();
        if (info.value().frame_rate.valid() && info.value().frame_rate.num > 0) {
            std::get<0>(options) = info.value().frame_rate;
        }
        std::get<4>(options) = false;
        auto session =
            MediaPlaybackSession::create(logger, std::move(demuxer), info.value(), pipeline->sink(), options);
        if (!session) {
            exit_code = 1;
            error = "session create failed: " + session.error().toString();
            return;
        }
        pipeline->setHold([player_session = session.value().get()](bool on) {
            player_session->hold(on);
        });
        pipeline->setSessionId(session.value()->sessionId());
        const uint32_t factor = PlaybackPipeline::interpolationFactor(gears, info.value());
        if (factor > 1u) {
            session.value()->setFrameInterpolation(factor, pipeline->interpolator());
        }
        const auto played = session.value()->play();
        if (!played) {
            exit_code = 1;
            error = "play failed: " + played.error().toString();
        }
        while (exit_code == 0 && !playerStop(player).load()) {
            const Error session_error = session.value()->lastError();
            if (session_error.code != ErrorCode::Ok) {
                exit_code = 1;
                error = session_error.toString();
                break;
            }
            // EOF parks the state machine in Ended and a fatal error parks it in Failed; without
            // this the loop waits forever and closeOutput never finalizes the file.
            if (session.value()->state() == PlaybackState::Ended ||
                session.value()->state() == PlaybackState::Failed) {
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        session.value()->pause();
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        const Error final_error = session.value()->lastError();
        if (final_error.code != ErrorCode::Ok && exit_code == 0) {
            exit_code = 1;
            error = final_error.toString();
        }
        session.value().reset();
        const auto closed = pipeline->closeOutput();
        if (!closed && exit_code == 0) {
            exit_code = 1;
            error = closed.error().toString();
        }
    }();
    {
        std::lock_guard<std::mutex> lock(playerMutex(player));
        playerExitCode(player) = exit_code;
        playerHasExit(player) = true;
        playerError(player) = error;
        playerRunning(player).store(false);
    }
}

void stopPlayerLocked(PlayerService& player) {
    playerStop(player).store(true);
    std::jthread old = std::move(playerThread(player));
    // `old` joins at the end of this scope, outside the player state mutex.
}

void stopPlayer(PlayerService& player) {
    std::lock_guard<std::mutex> lock(playerControlMutex(player));
    stopPlayerLocked(player);
}

std::optional<int> intMemberOr(const rtx::json::Json& object, std::string_view key, int fallback) {
    const rtx::json::Json* value = jsonMember(object, key);
    if (value == nullptr) return fallback;
    if (!value->is_number_integer()) return std::nullopt;
    return value->get<int>();
}

Result<PlayerEnhancement> parsePlayerGears(const rtx::json::Json& requested_raw) {
    const auto schema_parsed = rtx::json::parseJson(exportPlayerSchemaJson());
    if (!schema_parsed || !schema_parsed->is_object()) {
        return err(ErrorCode::State, "player schema malformed");
    }
    const rtx::json::Json& schema = *schema_parsed;
    const rtx::json::Json* params = jsonMember(schema, "params");
    if (params == nullptr || !params->is_array()) {
        return err(ErrorCode::State, "player schema lacks params");
    }
    const rtx::json::Json* defaults_ptr = jsonMember(schema, "defaults");
    const rtx::json::Json defaults =
        defaults_ptr != nullptr ? *defaults_ptr : rtx::json::Json::object();

    rtx::json::Json requested = rtx::json::Json::object();
    if (!requested_raw.is_null()) {
        if (!requested_raw.is_object()) {
            return err(ErrorCode::InvalidArgument, "gears must be a JSON object");
        }
        requested = requested_raw;
    }

    std::vector<std::string> known;
    for (const auto& meta : *params) {
        if (!meta.is_object()) return err(ErrorCode::State, "player schema param malformed");
        const rtx::json::Json* key = jsonMember(meta, "key");
        if (key == nullptr || !key->is_string()) {
            return err(ErrorCode::State, "player schema param lacks key");
        }
        known.push_back(key->get<std::string>());
    }
    for (auto it = requested.begin(); it != requested.end(); ++it) {
        if (std::find(known.begin(), known.end(), it.key()) == known.end()) {
            return err(ErrorCode::InvalidArgument, "unknown player gears: " + it.key());
        }
    }
    for (const auto& meta : *params) {
        const rtx::json::Json* key_value = jsonMember(meta, "key");
        const rtx::json::Json* kind_value = jsonMember(meta, "type");
        if (key_value == nullptr || kind_value == nullptr || !key_value->is_string() ||
            !kind_value->is_string()) {
            return err(ErrorCode::State, "player schema param incomplete");
        }
        const std::string key = key_value->get<std::string>();
        const std::string kind = kind_value->get<std::string>();
        rtx::json::Json raw = nullptr;
        if (const rtx::json::Json* def = jsonMember(defaults, key)) raw = *def;
        if (const rtx::json::Json* found = jsonMember(requested, key)) raw = *found;
        if (kind == "enum") {
            if (!raw.is_string()) {
                return err(ErrorCode::InvalidArgument, key + " must be a string");
            }
            const std::string decoded = raw.get<std::string>();
            const rtx::json::Json* options = jsonMember(meta, "options");
            if (options == nullptr || !options->is_array()) {
                return err(ErrorCode::State, "player schema options malformed");
            }
            std::string allowed_list;
            bool allowed = false;
            for (const auto& option : *options) {
                if (!option.is_string()) continue;
                const std::string text = option.get<std::string>();
                if (!allowed_list.empty()) allowed_list += ", ";
                allowed_list += text;
                if (text == decoded) allowed = true;
            }
            if (!allowed) {
                return err(ErrorCode::InvalidArgument, key + " must be one of: " + allowed_list);
            }
        } else if (kind == "int") {
            const std::string raw_text = rtx::json::dumpJson(raw).value_or("null");
            const auto number = rtx::str::parseInt<int>(raw_text);
            if (!number) return err(ErrorCode::InvalidArgument, key + " must be an integer");
            const auto minimum = intMemberOr(meta, "min", 0);
            const auto maximum = intMemberOr(meta, "max", 0);
            if (!minimum || !maximum) return err(ErrorCode::State, "player schema range malformed");
            if (*number < *minimum || *number > *maximum) {
                return err(ErrorCode::InvalidArgument,
                           std::format("{} must be within {}..{}", key, *minimum, *maximum));
            }
        }
    }

    const auto value_for = [&](std::string_view key) -> std::string {
        if (const rtx::json::Json* found = jsonMember(requested, key)) {
            if (found->is_string()) return found->get<std::string>();
            return rtx::json::dumpJson(*found).value_or("");
        }
        if (const rtx::json::Json* def = jsonMember(defaults, key)) {
            if (def->is_string()) return def->get<std::string>();
        }
        return {};
    };
    PlayerEnhancement gears{};
    gears.vsr_scale = PlayerVsrScale::Off;
    gears.truehdr = false;
    gears.target_fps = 0;
    const std::string interp_token = value_for("interp");
    if (const auto interp = parsePlayerInterp(interp_token)) gears.interp = *interp;
    if (const auto factor = rtx::str::parseInt<int>(value_for("interpFactor"))) {
        gears.interp_factor = *factor;
    }
    gears.rife_engine = rtx::str::utf8ToPath(value_for("rifeEngine"));
    return gears;
}

Result<void> playerStart(WebUiServer& server, std::string_view body) {
    const auto parsed = rtx::json::parseJson(body);
    if (!parsed || !parsed->is_object()) {
        return err(ErrorCode::InvalidArgument, "player payload must be a JSON object");
    }
    const rtx::json::Json& members = *parsed;
    std::string input;
    if (const rtx::json::Json* value = jsonMember(members, "input")) {
        if (!value->is_string()) return err(ErrorCode::InvalidArgument, "input must be a string");
        input = value->get<std::string>();
    }
    if (input.empty() || !std::filesystem::is_regular_file(rtx::str::utf8ToPath(input))) {
        return err(ErrorCode::NotFound, "input not found: " + input);
    }
    allowMedia(mediaOf(server), rtx::str::utf8ToPath(input));
    rtx::json::Json gears_json = nullptr;
    if (const rtx::json::Json* raw_gears = jsonMember(members, "gears")) {
        gears_json = *raw_gears;
    }
    auto gears = parsePlayerGears(gears_json);
    if (!gears) return std::unexpected(gears.error());

    auto& player = playerOf(server);
    std::lock_guard<std::mutex> control(playerControlMutex(player));
    stopPlayerLocked(player);
    removePlayerOutput(stateOf(server));
    {
        std::lock_guard<std::mutex> lock(playerMutex(player));
        playerStop(player).store(false);
        playerExitCode(player) = 0;
        playerHasExit(player) = false;
        playerError(player).clear();
        playerInput(player) = input;
        playerGears(player) = rtx::json::Json{
            {"interp", playerInterpToken(gears->interp)},
            {"interpFactor", std::format("{}", gears->interp_factor)},
            {"rifeEngine", rtx::str::pathToUtf8(gears->rife_engine)}};
    }
    const std::filesystem::path media = rtx::str::utf8ToPath(input);
    const std::string output = rtx::str::pathToUtf8(playerOutputPath(stateOf(server)));
    Logger& logger = loggerOf(server);
    playerThread(player) =
        std::jthread([&player, &logger, media, gears = *gears, output] {
            playerWorker(player, logger, media, gears, output);
        });
    return {};
}

// ---------------------------------------------------------------------------
// Probe: the same document `--probe --json` prints, computed in-process.
// ---------------------------------------------------------------------------

void handleProbe(WebUiServer& server, std::uintptr_t client) {
    bool available = false;
    std::string detail;
    std::string probe_text;
    {
        const cli::ShimProbeResult probe = cli::probeShim();
        if (std::get<0>(probe) && std::get<4>(probe) == RTX_OK) {
            available = true;
            probe_text = cli::formatCombinedProbeJson(probe);
        } else {
            detail = std::format("--probe exit {}: {}", std::get<0>(probe) ? 5 : 4, std::get<2>(probe));
        }
    }
    rtx::json::Json result_json;
    if (available) {
        const auto probe_doc = rtx::json::parseJson(rtx::str::trimAscii(probe_text));
        result_json = rtx::json::Json{{"available", true},
                                      {"exitCode", 0},
                                      {"probe", probe_doc ? *probe_doc : rtx::json::Json(nullptr)}};
    } else {
        result_json = rtx::json::Json{{"available", false}, {"error", detail}};
    }
    house(server, [&](rtx::json::Json& runtime) { runtime["probe"] = result_json; }, true, true);
    sendJson(client, rtx::json::dumpJson(rtx::json::Json{{"ok", true}, {"result", result_json}})
                       .value_or("{}"));
}

// ---------------------------------------------------------------------------
// SSE.
// ---------------------------------------------------------------------------

bool sendSseEvent(std::uintptr_t client, std::string_view event) {
    return sendAll(client, "data: " + std::string(event) + "\n\n");
}

void serveEvents(WebUiServer& server, std::uintptr_t client) {
    auto& bus = busOf(server);
    auto queue = std::make_shared<std::deque<std::string>>();
    {
        std::lock_guard<std::mutex> lock(busMutex(bus));
        busClients(bus).push_back(queue);
    }
    const auto unregister = [&bus, &queue] {
        std::lock_guard<std::mutex> lock(busMutex(bus));
        std::erase(busClients(bus), queue);
    };
    const std::string head =
        "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream; charset=utf-8\r\n"
        "Cache-Control: no-store\r\nConnection: close\r\n\r\n";
    if (!sendAll(client, head)) {
        unregister();
        return;
    }
    const std::string hello =
        rtx::json::dumpJson(rtx::json::Json{{"type", "hello"},
                                            {"state", sectionsJson(stateSnapshot(stateOf(server)))},
                                            {"runtime", runtimeSnapshot(runtimeOf(server))}})
            .value_or("{}");
    if (!sendSseEvent(client, hello)) {
        unregister();
        return;
    }
    bool active = true;
    while (active && !shutdownFlag(server).load()) {
        std::deque<std::string> pending;
        {
            std::unique_lock<std::mutex> lock(busMutex(bus));
            busCondition(bus).wait_for(lock, std::chrono::milliseconds(250),
                                       [&] { return !queue->empty() || shutdownFlag(server).load(); });
            if (shutdownFlag(server).load()) break;
            pending.swap(*queue);
        }
        for (const auto& event : pending) {
            if (!sendSseEvent(client, event)) {
                active = false;
                break;
            }
        }
    }
    unregister();
}

// ---------------------------------------------------------------------------
// Connection handling.
// ---------------------------------------------------------------------------

void unregisterSocket(SocketSet& sockets, std::uintptr_t client) {
    std::lock_guard<std::mutex> lock(socketMutex(sockets));
    auto& clients = clientSockets(sockets);
    const auto found = std::find(clients.begin(), clients.end(), client);
    if (found != clients.end()) clients.erase(found);
}

void servePreview(WebUiServer& server, std::uintptr_t client) {
    const std::filesystem::path temp = tempDirectory(stateOf(server));
    const std::array<std::pair<std::string_view, std::string_view>, 2> candidates{{
        {"cinertx_latest_preview.jpg", "image/jpeg"},
        {"cinertx_latest_preview.bmp", "image/bmp"},
    }};
    for (const auto& [name, mime] : candidates) {
        const std::filesystem::path candidate = temp / name;
        std::error_code ec;
        if (!std::filesystem::is_regular_file(candidate, ec)) continue;
        const std::string data = readWholeFile(candidate);
        if (data.empty()) continue;
        if (sendHeaders(client, 200, mime, data.size(), {{"Cache-Control", "no-store"}})) {
            (void)sendAll(client, data);
        }
        return;
    }
    (void)sendHeaders(client, 204, "text/plain", 0, {{"Cache-Control", "no-store"}});
}

void handlePutState(WebUiServer& server, std::uintptr_t client, std::string_view body) {
    const auto parsed = rtx::json::parseJson(body);
    if (!parsed || !parsed->is_object()) {
        sendError(client, 400, "state payload must be a JSON object");
        return;
    }
    const rtx::json::Json& members = *parsed;
    for (auto it = members.begin(); it != members.end(); ++it) {
        if (it.key() == "queue" || it.key() == "runtime") {
            sendError(client, 400, "section '" + it.key() + "' is server-owned");
            return;
        }
    }
    constexpr std::array<std::string_view, 5> kOwned{"ui", "profile", "engine", "player", "nle"};
    for (const std::string_view section : kOwned) {
        const rtx::json::Json* member = jsonMember(members, section);
        if (member != nullptr && !jsonIsObject(*member)) {
            sendError(client, 400, std::format("section '{}' must be an object", section));
            return;
        }
    }
    const bool saved = stateMutate(loggerOf(server), stateOf(server), [&](rtx::json::Json& doc) {
        for (const std::string_view section : kOwned) {
            if (const rtx::json::Json* member = jsonMember(members, section)) {
                doc[std::string(section)] = *member;
            }
        }
    });
    if (!saved) {
        sendError(client, 500, "failed to persist state document");
        return;
    }
    sendJson(client, "{\"ok\":true}");
}

void handleJob(WebUiServer& server, std::uintptr_t client, std::string_view body) {
    auto result = jobAction(server, body);
    if (!result) {
        sendError(client, httpStatusFor(result.error().code), result.error().message);
        return;
    }
    sendJson(client, rtx::json::dumpJson(*result).value_or("{\"ok\":false}"));
}

void handlePlayerStart(WebUiServer& server, std::uintptr_t client, std::string_view body) {
    auto result = playerStart(server, body);
    if (!result) {
        sendError(client, httpStatusFor(result.error().code), result.error().message);
        return;
    }
    rtx::json::Json response = playerStatusJson(server);
    response["ok"] = true;
    sendJson(client, rtx::json::dumpJson(response).value_or("{\"ok\":false}"));
}

void handleAuthorizeMedia(WebUiServer& server, std::uintptr_t client, std::string_view body) {
    const auto parsed = rtx::json::parseJson(body);
    if (!parsed || !parsed->is_object()) {
        sendError(client, 400, "media payload must be a JSON object");
        return;
    }
    std::string raw;
    if (const rtx::json::Json* value = jsonMember(*parsed, "path")) {
        if (!value->is_string()) {
            sendError(client, 400, "path must be a string");
            return;
        }
        raw = value->get<std::string>();
    }
    std::error_code ec;
    const std::filesystem::path path = rtx::str::utf8ToPath(raw);
    if (raw.empty() || !std::filesystem::is_regular_file(path, ec)) {
        sendError(client, 404, "media not found: " + raw);
        return;
    }
    allowMedia(mediaOf(server), path);
    sendJson(client, "{\"ok\":true}");
}

void handleConnection(WebUiServer& server, std::uintptr_t client) {
    std::string method;
    std::string target;
    std::vector<std::pair<std::string, std::string>> headers;
    std::string body;
    const int request_status = readRequest(client, method, target, headers, body);
    if (request_status != 0) {
        sendError(client, request_status, "malformed request");
    } else if (!requestTrusted(method, headers)) {
        sendError(client, 403, "request is not from a loopback origin");
    } else {
        const std::string route = routeOf(target);
        if (method == "GET" && (route == "/" || route == "/index.html" || route == "/app.js" ||
                                route == "/app.css")) {
            const auto [asset, content_type] = staticAsset(route);
            if (sendHeaders(client, 200, content_type, asset.size())) {
                (void)sendAll(client, asset);
            }
        } else if (method == "GET" && route == "/state.json") {
            sendJson(client, rtx::json::dumpJson(stateSnapshot(stateOf(server))).value_or("{}"));
        } else if (method == "GET" && route == "/api/state") {
            rtx::json::Json doc = stateSnapshot(stateOf(server));
            doc["runtime"] = runtimeSnapshot(runtimeOf(server));
            sendJson(client, rtx::json::dumpJson(rtx::json::Json{{"ok", true}, {"state", doc}})
                               .value_or("{}"));
        } else if (method == "PUT" && route == "/api/state") {
            handlePutState(server, client, body);
        } else if (method == "GET" && route == "/api/schema") {
            const std::string schema = exportSchemaJson();
            sendJson(client, "{\"ok\":true," + schema.substr(schema.find('{') + 1));
        } else if (method == "GET" && route == "/api/events") {
            serveEvents(server, client);
        } else if (method == "GET" && route == "/api/fs") {
            auto listing = listDirectory(queryValue(target, "path"));
            if (!listing) {
                sendError(client, httpStatusFor(listing.error().code), listing.error().message);
            } else {
                sendJson(client, "{\"ok\":true," + listing->substr(1));
            }
        } else if (method == "GET" && route == "/api/media") {
            serveMedia(server, client, queryValue(target, "path"), headers);
        } else if (method == "POST" && route == "/api/media/authorize") {
            handleAuthorizeMedia(server, client, body);
        } else if (method == "GET" &&
                   route == "/api/v1/stream/latest_frame.jpg") {
            servePreview(server, client);
        } else if (method == "GET" && route == "/api/player/status") {
            rtx::json::Json response = playerStatusJson(server);
            response["ok"] = true;
            sendJson(client, rtx::json::dumpJson(response).value_or("{}"));
        } else if (method == "POST" && route == "/api/player/start") {
            handlePlayerStart(server, client, body);
        } else if (method == "POST" && route == "/api/player/stop") {
            stopPlayer(playerOf(server));
            removePlayerOutput(stateOf(server));
            rtx::json::Json response = playerStatusJson(server);
            response["ok"] = true;
            sendJson(client, rtx::json::dumpJson(response).value_or("{}"));
        } else if (method == "POST" && route == "/api/probe") {
            handleProbe(server, client);
        } else if (method == "POST" && route == "/api/job") {
            handleJob(server, client, body);
        } else {
            sendError(client, 404, "unknown route " + route);
        }
    }
    unregisterSocket(socketsOf(server), client);
    (void)rtx::sys::wsClosesocket(client);
}

bool validateWebSchema(std::string& problem) {
    const auto parsed = rtx::json::parseJson(exportSchemaJson());
    if (!parsed || !parsed->is_object()) {
        problem = "schema is not a JSON object";
        return false;
    }
    const rtx::json::Json& members = *parsed;
    const rtx::json::Json* params = jsonMember(members, "params");
    if (params == nullptr || !params->is_array() || params->empty()) {
        problem = "schema lacks params";
        return false;
    }
    if (jsonMember(members, "i18n") == nullptr) {
        problem = "schema lacks i18n";
        return false;
    }
    const rtx::json::Json* player = jsonMember(members, "player");
    if (player == nullptr) {
        problem = "schema lacks player params";
        return false;
    }
    if (!player->is_object()) {
        problem = "schema player is not an object";
        return false;
    }
    const rtx::json::Json* player_params = jsonMember(*player, "params");
    if (player_params == nullptr) {
        problem = "schema lacks player params";
        return false;
    }
    return true;
}

void seedRuntime(WebUiServer& server) {
    rtx::json::Json runtime = defaultRuntimeJson();
    const rtx::json::Json doc = stateSnapshot(stateOf(server));
    if (const rtx::json::Json* stored = jsonMember(doc, "runtime");
        stored != nullptr && stored->is_object()) {
        for (const std::string_view key : {"probe", "engine", "job"}) {
            const rtx::json::Json* patch = jsonMember(*stored, key);
            if (patch == nullptr) continue;
            const rtx::json::Json* base = jsonMember(runtime, key);
            if (base != nullptr && base->is_object() && patch->is_object()) {
                rtx::json::Json nested = *base;
                for (auto it = patch->begin(); it != patch->end(); ++it) {
                    nested[it.key()] = it.value();
                }
                runtime[std::string(key)] = nested;
            } else {
                runtime[std::string(key)] = *patch;
            }
        }
    }
    // A "running" job cannot survive a process restart: the queue is empty at
    // startup, and the UI disables its start button while the status says running.
    if (jsonStringOr(runtime["job"], "status") == "running") {
        runtime["job"] = job0Json();
    }
    {
        auto& runtime_state = runtimeOf(server);
        std::lock_guard<std::mutex> lock(runtimeMutex(runtime_state));
        runtimeDocument(runtime_state) = runtime;
    }
}

void seedEngineInfo(WebUiServer& server) {
    std::wstring buffer(MAX_PATH, L'\0');
    DWORD length = 0;
    for (;;) {
        length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length == 0 || length < buffer.size()) break;
        buffer.resize(buffer.size() * 2);
    }
    const std::string exe =
        length > 0 ? rtx::str::wideToUtf8(std::wstring_view(buffer.data(), length)) : std::string();
    const rtx::json::Json engine{{"found", true},
                                 {"resolved", exe},
                                 {"version", std::format("CineRTX {}", RTX_VERSION_STRING)}};
    house(server, [&](rtx::json::Json& runtime) { runtime["engine"] = engine; });
}

void restorePendingJobs(WebUiServer& server) {
    const rtx::json::Json doc = stateSnapshot(stateOf(server));
    const rtx::json::Json* queue = jsonMember(doc, "queue");
    if (queue == nullptr || !queue->is_array()) return;
    for (const auto& item : *queue) {
        if (jsonStringOr(item, "status") != "pending") continue;
        std::vector<std::filesystem::path> inputs;
        if (const rtx::json::Json* raw = jsonMember(item, "inputs")) {
            auto parsed = parseInputs(*raw);
            if (parsed) inputs = std::move(*parsed);
        }
        if (inputs.empty()) {
            const std::string single = jsonStringOr(item, "input");
            if (!single.empty()) inputs.push_back(rtx::str::utf8ToPath(single));
        }
        if (inputs.empty()) continue;
        TranscodeProfile profile{};
        if (const rtx::json::Json* raw_profile = jsonMember(item, "profile")) {
            auto parsed = parseProfileFromJson(rtx::json::dumpJson(*raw_profile).value_or("{}"), languageOf(server));
            if (!parsed) {
                rtx::logWarn(loggerOf(server), "webui: dropping pending job with invalid profile: " +
                             parsed.error().toString());
                continue;
            }
            profile = std::move(*parsed);
        }
        profile.input = rtx::str::pathToUtf8(inputs.front());
        if (profile.output.empty()) profile.output = deriveOutputPath(profile.input, profile.codec);
        const auto valid = validateAndNormalizeProfile(profile, true);
        if (!valid) {
            rtx::logWarn(loggerOf(server), "webui: dropping pending job with invalid profile: " +
                         valid.error().toString());
            continue;
        }
        const std::filesystem::path output_dir = rtx::str::utf8ToPath(profile.output).parent_path();
        (void)jobQueue(jobsOf(server))->enqueueJob(inputs, profile, output_dir);
        for (const auto& input : inputs) allowMedia(mediaOf(server), input);
    }
    syncQueueFromEngine(server);
}

// ---------------------------------------------------------------------------
// OS callback boundary: Win32 console control handlers receive no user data,
// so the running server is reachable through one process-wide pointer. This is
// not a service locator: the pointer is non-owning, guarded by g_console_mutex,
// set once while the accept loop runs and nulled before the server is torn down.
// It is the only mutable static in this translation unit.
// ---------------------------------------------------------------------------

std::mutex g_console_mutex;
WebUiServer* g_console_server = nullptr;

// Unblocks every I/O wait: closes the listening socket and shuts clients down.
void closeSockets(SocketSet& sockets) {
    std::lock_guard<std::mutex> lock(socketMutex(sockets));
    if (listenSocket(sockets) != kInvalidSocket) {
        (void)rtx::sys::wsClosesocket(listenSocket(sockets));
        listenSocket(sockets) = kInvalidSocket;
    }
    for (const auto client : clientSockets(sockets)) {
        (void)rtx::sys::wsShutdown(client, SD_BOTH);
    }
}

// The Win32 callback path: request shutdown and break blocking waits.
void requestStopFromConsole(WebUiServer& server) {
    shutdownFlag(server).store(true);
    closeSockets(socketsOf(server));
    busCondition(busOf(server)).notify_all();
}

BOOL WINAPI consoleCtrlHandler(DWORD event) {
    if (event != CTRL_C_EVENT && event != CTRL_BREAK_EVENT) return FALSE;
    std::lock_guard<std::mutex> lock(g_console_mutex);
    if (g_console_server != nullptr) requestStopFromConsole(*g_console_server);
    return TRUE;
}

// Deterministic teardown, idempotent: detach the console callback, stop the
// services, break every blocking wait, join connections, release the queue.
void shutdownServer(WebUiServer& server) {
    {
        std::lock_guard<std::mutex> lock(g_console_mutex);
        if (g_console_server != nullptr) {
            ::SetConsoleCtrlHandler(consoleCtrlHandler, FALSE);
            g_console_server = nullptr;
        }
    }
    shutdownFlag(server).store(true);
    {
        std::lock_guard<std::mutex> lock(jobControlMutex(jobsOf(server)));
        if (jobQueue(jobsOf(server)) != nullptr) jobQueue(jobsOf(server))->stopQueue(true);
    }
    stopPlayer(playerOf(server));
    closeSockets(socketsOf(server));
    busCondition(busOf(server)).notify_all();
    {
        std::lock_guard<std::mutex> lock(connectionMutex(connectionsOf(server)));
        connections(connectionsOf(server)).clear();
    }
    {
        std::lock_guard<std::mutex> lock(jobControlMutex(jobsOf(server)));
        jobQueue(jobsOf(server)).reset();
    }
}

}  // namespace

int runWebUiServer(int port, const std::filesystem::path& state_path, Logger& logger,
                   LanguageState& language) {
    WebUiServer server{};
    initServer(server, logger, language);

    std::error_code ec;
    statePath(stateOf(server)) = std::filesystem::absolute(state_path, ec);
    if (ec) statePath(stateOf(server)) = state_path;
    {
        std::ifstream probe(statePath(stateOf(server)));
        if (!probe) {
            std::cerr << "FATAL: state document not found at "
                      << rtx::str::pathToUtf8(statePath(stateOf(server))) << "\n";
            return 2;
        }
    }
    const auto parsed_state = rtx::json::parseJson(readWholeFile(statePath(stateOf(server))));
    if (!parsed_state || !parsed_state->is_object()) {
        std::cerr << "FATAL: state document must hold a JSON object\n";
        return 2;
    }
    stateDocument(stateOf(server)) = std::move(*parsed_state);
    try {
        tempDirectory(stateOf(server)) = std::filesystem::temp_directory_path();
    } catch (const std::exception& error) {
        std::cerr << "FATAL: temp directory unavailable: " << error.what() << "\n";
        return 2;
    }

    std::string schema_problem;
    if (!validateWebSchema(schema_problem)) {
        std::cerr << "FATAL: engine schema unavailable: " << schema_problem << "\n";
        return 2;
    }
    seedRuntime(server);
    seedEngineInfo(server);

    auto& queue = jobQueue(jobsOf(server));
    queue = std::make_unique<EncoderJobQueue>(logger);
    queue->setEventCallback([&server](const JobQueueEvent& event) { applyJobEvent(server, event); });
    restorePendingJobs(server);

    WSADATA wsa{};
    if (rtx::sys::wsaStartup(MAKEWORD(2, 2), &wsa) != 0) {
        std::cerr << "FATAL: Winsock startup failed\n";
        shutdownServer(server);
        return 2;
    }
    const std::uintptr_t listen_socket = rtx::sys::wsSocket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listen_socket == kInvalidSocket) {
        std::cerr << "FATAL: socket creation failed\n";
        shutdownServer(server);
        (void)rtx::sys::wsaCleanup();
        return 2;
    }
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = std::byteswap<std::uint32_t>(INADDR_LOOPBACK);
    address.sin_port =
        std::byteswap(static_cast<std::uint16_t>(std::clamp(port, 1, 65535)));
    if (rtx::sys::wsBind(listen_socket, &address, static_cast<int>(sizeof address)) != 0) {
        std::cerr << std::format("FATAL: bind 127.0.0.1:{} failed\n", port);
        (void)rtx::sys::wsClosesocket(listen_socket);
        shutdownServer(server);
        (void)rtx::sys::wsaCleanup();
        return 2;
    }
    if (rtx::sys::wsListen(listen_socket, SOMAXCONN) != 0) {
        std::cerr << std::format("FATAL: listen 127.0.0.1:{} failed\n", port);
        (void)rtx::sys::wsClosesocket(listen_socket);
        shutdownServer(server);
        (void)rtx::sys::wsaCleanup();
        return 2;
    }
    {
        std::lock_guard<std::mutex> lock(socketMutex(socketsOf(server)));
        listenSocket(socketsOf(server)) = listen_socket;
    }
    {
        std::lock_guard<std::mutex> lock(g_console_mutex);
        g_console_server = &server;
        ::SetConsoleCtrlHandler(consoleCtrlHandler, TRUE);
    }
    std::cout << std::format("CineRTX WebUI -> http://127.0.0.1:{}/  state={}\n", port,
                            rtx::str::pathToUtf8(statePath(stateOf(server))))
              << std::flush;

    for (;;) {
        const std::uintptr_t client = rtx::sys::wsAccept(listen_socket, nullptr, nullptr);
        if (shutdownFlag(server).load()) break;
        if (client == kInvalidSocket) break;
        // A timed-out recv takes readRequest's existing 400 + close path.
        (void)rtx::sys::wsSetSockOpt(client, SOL_SOCKET, SO_RCVTIMEO,
                                    &kClientReadTimeoutMs,
                                    static_cast<int>(sizeof kClientReadTimeoutMs));
        bool at_capacity = false;
        {
            std::lock_guard<std::mutex> lock(connectionMutex(connectionsOf(server)));
            auto& pending = connections(connectionsOf(server));
            std::erase_if(pending, [](const auto& entry) { return entry.second->load(); });
            at_capacity = pending.size() >= kMaxConnections;
        }
        if (at_capacity) {
            sendError(client, 503, "too many concurrent connections");
            (void)rtx::sys::wsClosesocket(client);
            continue;
        }
        {
            std::lock_guard<std::mutex> lock(socketMutex(socketsOf(server)));
            clientSockets(socketsOf(server)).push_back(client);
        }
        auto done = std::make_shared<std::atomic<bool>>(false);
        std::jthread worker([&server, client, done] {
            handleConnection(server, client);
            done->store(true);
        });
        {
            std::lock_guard<std::mutex> lock(connectionMutex(connectionsOf(server)));
            connections(connectionsOf(server)).emplace_back(std::move(worker), std::move(done));
        }
    }

    shutdownServer(server);
    (void)rtx::sys::wsaCleanup();
    return 0;
}

}  // namespace rtx::web
