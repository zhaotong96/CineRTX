// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors
//
// D-3: embedded WebUI service. The browser front end (index.html/app.js/app.css,
// generated into .rdata by cmake/GenerateWebAssets.cmake) talks to this loopback
// HTTP/SSE bridge inside CineRTX.exe. Jobs run on the in-process
// EncoderJobQueue and playback on MediaPlaybackSession; no engine subprocess.
//
// The transport is cpp-httplib (third_party/cpp-httplib, pinned): it owns the
// listening socket, the worker pool and HTTP parsing. It is the one place
// allowed to import ws2_32.dll statically (owner decision A, SPEC §4.3). All
// service state lives in one WebUiServer aggregate owned by runWebUiServer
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

// Request limits: 64 KiB per header line and request URI, at most 32 header
// lines, bounding total header memory to about 2 MiB per request.
#define CPPHTTPLIB_HEADER_MAX_LENGTH (64u * 1024u)
#define CPPHTTPLIB_HEADER_MAX_COUNT 32
#define CPPHTTPLIB_REQUEST_URI_MAX_LENGTH (64u * 1024u)
#include "httplib.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <future>
#include <iostream>
#include <memory>
#include <mutex>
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
#include "webui_internal.h"
#include "shim_probe.h"
#include "webui_assets.generated.h"

namespace rtx::web {
namespace {

constexpr std::size_t kMaxBody = 4u * 1024u * 1024u;
constexpr std::size_t kChunkBytes = 64u * 1024u;

// W-11: per-recv timeout; a stalled partial request is answered with 400 and
// closed; a connection that never sends a byte is closed silently.
constexpr int kClientReadTimeoutSec = 5;
// W-11: caps live connections (several tabs, one SSE stream each); excess gets 503.
constexpr std::size_t kMaxConnections = 64;
// cpp-httplib grows its pool on demand. SSE streams hold their worker, so the
// ceiling covers every connection the cap admits.
constexpr std::size_t kBaseThreads = 8;
constexpr std::size_t kMaxThreads = 128;

std::string errorBody(std::string_view message) {
    return rtx::json::dumpJson(rtx::json::Json{{"ok", false}, {"error", std::string(message)}})
        .value_or("{\"ok\":false,\"error\":\"internal\"}");
}

void setJson(httplib::Response& res, std::string body, int status = 200) {
    res.status = status;
    res.set_content(std::move(body), "application/json; charset=utf-8");
    res.set_header("Cache-Control", "no-store");
}

void setError(httplib::Response& res, int status, std::string_view message) {
    setJson(res, errorBody(message), status);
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
bool requestTrusted(const httplib::Request& req) {
    const std::string host = req.get_header_value("Host");
    if (!host.empty() && !loopbackHostName(host)) return false;
    if (req.method != "PUT" && req.method != "POST") return true;
    const std::string origin = req.get_header_value("Origin");
    if (!origin.empty() && !loopbackOrigin(origin)) return false;
    const std::string fetch_site = rtx::str::toLowerAscii(req.get_header_value("Sec-Fetch-Site"));
    if (!fetch_site.empty() && fetch_site != "same-origin" && fetch_site != "none") return false;
    return true;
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

int httpStatusFor(ErrorCode code) {
    switch (code) {
        case ErrorCode::InvalidArgument: return 400;
        case ErrorCode::NotFound: return 404;
        case ErrorCode::Unsupported: return 400;
        case ErrorCode::Timeout: return 504;
        default: return 500;
    }
}

std::pair<std::string_view, std::string_view> staticAsset(std::string_view route) {
    if (route == "/" || route == "/index.html") {
        return {webui_assets::kIndexHtml, "text/html; charset=utf-8"};
    }
    if (route == "/app.js") return {webui_assets::kAppJs, "text/javascript; charset=utf-8"};
    if (route == "/app.css") return {webui_assets::kAppCss, "text/css; charset=utf-8"};
    return {};
}

void serveAsset(const httplib::Request& req, httplib::Response& res) {
    const auto [asset, content_type] = staticAsset(req.path);
    if (asset.empty()) {
        setError(res, 404, "unknown route " + req.path);
        return;
    }
    res.set_content(asset.data(), asset.size(), std::string(content_type));
}

// Streams a byte window of the file. cpp-httplib calls the provider with the
// offset/length it resolved from the Range header (or the whole file).
void serveMedia(WebUiServer& server, const httplib::Request& req, httplib::Response& res) {
    const std::string raw_path = queryValue(req.target, "path");
    std::error_code ec;
    const std::filesystem::path resolved = canonicalMediaPath(rtx::str::utf8ToPath(raw_path));
    const std::filesystem::path player_output =
        canonicalMediaPath(playerOutputPath(stateOf(server)));
    // The player's own output under %TEMP%, plus paths registered by a real
    // action in this process (see allowMedia).
    const bool allowed = resolved == player_output || mediaAllowed(mediaOf(server), resolved);
    if (!allowed) {
        setError(res, 403, "media outside the allowed roots: " + raw_path);
        return;
    }
    if (!std::filesystem::is_regular_file(resolved, ec)) {
        setError(res, 404, "media not found: " + raw_path);
        return;
    }
    std::uint64_t size = static_cast<std::uint64_t>(std::filesystem::file_size(resolved, ec));
    if (ec) {
        setError(res, 500, "media size unavailable: " + raw_path);
        return;
    }
    if (resolved == player_output && playerRunning(playerOf(server)).load()) {
        // Live fragmented MP4: expose only complete fragments (see completeBoxBoundary).
        size = completeBoxBoundary(resolved, size);
    }
    res.set_header("Accept-Ranges", "bytes");
    if (size == 0) {
        res.status = 416;
        res.set_header("Content-Range", "bytes */0");
        return;
    }
    const std::string range_header = req.get_header_value("Range");
    if (!range_header.empty()) {
        if (!parseByteRange(range_header, size)) {
            res.status = 416;
            res.set_header("Content-Range", std::format("bytes */{}", size));
            return;
        }
        res.status = 206;
    }
    auto source = std::make_shared<std::ifstream>(resolved, std::ios::binary);
    res.set_content_provider(
        static_cast<std::size_t>(size), mediaType(raw_path),
        [source](std::size_t offset, std::size_t length, httplib::DataSink& sink) {
            source->clear();
            source->seekg(static_cast<std::streamoff>(offset));
            std::array<char, kChunkBytes> buffer{};
            const auto want =
                static_cast<std::streamsize>(std::min<std::size_t>(length, buffer.size()));
            source->read(buffer.data(), want);
            const auto got = static_cast<std::size_t>(source->gcount());
            if (got == 0) return false;
            return sink.write(buffer.data(), got);
        });
}

void servePreview(WebUiServer& server, httplib::Response& res) {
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
        res.set_content(data, std::string(mime));
        res.set_header("Cache-Control", "no-store");
        return;
    }
    res.status = 204;
    res.set_header("Cache-Control", "no-store");
}

void handlePutState(WebUiServer& server, std::string_view body, httplib::Response& res) {
    const auto parsed = rtx::json::parseJson(body);
    if (!parsed || !parsed->is_object()) {
        setError(res, 400, "state payload must be a JSON object");
        return;
    }
    const rtx::json::Json& members = *parsed;
    for (auto it = members.begin(); it != members.end(); ++it) {
        if (it.key() == "queue" || it.key() == "runtime") {
            setError(res, 400, "section '" + it.key() + "' is server-owned");
            return;
        }
    }
    constexpr std::array<std::string_view, 5> kOwned{"ui", "profile", "engine", "player", "nle"};
    for (const std::string_view section : kOwned) {
        const rtx::json::Json* member = jsonMember(members, section);
        if (member != nullptr && !jsonIsObject(*member)) {
            setError(res, 400, std::format("section '{}' must be an object", section));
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
        setError(res, 500, "failed to persist state document");
        return;
    }
    if (jsonMember(members, "profile") != nullptr) publishStateFile(server);
    setJson(res, "{\"ok\":true}");
}

void handleProbe(WebUiServer& server, httplib::Response& res) {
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
    setJson(res, rtx::json::dumpJson(rtx::json::Json{{"ok", true}, {"result", result_json}})
                      .value_or("{}"));
}

bool sendSseEvent(httplib::DataSink& sink, std::string_view event) {
    const std::string line = "data: " + std::string(event) + "\n\n";
    return sink.write(line.data(), line.size());
}

void serveEvents(WebUiServer& server, httplib::Response& res) {
    auto& bus = busOf(server);
    auto queue = std::make_shared<std::deque<std::string>>();
    {
        std::lock_guard<std::mutex> lock(busMutex(bus));
        busClients(bus).push_back(queue);
    }
    res.set_header("Cache-Control", "no-store");
    auto hello_sent = std::make_shared<bool>(false);
    res.set_content_provider(
        "text/event-stream; charset=utf-8",
        [&server, queue, hello_sent](std::size_t, httplib::DataSink& sink) {
            if (!*hello_sent) {
                *hello_sent = true;
                const std::string hello =
                    rtx::json::dumpJson(
                        rtx::json::Json{{"type", "hello"},
                                         {"state", outgoingState(server)},
                                         {"runtime", runtimeSnapshot(runtimeOf(server))}})
                        .value_or("{}");
                return sendSseEvent(sink, hello);
            }
            std::deque<std::string> pending;
            {
                std::unique_lock<std::mutex> lock(busMutex(busOf(server)));
                busCondition(busOf(server)).wait_for(
                    lock, std::chrono::milliseconds(250), [&] {
                        return !queue->empty() || shutdownFlag(server).load();
                    });
                if (shutdownFlag(server).load()) return false;
                pending.swap(*queue);
            }
            for (const auto& event : pending) {
                if (!sendSseEvent(sink, event)) return false;
            }
            return true;
        },
        [&bus, queue](bool) {
            std::lock_guard<std::mutex> lock(busMutex(bus));
            std::erase(busClients(bus), queue);
        });
}

std::uintptr_t clientOf(SOCKET sock) noexcept {
    return static_cast<std::uintptr_t>(sock);
}

void unregisterSocket(SocketSet& sockets, std::uintptr_t client) {
    std::lock_guard<std::mutex> lock(socketMutex(sockets));
    auto& clients = clientSockets(sockets);
    const auto found = std::find(clients.begin(), clients.end(), client);
    if (found != clients.end()) clients.erase(found);
}

void closeSockets(SocketSet& sockets) {
    std::lock_guard<std::mutex> lock(socketMutex(sockets));
    for (const auto client : clientSockets(sockets)) {
        (void)::shutdown(static_cast<SOCKET>(client), SD_BOTH);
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

void registerRoutes(httplib::Server& transport, WebUiServer& server) {
    transport.Get("/", [](const httplib::Request& req, httplib::Response& res) {
        serveAsset(req, res);
    });
    transport.Get("/index.html", [](const httplib::Request& req, httplib::Response& res) {
        serveAsset(req, res);
    });
    transport.Get("/app.js", [](const httplib::Request& req, httplib::Response& res) {
        serveAsset(req, res);
    });
    transport.Get("/app.css", [](const httplib::Request& req, httplib::Response& res) {
        serveAsset(req, res);
    });
    transport.Get("/state.json", [&server](const httplib::Request&, httplib::Response& res) {
        setJson(res, rtx::json::dumpJson(stateSnapshot(stateOf(server))).value_or("{}"));
    });
    transport.Get("/api/state", [&server](const httplib::Request&, httplib::Response& res) {
        rtx::json::Json doc = stateSnapshot(stateOf(server));
        attachPipelinePlan(doc, languageOf(server));
        doc["runtime"] = runtimeSnapshot(runtimeOf(server));
        setJson(res, rtx::json::dumpJson(rtx::json::Json{{"ok", true}, {"state", doc}})
                          .value_or("{}"));
    });
    transport.Put("/api/state", [&server](const httplib::Request& req, httplib::Response& res) {
        handlePutState(server, req.body, res);
    });
    transport.Get("/api/schema", [](const httplib::Request&, httplib::Response& res) {
        const std::string schema = exportSchemaJson();
        setJson(res, "{\"ok\":true," + schema.substr(schema.find('{') + 1));
    });
    transport.Get("/api/events", [&server](const httplib::Request&, httplib::Response& res) {
        serveEvents(server, res);
    });
    transport.Get("/api/fs", [](const httplib::Request& req, httplib::Response& res) {
        auto listing = listDirectory(queryValue(req.target, "path"));
        if (!listing) {
            setError(res, httpStatusFor(listing.error().code), listing.error().message);
            return;
        }
        setJson(res, "{\"ok\":true," + listing->substr(1));
    });
    transport.Get("/api/media", [&server](const httplib::Request& req, httplib::Response& res) {
        serveMedia(server, req, res);
    });
    transport.Post("/api/media/authorize",
                   [&server](const httplib::Request& req, httplib::Response& res) {
                       const auto parsed = rtx::json::parseJson(req.body);
                       if (!parsed || !parsed->is_object()) {
                           setError(res, 400, "media payload must be a JSON object");
                           return;
                       }
                       std::string raw;
                       if (const rtx::json::Json* value = jsonMember(*parsed, "path")) {
                           if (!value->is_string()) {
                               setError(res, 400, "path must be a string");
                               return;
                           }
                           raw = value->get<std::string>();
                       }
                       std::error_code ec;
                       const std::filesystem::path path = rtx::str::utf8ToPath(raw);
                       if (raw.empty() || !std::filesystem::is_regular_file(path, ec)) {
                           setError(res, 404, "media not found: " + raw);
                           return;
                       }
                       allowMedia(mediaOf(server), path);
                       setJson(res, "{\"ok\":true}");
                   });
    transport.Get("/api/v1/stream/latest_frame.jpg",
                  [&server](const httplib::Request&, httplib::Response& res) {
                      servePreview(server, res);
                  });
    transport.Get("/api/player/status",
                  [&server](const httplib::Request&, httplib::Response& res) {
                      rtx::json::Json response = playerStatusJson(server);
                      response["ok"] = true;
                      setJson(res, rtx::json::dumpJson(response).value_or("{}"));
                  });
    transport.Post("/api/player/start",
                   [&server](const httplib::Request& req, httplib::Response& res) {
                       auto result = playerStart(server, req.body);
                       if (!result) {
                           setError(res, httpStatusFor(result.error().code), result.error().message);
                           return;
                       }
                       rtx::json::Json response = playerStatusJson(server);
                       response["ok"] = true;
                       setJson(res, rtx::json::dumpJson(response).value_or("{\"ok\":false}"));
                   });
    transport.Post("/api/player/stop",
                   [&server](const httplib::Request&, httplib::Response& res) {
                       stopPlayer(playerOf(server));
                       removePlayerOutput(stateOf(server));
                       rtx::json::Json response = playerStatusJson(server);
                       response["ok"] = true;
                       setJson(res, rtx::json::dumpJson(response).value_or("{}"));
                   });
    transport.Post("/api/probe", [&server](const httplib::Request&, httplib::Response& res) {
        handleProbe(server, res);
    });
    transport.Post("/api/job", [&server](const httplib::Request& req, httplib::Response& res) {
        auto result = jobAction(server, req.body);
        if (!result) {
            setError(res, httpStatusFor(result.error().code), result.error().message);
            return;
        }
        setJson(res, rtx::json::dumpJson(*result).value_or("{\"ok\":false}"));
    });
}

// Default-initializes the fields whose zero value is not the service value.
// Runs before any thread exists.
void initServer(WebUiServer& server, Logger& logger, LanguageState& language) {
    std::get<8>(server) = &logger;
    std::get<9>(server) = &language;
    shutdownFlag(server).store(false);
    stateDocument(stateOf(server)) = rtx::json::Json::object();
    runtimeDocument(runtimeOf(server)) = rtx::json::Json::object();
    transportOf(socketsOf(server)) = nullptr;
    clientSockets(socketsOf(server)).clear();
    playerStop(playerOf(server)).store(false);
    playerRunning(playerOf(server)).store(false);
    playerGears(playerOf(server)) = rtx::json::Json::object();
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

// The Win32 callback path: request shutdown, break blocking waits, stop accepting.
void requestStopFromConsole(WebUiServer& server) {
    shutdownFlag(server).store(true);
    closeSockets(socketsOf(server));
    busCondition(busOf(server)).notify_all();
    if (httplib::Server* transport = transportOf(socketsOf(server))) transport->stop();
}

BOOL WINAPI consoleCtrlHandler(DWORD event) {
    if (event != CTRL_C_EVENT && event != CTRL_BREAK_EVENT) return FALSE;
    std::lock_guard<std::mutex> lock(g_console_mutex);
    if (g_console_server != nullptr) requestStopFromConsole(*g_console_server);
    return TRUE;
}

// Deterministic teardown, idempotent: detach the console callback, stop the
// services, break every blocking wait, detach from the borrowed queue. The
// transport's worker pool has already been joined by listen(). The queue
// belongs to the instance and outlives this service, so it is never stopped
// or destroyed here.
void shutdownServer(WebUiServer& server) {
    {
        std::lock_guard<std::mutex> lock(g_console_mutex);
        if (g_console_server != nullptr) {
            ::SetConsoleCtrlHandler(consoleCtrlHandler, FALSE);
            g_console_server = nullptr;
        }
    }
    shutdownFlag(server).store(true);
    stopPlayer(playerOf(server));
    closeSockets(socketsOf(server));
    busCondition(busOf(server)).notify_all();
    {
        std::lock_guard<std::mutex> lock(jobControlMutex(jobsOf(server)));
        if (jobQueue(jobsOf(server)) != nullptr) {
            if (jobEventLive(jobsOf(server))) jobEventLive(jobsOf(server))->store(false);
            jobQueue(jobsOf(server))->removeEventCallback(jobEventToken(jobsOf(server)));
            jobQueue(jobsOf(server)) = nullptr;
        }
    }
}

}  // namespace

namespace {

int serveWebUi(int port, const std::filesystem::path& state_path, Logger& logger,
               LanguageState& language, EncoderJobQueue& queue, bool restore_pending,
               const std::function<void(std::string)>& on_ready,
               const std::function<void(std::function<void()>)>& on_stop_ready) {
    // Heap-owned so a queue event callback copied before detach still reaches
    // live state instead of a dead stack frame.
    auto server_owner = std::make_shared<WebUiServer>();
    WebUiServer& server = *server_owner;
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

    // The instance owns the one queue; this service borrows it. `restore_pending`
    // re-enqueues the state document's pending jobs only when this service is the
    // queue owner, never when it joins a live instance queue.
    jobQueue(jobsOf(server)) = &queue;
    jobEventLive(jobsOf(server)) = std::make_shared<std::atomic<bool>>(true);
    jobEventToken(jobsOf(server)) = queue.addEventCallback(
        [server_owner, live = jobEventLive(jobsOf(server))](const JobQueueEvent& event) {
            if (!live->load()) return;
            applyJobEvent(*server_owner, event);
        });
    if (restore_pending) restorePendingJobs(server);
    // Mirror what the instance queue already holds, GUI-submitted jobs included.
    syncQueueFromEngine(server);

    auto transport_owner = std::make_shared<httplib::Server>();
    httplib::Server& transport = *transport_owner;
    transportOf(socketsOf(server)) = transport_owner.get();

    transport.set_read_timeout(kClientReadTimeoutSec);
    transport.set_payload_max_length(kMaxBody);
    transport.set_keep_alive_max_count(1);  // Connection: close, as before.
    transport.set_keep_alive_parking(false);
    transport.set_compress(false);
    // The worker queue is the connection lifecycle boundary: the accept handler
    // books a connection in SocketSet and the wrapper around each dispatched
    // task returns its slot. That keeps the 64-connection cap exact and lets
    // the console path shut live connections down like the old accept loop.
    struct : httplib::TaskQueue {
        std::unique_ptr<httplib::ThreadPool> pool;
        SocketSet* sockets = nullptr;
        std::uintptr_t pending = 0;  // written by the single accept thread only
        bool enqueue(std::function<void()> fn) override {
            const std::uintptr_t client = pending;
            pending = 0;
            const bool queued = pool->enqueue([fn = std::move(fn), this, client]() {
                fn();
                if (client != 0) unregisterSocket(*sockets, client);
            });
            if (!queued && client != 0) unregisterSocket(*sockets, client);
            return queued;
        }
        void shutdown() override { pool->shutdown(); }
    } local_tasks;
    // httplib asks for the queue only in listen_after_bind (after a successful
    // bind), so the worker pool and its threads are created there. httplib owns
    // the queue; the accept handler keeps a non-owning pointer to it.
    decltype(local_tasks)* tasks = nullptr;
    transport.new_task_queue = [&tasks, &local_tasks, &server]() -> httplib::TaskQueue* {
        auto queue = std::make_unique<decltype(local_tasks)>(std::move(local_tasks));
        queue->pool = std::make_unique<httplib::ThreadPool>(kBaseThreads, kMaxThreads, 0);
        queue->sockets = &socketsOf(server);
        tasks = queue.get();
        return queue.release();
    };
    transport.set_accept_handler([&server, &tasks](socket_t sock) {
        bool at_capacity = false;
        {
            std::lock_guard<std::mutex> lock(socketMutex(socketsOf(server)));
            auto& clients = clientSockets(socketsOf(server));
            if (clients.size() >= kMaxConnections) {
                at_capacity = true;
            } else {
                clients.push_back(clientOf(sock));
            }
        }
        if (!at_capacity) {
            tasks->pending = clientOf(sock);
            return true;
        }
        const std::string body = errorBody("too many concurrent connections");
        const std::string response = std::format(
            "HTTP/1.1 503 Service Unavailable\r\n"
            "Content-Type: application/json; charset=utf-8\r\n"
            "Cache-Control: no-store\r\n"
            "Content-Length: {}\r\nConnection: close\r\n\r\n{}",
            body.size(), body);
        (void)::send(sock, response.data(), static_cast<int>(response.size()), 0);
        return false;
    });

    registerRoutes(transport, server);

    transport.set_pre_routing_handler(
        [](const httplib::Request& req, httplib::Response& res) {
            if (req.has_header("Content-Length") &&
                req.get_header_value_u64("Content-Length") > kMaxBody) {
                setError(res, 413, "malformed request");
                return httplib::Server::HandlerResponse::Handled;
            }
            if (!requestTrusted(req)) {
                setError(res, 403, "request is not from a loopback origin");
                return httplib::Server::HandlerResponse::Handled;
            }
            return httplib::Server::HandlerResponse::Unhandled;
        });

    transport.set_error_handler(
        [](const httplib::Request& req, httplib::Response& res) {
            if (!res.body.empty()) return httplib::Server::HandlerResponse::Unhandled;
            // cpp-httplib answers an HTTP/1.1 request without Host with 400
            // before routing (RFC 9112 §3.2); no fallback is served.
            if (res.status == 400 || res.status == 413) {
                setError(res, res.status, "malformed request");
                return httplib::Server::HandlerResponse::Handled;
            }
            if (res.status == 404) {
                setError(res, 404, "unknown route " + req.path);
                return httplib::Server::HandlerResponse::Handled;
            }
            return httplib::Server::HandlerResponse::Unhandled;
        });

    {
        std::lock_guard<std::mutex> lock(g_console_mutex);
        g_console_server = &server;
        ::SetConsoleCtrlHandler(consoleCtrlHandler, TRUE);
    }
    const int bound_port = std::clamp(port, 1, 65535);
    if (!transport.bind_to_port("127.0.0.1", bound_port)) {
        std::cerr << std::format("FATAL: bind 127.0.0.1:{} failed\n", port);
        shutdownServer(server);
        return 2;
    }
    const std::string url = std::format("http://127.0.0.1:{}/", bound_port);
    // The stop closure keeps both owners alive: it may be invoked while this
    // frame is returning, so it must not reference stack locals.
    if (on_stop_ready) {
        on_stop_ready([server_owner, transport_owner]() {
            requestStopFromConsole(*server_owner);
        });
    }
    if (on_ready) on_ready(url);
    std::cout << std::format("CineRTX WebUI -> {}  state={}\n", url,
                            rtx::str::pathToUtf8(statePath(stateOf(server))))
              << std::flush;
    if (!transport.listen_after_bind()) {
        std::cerr << std::format("FATAL: listen 127.0.0.1:{} failed\n", port);
        shutdownServer(server);
        return 2;
    }

    shutdownServer(server);
    return 0;
}

}  // namespace

int runWebUiServer(int port, const std::filesystem::path& state_path, Logger& logger,
                   LanguageState& language, EncoderJobQueue& queue, bool restore_pending) {
    return serveWebUi(port, state_path, logger, language, queue, restore_pending, {}, {});
}

std::function<void()> startWebUi(int port, const std::filesystem::path& state_path,
                                 Logger& logger, LanguageState& language,
                                 EncoderJobQueue& queue, bool restore_pending,
                                 std::string& url_out) {
    auto ready = std::make_shared<std::promise<std::string>>();
    std::future<std::string> ready_future = ready->get_future();
    auto stop_slot = std::make_shared<std::function<void()>>();
    auto slot_mutex = std::make_shared<std::mutex>();
    auto thread = std::make_shared<std::jthread>(
        [&logger, &language, &queue, port, state_path, restore_pending, ready, stop_slot,
         slot_mutex]() {
            serveWebUi(
                port, state_path, logger, language, queue, restore_pending,
                [ready](std::string url) { ready->set_value(std::move(url)); },
                [stop_slot, slot_mutex](std::function<void()> stop) {
                    std::lock_guard<std::mutex> lock(*slot_mutex);
                    *stop_slot = std::move(stop);
                });
            {
                std::lock_guard<std::mutex> lock(*slot_mutex);
                *stop_slot = nullptr;
            }
            try {
                ready->set_value(std::string());
            } catch (const std::future_error&) {
                // The bound URL was already delivered.
            }
        });
    std::string url = ready_future.get();
    if (url.empty()) {
        if (thread->joinable()) thread->join();
        return {};
    }
    url_out = std::move(url);
    return [thread, stop_slot, slot_mutex]() {
        {
            std::lock_guard<std::mutex> lock(*slot_mutex);
            if (*stop_slot) (*stop_slot)();
            *stop_slot = nullptr;
        }
        if (thread->joinable()) thread->join();
    };
}

}  // namespace rtx::web
