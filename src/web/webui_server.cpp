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
// No named types: server state lives in module-level variables and anonymous
// namespace free functions (16 号立项 §4).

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
#include <utility>
#include <vector>

#include "rtx/hw_transcode.h"
#include "rtx/io.h"
#include "rtx/job_queue.h"
#include "rtx/json_scanner.h"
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

std::atomic<bool> g_shutdown{false};

// ---------------------------------------------------------------------------
// State document: single owner, single mutex, atomic replace on disk.
// ---------------------------------------------------------------------------

std::mutex g_state_mutex;
std::string g_state_doc;
std::filesystem::path g_state_path;
std::filesystem::path g_temp_dir;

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

std::string stateSnapshot() {
    std::lock_guard<std::mutex> lock(g_state_mutex);
    return g_state_doc;
}

bool stateMutate(const std::function<void(std::string&)>& fn, bool persist = true) {
    std::lock_guard<std::mutex> lock(g_state_mutex);
    fn(g_state_doc);
    if (!persist) return true;
    if (!writeWholeFile(g_state_path, g_state_doc)) {
        rtx::logError("webui: state document write failed");
        return false;
    }
    return true;
}

std::filesystem::path tempDirectory() { return g_temp_dir; }
std::filesystem::path playerOutputPath();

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
// JSON primitives on top of the existing scanner (no DOM, no new types).
// ---------------------------------------------------------------------------

std::optional<std::string_view> jsonMember(std::string_view object, std::string_view key) {
    std::size_t pos = 0;
    const auto members = rtx::json::scanObject(object, pos);
    if (!members) return std::nullopt;
    const auto* found = rtx::json::findMember(*members, key);
    if (found == nullptr) return std::nullopt;
    return found->second;
}

std::string jsonMemberOr(std::string_view object, std::string_view key, std::string_view fallback) {
    const auto value = jsonMember(object, key);
    return value ? std::string(*value) : std::string(fallback);
}

// Decodes a JSON string member; non-string members come back raw so callers can
// reject them instead of silently treating `5` as the text "5".
std::string jsonStringOr(std::string_view object, std::string_view key, std::string_view fallback = {}) {
    const auto value = jsonMember(object, key);
    if (!value) return std::string(fallback);
    const auto decoded = rtx::json::decodeString(*value);
    return decoded ? *decoded : std::string(*value);
}

bool jsonIsObject(std::string_view text) {
    const std::string_view trimmed = rtx::str::trimAscii(text);
    if (trimmed.empty() || trimmed.front() != '{') return false;
    std::size_t pos = 0;
    return rtx::json::scanObject(trimmed, pos).has_value();
}

void jsonSetMember(std::string& object, std::string_view key, std::string_view value) {
    std::size_t pos = 0;
    const auto members = rtx::json::scanObject(object, pos);
    std::string out = "{";
    bool replaced = false;
    if (members) {
        bool first = true;
        for (const auto& [member_key, member_value] : *members) {
            if (!first) out += ',';
            first = false;
            out += rtx::json::jsonQuoted(member_key);
            out += ':';
            if (member_key == key) {
                out += value;
                replaced = true;
            } else {
                out += member_value;
            }
        }
    }
    if (!replaced) {
        if (out.size() > 1) out += ',';
        out += rtx::json::jsonQuoted(key);
        out += ':';
        out += value;
    }
    out += '}';
    object = std::move(out);
}

void mergeJsonObject(std::string& target, std::string_view patch) {
    std::size_t pos = 0;
    const auto members = rtx::json::scanObject(patch, pos);
    if (!members) return;
    for (const auto& [key, value] : *members) {
        jsonSetMember(target, key, value);
    }
}

std::string appendJsonArrayItem(std::string_view array, std::string_view item, std::size_t max_items) {
    std::size_t pos = 0;
    const auto items = rtx::json::scanArray(array, pos);
    std::vector<std::string_view> kept;
    if (items) kept.assign(items->begin(), items->end());
    kept.push_back(item);
    if (kept.size() > max_items) {
        kept.erase(kept.begin(), kept.begin() + static_cast<std::ptrdiff_t>(kept.size() - max_items));
    }
    std::string out = "[";
    for (std::size_t i = 0; i < kept.size(); ++i) {
        if (i != 0) out += ',';
        out += kept[i];
    }
    out += ']';
    return out;
}

std::string jsonNumber(double value) {
    if (!std::isfinite(value)) return "0";
    return std::format("{:.2f}", value);
}

// Collapses whitespace outside JSON strings: SSE payloads must stay on one line.
std::string compactJson(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    bool in_string = false;
    bool escaped = false;
    for (const char c : text) {
        if (in_string) {
            out.push_back(c);
            if (escaped) {
                escaped = false;
            } else if (c == '\\') {
                escaped = true;
            } else if (c == '"') {
                in_string = false;
            }
            continue;
        }
        if (c == '"') {
            in_string = true;
            out.push_back(c);
            continue;
        }
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
        out.push_back(c);
    }
    return out;
}

// ---------------------------------------------------------------------------
// Runtime document (server-owned) + SSE event bus.
// ---------------------------------------------------------------------------

std::mutex g_runtime_mutex;
std::string g_runtime_doc;
std::chrono::steady_clock::time_point g_last_publish{};

std::mutex g_bus_mutex;
std::condition_variable g_bus_cv;
std::vector<std::shared_ptr<std::deque<std::string>>> g_bus_clients;

std::string job0Json() {
    return "{\"status\":\"idle\",\"startedAt\":null,\"endedAt\":null,\"exitCode\":null,"
           "\"error\":null,\"progress\":{\"pct\":0.0,\"frames\":0,\"total\":0,\"fps\":0.0},"
           "\"report\":null,\"logTail\":[]}";
}

std::string defaultRuntimeJson() {
    return "{\"probe\":null,\"engine\":{\"found\":false,\"resolved\":\"\",\"version\":\"\"},"
           "\"job\":" + job0Json() + "}";
}

std::string runtimeSnapshot() {
    std::lock_guard<std::mutex> lock(g_runtime_mutex);
    return g_runtime_doc;
}

void publishEvent(std::string event) {
    event = compactJson(event);
    {
        std::lock_guard<std::mutex> lock(g_bus_mutex);
        for (auto& queue : g_bus_clients) {
            queue->push_back(event);
            if (queue->size() > kMaxEvents) queue->pop_front();
        }
    }
    g_bus_cv.notify_all();
}

// Mirrors the Python bridge's house(): mutate the runtime document, publish at
// most 4 Hz (unless forced) and optionally persist it into the state document.
void house(const std::function<void(std::string&)>& fn, bool force = false, bool persist = false) {
    std::string snapshot;
    std::string persist_doc;
    bool publish = false;
    {
        std::lock_guard<std::mutex> lock(g_runtime_mutex);
        fn(g_runtime_doc);
        const auto now = std::chrono::steady_clock::now();
        publish = force || (now - g_last_publish) >= kRuntimePublishInterval;
        if (publish) {
            g_last_publish = now;
            snapshot = g_runtime_doc;
        }
        if (persist) persist_doc = g_runtime_doc;
    }
    if (publish) {
        publishEvent("{\"type\":\"runtime\",\"runtime\":" + snapshot + "}");
    }
    if (persist) {
        std::lock_guard<std::mutex> lock(g_state_mutex);
        jsonSetMember(g_state_doc, "runtime", persist_doc);
        (void)writeWholeFile(g_state_path, g_state_doc);
    }
}

constexpr std::array<std::string_view, 6> kSections{"ui", "profile", "engine", "queue", "player", "nle"};

std::string sectionsJson(std::string_view doc) {
    std::string out = "{";
    bool first = true;
    for (const std::string_view key : kSections) {
        if (!first) out += ',';
        first = false;
        out += rtx::json::jsonQuoted(key);
        out += ':';
        const auto value = jsonMember(doc, key);
        if (value) {
            out += *value;
        } else {
            out += "null";
        }
    }
    out += '}';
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
    return sendJson(client, "{\"ok\":false,\"error\":" + rtx::json::jsonQuoted(message) + "}", status);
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
std::mutex g_media_mutex;
std::vector<std::filesystem::path> g_media_allowed;

std::filesystem::path canonicalMediaPath(const std::filesystem::path& path) {
    std::error_code ec;
    auto canonical = std::filesystem::weakly_canonical(path, ec);
    return ec ? path.lexically_normal() : canonical;
}

void allowMedia(const std::filesystem::path& path) {
    if (path.empty()) return;
    const std::filesystem::path canonical = canonicalMediaPath(path);
    std::lock_guard<std::mutex> lock(g_media_mutex);
    if (std::find(g_media_allowed.begin(), g_media_allowed.end(), canonical) != g_media_allowed.end()) {
        return;
    }
    g_media_allowed.push_back(canonical);
    if (g_media_allowed.size() > 256) g_media_allowed.erase(g_media_allowed.begin());
}

bool mediaAllowed(const std::filesystem::path& canonical) {
    std::lock_guard<std::mutex> lock(g_media_mutex);
    return std::find(g_media_allowed.begin(), g_media_allowed.end(), canonical) !=
           g_media_allowed.end();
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

// Running flag of the embedded player (defined with the player state below): the live-edge clamp
// only applies while the file is still being written.
extern std::atomic<bool> g_player_running;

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

void serveMedia(std::uintptr_t client, std::string_view raw_path,
                const std::vector<std::pair<std::string, std::string>>& headers) {
    std::error_code ec;
    const std::filesystem::path resolved = canonicalMediaPath(rtx::str::utf8ToPath(raw_path));
    const std::filesystem::path player_output = canonicalMediaPath(playerOutputPath());
    // The player's own output under %TEMP%, plus paths registered by a real
    // action in this process (see allowMedia).
    const bool allowed = resolved == player_output || mediaAllowed(resolved);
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
    if (resolved == player_output && g_player_running.load()) {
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
    std::string entries = "[";
    bool first = true;
    const auto append = [&](std::string_view name, std::string_view path_text, bool is_dir,
                            std::optional<std::uint64_t> size) {
        if (!first) entries += ',';
        first = false;
        entries += std::format(
            "{{\"name\":{},\"path\":{},\"type\":\"{}\",\"size\":{},\"mtime\":null}}",
            rtx::json::jsonQuoted(name), rtx::json::jsonQuoted(path_text), is_dir ? "dir" : "file",
            size ? std::to_string(*size) : std::string("null"));
    };
    if (raw.empty() || raw == "roots") {
        for (int code = 'A'; code <= 'Z'; ++code) {
            const std::string root = std::format("{}:\\", static_cast<char>(code));
            std::error_code ec;
            if (std::filesystem::exists(rtx::str::utf8ToPath(root), ec)) {
                append(root, root, true, std::nullopt);
            }
        }
        entries += ']';
        return std::format("{{\"path\":\"\",\"parent\":null,\"entries\":{}}}", entries);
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
    entries += ']';
    std::string parent = "null";
    if (target.has_parent_path() && target.parent_path() != target) {
        parent = rtx::json::jsonQuoted(rtx::str::pathToUtf8(target.parent_path()));
    }
    return std::format("{{\"path\":{},\"parent\":{},\"entries\":{}}}",
                       rtx::json::jsonQuoted(rtx::str::pathToUtf8(target)), parent, entries);
}

// ---------------------------------------------------------------------------
// Job queue: EncoderJobQueue is the executor; state.queue is its projection.
// ---------------------------------------------------------------------------

std::unique_ptr<EncoderJobQueue> g_job_queue;
std::mutex g_job_control_mutex;

std::string queueEntryJson(const EncoderJob& job) {
    const auto& [id, name, inputs, explicit_output, output_dir, profile, status, file_index,
                 file_pct, total_pct, fps, elapsed, error, reports] = job;
    (void)output_dir;
    (void)elapsed;
    (void)reports;
    std::string input_list = "[";
    for (std::size_t i = 0; i < inputs.size(); ++i) {
        if (i != 0) input_list += ',';
        input_list += rtx::json::jsonQuoted(rtx::str::pathToUtf8(inputs[i]));
    }
    input_list += ']';
    const std::string first = inputs.empty() ? std::string() : rtx::str::pathToUtf8(inputs.front());
    const std::string output = !explicit_output.empty()
                                   ? rtx::str::pathToUtf8(explicit_output)
                                   : rtx::deriveOutputPath(first, profile.codec);
    return std::format(
        "{{\"id\":\"{}\",\"name\":{},\"inputs\":{},\"input\":{},\"output\":{},\"presetName\":{},"
        "\"codec\":{},\"rateControl\":{},\"qp\":{},\"resolution\":{},\"fpsMode\":{},\"pipelineOrder\":{},"
        "\"peakNits\":{},\"status\":\"{}\",\"fileCount\":{},\"currentFileIndex\":{},"
        "\"currentFilePct\":{},\"totalJobPct\":{},\"pct\":{},\"fps\":{},\"error\":{},\"profile\":{}}}",
        id, rtx::json::jsonQuoted(name), input_list, rtx::json::jsonQuoted(first),
        rtx::json::jsonQuoted(output), rtx::json::jsonQuoted("当前配置"),
        rtx::json::jsonQuoted(profile.codec), rtx::json::jsonQuoted(profile.rate_control), profile.qp,
        rtx::json::jsonQuoted(profile.resolution), rtx::json::jsonQuoted(profile.fps_mode),
        rtx::json::jsonQuoted(profile.pipeline_order), profile.peak_nits, jobStatusName(status),
        std::max<std::size_t>(1, inputs.size()), file_index, jsonNumber(file_pct), jsonNumber(total_pct),
        jsonNumber(total_pct), jsonNumber(fps),
        error.empty() ? std::string("null") : rtx::json::jsonQuoted(error), profileToJson(profile));
}

void syncQueueFromEngine() {
    const std::vector<EncoderJob> jobs = g_job_queue->snapshotJobs();
    std::string array = "[";
    for (std::size_t i = 0; i < jobs.size(); ++i) {
        if (i != 0) array += ',';
        array += queueEntryJson(jobs[i]);
    }
    array += ']';
    std::string doc;
    {
        std::lock_guard<std::mutex> lock(g_state_mutex);
        jsonSetMember(g_state_doc, "queue", array);
        (void)writeWholeFile(g_state_path, g_state_doc);
        doc = g_state_doc;
    }
    publishEvent("{\"type\":\"state-file\",\"state\":" + sectionsJson(doc) + "}");
}

void applyJobEvent(const JobQueueEvent& event) {
    const auto& [kind, event_job_id, job] = event;
    const auto& [id, name, inputs, explicit_output, output_dir, profile, status, file_index,
                 file_pct, total_pct, fps, elapsed, error, reports] = job;
    (void)event_job_id;
    (void)name;
    (void)inputs;
    (void)explicit_output;
    (void)output_dir;
    (void)profile;
    (void)file_index;
    (void)file_pct;
    (void)elapsed;
    (void)reports;

    switch (kind) {
        case JobQueueEventKind::JobStarted: {
            const std::string started =
                "{\"status\":\"running\",\"startedAt\":" + rtx::json::jsonQuoted(timestamp()) +
                ",\"endedAt\":null,\"exitCode\":null,\"error\":null,"
                "\"progress\":{\"pct\":0.0,\"frames\":0,\"total\":0,\"fps\":0.0},"
                "\"report\":null,\"logTail\":[]}";
            house([&](std::string& runtime) { jsonSetMember(runtime, "job", started); }, true, true);
            break;
        }
        case JobQueueEventKind::JobProgress: {
            house([&](std::string& runtime) {
                std::string job_json = jsonMemberOr(runtime, "job", job0Json());
                jsonSetMember(job_json, "progress",
                              std::format("{{\"pct\":{},\"frames\":0,\"total\":0,\"fps\":{}}}",
                                          jsonNumber(total_pct), jsonNumber(fps)));
                jsonSetMember(runtime, "job", job_json);
            });
            break;
        }
        case JobQueueEventKind::JobFinished: {
            const std::string status_name(jobStatusName(status));
            int exit_code = 1;
            if (status == JobStatus::Completed) exit_code = 0;
            if (status == JobStatus::Cancelled) exit_code = 130;
            std::string report = "null";
            if (!reports.empty()) {
                report = reports.back().toJson();
                std::replace(report.begin(), report.end(), '\n', ' ');
                std::replace(report.begin(), report.end(), '\r', ' ');
            }
            const std::string log_entry = std::format(
                "{{\"t\":{},\"src\":\"INFO\",\"text\":{}}}", rtx::json::jsonQuoted(clockStamp()),
                rtx::json::jsonQuoted(std::format("job {} {}", id, status_name)));
            house(
                [&](std::string& runtime) {
                    std::string job_json = jsonMemberOr(runtime, "job", job0Json());
                    jsonSetMember(job_json, "status", rtx::json::jsonQuoted(status_name));
                    jsonSetMember(job_json, "exitCode", std::to_string(exit_code));
                    jsonSetMember(job_json, "error",
                                  error.empty() ? std::string("null") : rtx::json::jsonQuoted(error));
                    jsonSetMember(job_json, "report", report);
                    jsonSetMember(job_json, "endedAt", rtx::json::jsonQuoted(timestamp()));
                    if (status == JobStatus::Completed) {
                        std::string progress = jsonMemberOr(job_json, "progress", "{}");
                        jsonSetMember(progress, "pct", "100.0");
                        jsonSetMember(job_json, "progress", progress);
                    }
                    const std::string tail = jsonMemberOr(job_json, "logTail", "[]");
                    jsonSetMember(job_json, "logTail",
                                  appendJsonArrayItem(tail, log_entry, kMaxLogTail));
                    jsonSetMember(runtime, "job", job_json);
                },
                true, true);
            break;
        }
        default:
            break;
    }
    syncQueueFromEngine();
}

std::optional<std::uint64_t> parseJobId(std::string_view raw) {
    std::string text;
    if (!raw.empty() && raw.front() == '"') {
        const auto decoded = rtx::json::decodeString(raw);
        if (!decoded) return std::nullopt;
        text = *decoded;
    } else {
        text = std::string(raw);
    }
    const auto parsed = rtx::str::parseInt<std::uint64_t>(text);
    if (!parsed) return std::nullopt;
    return *parsed;
}

Result<std::vector<std::filesystem::path>> parseInputs(std::string_view raw_array) {
    std::size_t pos = 0;
    const auto items = rtx::json::scanArray(raw_array, pos);
    if (!items) return err(ErrorCode::InvalidArgument, "inputs must be an array");
    std::vector<std::filesystem::path> inputs;
    for (const auto item : *items) {
        const auto decoded = rtx::json::decodeString(item);
        if (!decoded) return err(ErrorCode::InvalidArgument, "inputs must hold strings");
        const std::string_view trimmed = rtx::str::trimAscii(*decoded);
        if (!trimmed.empty()) inputs.push_back(rtx::str::utf8ToPath(trimmed));
    }
    return inputs;
}

Result<TranscodeProfile> profileFromMembers(
    const std::vector<std::pair<std::string, std::string_view>>& members) {
    if (const auto* raw_profile = rtx::json::findMember(members, "profile")) {
        if (!jsonIsObject(raw_profile->second)) {
            return err(ErrorCode::InvalidArgument, "profile must be an object");
        }
        return parseProfileFromJson(raw_profile->second);
    }
    return parseProfileFromJson(stateSnapshot());
}

Result<std::string> jobAction(std::string_view body) {
    std::size_t pos = 0;
    const auto members = rtx::json::scanObject(body, pos);
    if (!members) return err(ErrorCode::InvalidArgument, "job payload must be a JSON object");
    const auto action_text = rtx::json::memberString(*members, "action", "start");
    if (!action_text) return err(ErrorCode::InvalidArgument, "action must be a string");
    const std::string action = *action_text;
    std::lock_guard<std::mutex> control(g_job_control_mutex);

    if (action == "enqueue" || action == "update") {
        std::vector<std::filesystem::path> inputs;
        if (rtx::json::findMember(*members, "inputs") != nullptr) {
            const auto raw = rtx::json::memberArray(*members, "inputs");
            if (!raw) return err(ErrorCode::InvalidArgument, "inputs must be an array");
            std::string array = "[";
            for (std::size_t i = 0; i < raw->size(); ++i) {
                if (i != 0) array += ',';
                array += (*raw)[i];
            }
            array += ']';
            auto parsed = parseInputs(array);
            if (!parsed) return err(ErrorCode::InvalidArgument, parsed.error().message);
            inputs = std::move(*parsed);
        }

        if (action == "enqueue") {
            auto profile_result = profileFromMembers(*members);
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
            auto id = g_job_queue->enqueueJob(inputs, profile, output_dir);
            if (!id) return std::unexpected(id.error());
            for (const auto& input : inputs) allowMedia(input);
            syncQueueFromEngine();
            return std::format("\"enqueued\":true,\"jobId\":\"{}\"", *id);
        }

        const auto raw_id = rtx::json::memberString(*members, "jobId", "");
        if (!raw_id) return err(ErrorCode::InvalidArgument, "jobId must be a string");
        const auto id = parseJobId(*raw_id);
        if (!id) return err(ErrorCode::InvalidArgument, "jobId is required for update");
        const auto existing = g_job_queue->findJob(*id);
        if (!existing) return err(ErrorCode::NotFound, std::format("job not found: {}", *id));
        TranscodeProfile profile = std::get<TranscodeProfile>(*existing);
        if (rtx::json::findMember(*members, "profile") != nullptr) {
            auto profile_result = profileFromMembers(*members);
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
            for (const auto& input : *new_inputs) allowMedia(input);
        }
        auto updated = g_job_queue->updatePendingJob(*id, profile, new_inputs);
        if (!updated) return std::unexpected(updated.error());
        syncQueueFromEngine();
        return std::format("\"updated\":true,\"jobId\":\"{}\"", *id);
    }

    if (action == "remove" || action == "move" || action == "retry") {
        const auto raw_id = rtx::json::memberString(*members, "jobId", "");
        if (!raw_id) return err(ErrorCode::InvalidArgument, "jobId must be a string");
        const auto id = parseJobId(*raw_id);
        if (action == "remove") {
            if (!id) return err(ErrorCode::InvalidArgument, "jobId is required for remove");
            auto removed = g_job_queue->removeJob(*id);
            if (!removed) return std::unexpected(removed.error());
            syncQueueFromEngine();
            return std::format("\"removed\":true,\"jobId\":\"{}\"", *id);
        }
        if (action == "move") {
            if (!id) return err(ErrorCode::InvalidArgument, "jobId is required for move");
            const auto delta = rtx::json::memberInt(*members, "delta", 0);
            if (!delta) return err(ErrorCode::InvalidArgument, "delta must be an integer");
            auto moved = g_job_queue->moveJob(*id, *delta);
            if (!moved) return std::unexpected(moved.error());
            syncQueueFromEngine();
            return std::format("\"moved\":true,\"jobId\":\"{}\"", *id);
        }
        std::size_t retried = 0;
        if (id) {
            auto result = g_job_queue->retryJob(*id);
            if (!result) return std::unexpected(result.error());
            retried = 1;
        } else {
            for (const auto& queued : g_job_queue->snapshotJobs()) {
                const JobStatus queued_status = encoderJobStatus(queued);
                if (queued_status != JobStatus::Failed && queued_status != JobStatus::Cancelled) {
                    continue;
                }
                auto result = g_job_queue->retryJob(encoderJobId(queued));
                if (result) ++retried;
            }
        }
        syncQueueFromEngine();
        return std::format("\"retried\":{}", retried);
    }

    if (action == "clear") {
        const auto completed_only = rtx::json::memberBool(*members, "completedOnly", true);
        if (!completed_only) return err(ErrorCode::InvalidArgument, "completedOnly must be a boolean");
        g_job_queue->clearNonRunningJobs(*completed_only);
        syncQueueFromEngine();
        return "\"cleared\":true";
    }

    if (action == "skip") {
        g_job_queue->skipCurrentJob();
        return "\"skipped\":true";
    }

    if (action == "stop" || action == "cancel") {
        g_job_queue->stopQueue(true);
        syncQueueFromEngine();
        return "\"cancelled\":true,\"stopped\":true";
    }

    if (action == "start") {
        if (g_job_queue->isWorkerRunning()) {
            return err(ErrorCode::State, "a job is already running");
        }
        const std::vector<EncoderJob> queued = g_job_queue->snapshotJobs();
        const bool has_pending =
            std::any_of(queued.begin(), queued.end(), [](const EncoderJob& entry) {
                return encoderJobStatus(entry) == JobStatus::Pending;
            });
        if (!has_pending) {
            auto profile_result = profileFromMembers(*members);
            if (!profile_result) return std::unexpected(profile_result.error());
            TranscodeProfile profile = std::move(*profile_result);
            if (profile.input.empty()) return err(ErrorCode::InvalidArgument, "profile.input is empty");
            if (profile.output.empty()) {
                profile.output = deriveOutputPath(profile.input, profile.codec);
                profile.auto_output = true;
            }
            auto valid = validateAndNormalizeProfile(profile, true);
            if (!valid) return err(ErrorCode::InvalidArgument, valid.error().toString());
            allowMedia(rtx::str::utf8ToPath(profile.input));
            std::filesystem::path output_dir;
            if (!profile.output.empty()) {
                output_dir = rtx::str::utf8ToPath(profile.output).parent_path();
            }
            auto id =
                g_job_queue->enqueueJob({rtx::str::utf8ToPath(profile.input)}, profile, output_dir);
            if (!id) return std::unexpected(id.error());
        }
        g_job_queue->startWorker();
        syncQueueFromEngine();
        return "\"started\":true";
    }

    return err(ErrorCode::InvalidArgument,
               "action must be one of: enqueue, update, remove, move, skip, retry, clear, start, stop, cancel");
}

// ---------------------------------------------------------------------------
// In-process player: PlaybackPipeline + MediaPlaybackSession in a jthread.
// ---------------------------------------------------------------------------

std::mutex g_player_control_mutex;
std::mutex g_player_mutex;
std::jthread g_player_thread;
std::atomic<bool> g_player_stop{false};
std::atomic<bool> g_player_running{false};
int g_player_exit_code = 0;
bool g_player_has_exit = false;
std::string g_player_error;
std::string g_player_input;
std::string g_player_gears = "{}";

constexpr const char* kPlayerOutputName = "cinertx_player_out.mp4";

std::filesystem::path playerOutputPath() { return tempDirectory() / kPlayerOutputName; }

void removePlayerOutput() {
    const std::filesystem::path path = playerOutputPath();
    std::error_code ec;
    std::filesystem::remove(path, ec);
    if (!ec) return;
    // Windows denies delete while a browser range response still holds the file open;
    // truncating gives the engine a clean start and leaves no stale bytes to serve.
    std::ofstream truncated(path, std::ios::binary | std::ios::trunc);
}

std::string playerStatusJson() {
    std::lock_guard<std::mutex> lock(g_player_mutex);
    const bool running = g_player_running.load();
    const std::string exit_code =
        (running || !g_player_has_exit) ? std::string("null") : std::to_string(g_player_exit_code);
    const std::filesystem::path output = playerOutputPath();
    std::error_code ec;
    const bool playable = std::filesystem::is_regular_file(output, ec) &&
                          std::filesystem::file_size(output, ec) > 0 && !ec;
    return std::format(
        "{{\"running\":{},\"exitCode\":{},\"error\":{},\"input\":{},\"gears\":{},\"output\":{}}}",
        running ? "true" : "false", exit_code, rtx::json::jsonQuoted(g_player_error),
        rtx::json::jsonQuoted(g_player_input), g_player_gears,
        playable ? rtx::json::jsonQuoted(rtx::str::pathToUtf8(output)) : std::string("\"\""));
}

void playerWorker(std::filesystem::path media, PlayerEnhancement gears, std::string output_path) {
    g_player_running.store(true);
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
        auto pipeline_result = PlaybackPipeline::create(info.value(), {}, gears, /*headless=*/true);
        if (!pipeline_result) {
            exit_code = 1;
            error = "playback pipeline unavailable: " + pipeline_result.error().toString();
            return;
        }
        auto pipeline = std::move(pipeline_result.value());
        pipeline->setOutput(std::filesystem::path(output_path));
        PlaybackOptions options = defaultPlaybackOptions();
        auto& [option_fps, option_speed, option_ahead, option_device, option_audio, option_null,
               option_gain] = options;
        (void)option_speed;
        (void)option_ahead;
        (void)option_device;
        (void)option_null;
        (void)option_gain;
        if (info.value().frame_rate.valid() && info.value().frame_rate.num > 0) {
            option_fps = info.value().frame_rate;
        }
        option_audio = false;
        auto session =
            MediaPlaybackSession::create(std::move(demuxer), info.value(), pipeline->sink(), options);
        if (!session) {
            exit_code = 1;
            error = "session create failed: " + session.error().toString();
            return;
        }
        pipeline->setHold([player = session.value().get()](bool on) { player->hold(on); });
        const uint32_t factor = PlaybackPipeline::interpolationFactor(gears, info.value());
        if (factor > 1u) {
            session.value()->setFrameInterpolation(factor, pipeline->interpolator());
        }
        const auto played = session.value()->play();
        if (!played) {
            exit_code = 1;
            error = "play failed: " + played.error().toString();
        }
        while (exit_code == 0 && !g_player_stop.load()) {
            const Error session_error = session.value()->lastError();
            if (session_error.code != ErrorCode::Ok) {
                exit_code = 1;
                error = session_error.toString();
                break;
            }
            // EOF (and a failed session) park the state machine in Ended; without
            // this the loop waits forever and closeOutput never finalizes the file.
            if (session.value()->state() == PlaybackState::Ended) break;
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
        std::lock_guard<std::mutex> lock(g_player_mutex);
        g_player_exit_code = exit_code;
        g_player_has_exit = true;
        g_player_error = error;
        g_player_running.store(false);
    }
}

void stopPlayerLocked() {
    g_player_stop.store(true);
    std::jthread old = std::move(g_player_thread);
    // `old` joins at the end of this scope, outside the player state mutex.
}

void stopPlayer() {
    std::lock_guard<std::mutex> lock(g_player_control_mutex);
    stopPlayerLocked();
}

Result<PlayerEnhancement> parsePlayerGears(std::string_view requested_json) {
    const std::string schema = exportPlayerSchemaJson();
    std::size_t pos = 0;
    const auto schema_members = rtx::json::scanObject(schema, pos);
    if (!schema_members) return err(ErrorCode::State, "player schema malformed");
    const auto* params_raw = rtx::json::findMember(*schema_members, "params");
    if (params_raw == nullptr) return err(ErrorCode::State, "player schema lacks params");
    std::size_t params_pos = 0;
    const auto params = rtx::json::scanArray(params_raw->second, params_pos);
    if (!params) return err(ErrorCode::State, "player schema params malformed");
    const std::string defaults = jsonMemberOr(schema, "defaults", "{}");

    std::vector<std::pair<std::string, std::string_view>> requested;
    if (!requested_json.empty() && requested_json != "null") {
        std::size_t request_pos = 0;
        const auto object = rtx::json::scanObject(requested_json, request_pos);
        if (!object) return err(ErrorCode::InvalidArgument, "gears must be a JSON object");
        requested = *object;
    }

    std::vector<std::string> known;
    for (const auto item : *params) {
        std::size_t item_pos = 0;
        const auto meta = rtx::json::scanObject(item, item_pos);
        if (!meta) return err(ErrorCode::State, "player schema param malformed");
        const auto key = rtx::json::memberString(*meta, "key", "");
        if (!key) return err(ErrorCode::State, "player schema param lacks key");
        known.push_back(*key);
    }
    for (const auto& [key, value] : requested) {
        (void)value;
        if (std::find(known.begin(), known.end(), key) == known.end()) {
            return err(ErrorCode::InvalidArgument, "unknown player gears: " + key);
        }
    }
    for (const auto item : *params) {
        std::size_t item_pos = 0;
        const auto meta = rtx::json::scanObject(item, item_pos);
        if (!meta) return err(ErrorCode::State, "player schema param malformed");
        const auto key = rtx::json::memberString(*meta, "key", "");
        const auto kind = rtx::json::memberString(*meta, "type", "");
        if (!key || !kind) return err(ErrorCode::State, "player schema param incomplete");
        std::string raw = jsonMemberOr(defaults, *key, "null");
        if (const auto* found = rtx::json::findMember(requested, *key)) raw = std::string(found->second);
        if (*kind == "enum") {
            const auto decoded = rtx::json::decodeString(raw);
            if (!decoded) return err(ErrorCode::InvalidArgument, *key + " must be a string");
            const auto options = rtx::json::memberArray(*meta, "options");
            if (!options) return err(ErrorCode::State, "player schema options malformed");
            std::string allowed_list;
            bool allowed = false;
            for (const auto option : *options) {
                const auto text = rtx::json::decodeString(option);
                if (!text) continue;
                if (!allowed_list.empty()) allowed_list += ", ";
                allowed_list += *text;
                if (*text == *decoded) allowed = true;
            }
            if (!allowed) {
                return err(ErrorCode::InvalidArgument, *key + " must be one of: " + allowed_list);
            }
        } else if (*kind == "int") {
            const auto number = rtx::str::parseInt<int>(raw);
            if (!number) return err(ErrorCode::InvalidArgument, *key + " must be an integer");
            const auto minimum = rtx::json::memberInt(*meta, "min", 0);
            const auto maximum = rtx::json::memberInt(*meta, "max", 0);
            if (!minimum || !maximum) return err(ErrorCode::State, "player schema range malformed");
            if (*number < *minimum || *number > *maximum) {
                return err(ErrorCode::InvalidArgument,
                           std::format("{} must be within {}..{}", *key, *minimum, *maximum));
            }
        }
    }

    const auto value_for = [&](std::string_view key) -> std::string {
        if (const auto* found = rtx::json::findMember(requested, key)) {
            if (const auto decoded = rtx::json::decodeString(found->second)) return *decoded;
            return std::string(found->second);
        }
        if (const auto decoded = rtx::json::decodeString(jsonMemberOr(defaults, key, "\"\""))) {
            return *decoded;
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

Result<void> playerStart(std::string_view body) {
    std::size_t pos = 0;
    const auto members = rtx::json::scanObject(body, pos);
    if (!members) return err(ErrorCode::InvalidArgument, "player payload must be a JSON object");
    const auto input = rtx::json::memberString(*members, "input", "");
    if (!input) return err(ErrorCode::InvalidArgument, "input must be a string");
    if (input->empty() || !std::filesystem::is_regular_file(rtx::str::utf8ToPath(*input))) {
        return err(ErrorCode::NotFound, "input not found: " + *input);
    }
    allowMedia(rtx::str::utf8ToPath(*input));
    std::string gears_json = "{}";
    if (const auto* raw_gears = rtx::json::findMember(*members, "gears")) {
        gears_json = std::string(raw_gears->second);
    }
    auto gears = parsePlayerGears(gears_json);
    if (!gears) return std::unexpected(gears.error());

    std::lock_guard<std::mutex> control(g_player_control_mutex);
    stopPlayerLocked();
    removePlayerOutput();
    {
        std::lock_guard<std::mutex> lock(g_player_mutex);
        g_player_stop.store(false);
        g_player_exit_code = 0;
        g_player_has_exit = false;
        g_player_error.clear();
        g_player_input = *input;
        g_player_gears = std::format(
            "{{\"interp\":\"{}\",\"interpFactor\":\"{}\",\"rifeEngine\":{}}}",
            playerInterpToken(gears->interp), gears->interp_factor,
            rtx::json::jsonQuoted(rtx::str::pathToUtf8(gears->rife_engine)));
    }
    const std::filesystem::path media = rtx::str::utf8ToPath(*input);
    const std::string output = rtx::str::pathToUtf8(playerOutputPath());
    g_player_thread =
        std::jthread([media, gears = *gears, output] { playerWorker(media, gears, output); });
    return {};
}

// ---------------------------------------------------------------------------
// Probe: the same document `--probe --json` prints, computed in-process.
// ---------------------------------------------------------------------------

void handleProbe(std::uintptr_t client) {
    bool available = false;
    std::string detail;
    std::string probe_text;
    {
        const cli::ShimProbeResult probe = cli::probeShim();
        const auto& [loaded, path, error, abi_version, result, diagnostics] = probe;
        (void)path;
        (void)abi_version;
        (void)diagnostics;
        if (loaded && result == RTX_OK) {
            available = true;
            probe_text = cli::formatCombinedProbeJson(probe);
        } else {
            detail = std::format("--probe exit {}: {}", loaded ? 5 : 4, error);
        }
    }
    std::string result_json;
    if (available) {
        result_json = "{\"available\":true,\"exitCode\":0,\"probe\":" +
                      std::string(rtx::str::trimAscii(probe_text)) + "}";
    } else {
        result_json =
            std::format("{{\"available\":false,\"error\":{}}}", rtx::json::jsonQuoted(detail));
    }
    house([&](std::string& runtime) { jsonSetMember(runtime, "probe", result_json); }, true, true);
    sendJson(client, "{\"ok\":true,\"result\":" + result_json + "}");
}

// ---------------------------------------------------------------------------
// SSE.
// ---------------------------------------------------------------------------

bool sendSseEvent(std::uintptr_t client, std::string_view event) {
    return sendAll(client, "data: " + std::string(event) + "\n\n");
}

void serveEvents(std::uintptr_t client) {
    auto queue = std::make_shared<std::deque<std::string>>();
    {
        std::lock_guard<std::mutex> lock(g_bus_mutex);
        g_bus_clients.push_back(queue);
    }
    const auto unregister = [&] {
        std::lock_guard<std::mutex> lock(g_bus_mutex);
        std::erase(g_bus_clients, queue);
    };
    const std::string head =
        "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream; charset=utf-8\r\n"
        "Cache-Control: no-store\r\nConnection: close\r\n\r\n";
    if (!sendAll(client, head)) {
        unregister();
        return;
    }
    const std::string hello = compactJson(
        "{\"type\":\"hello\",\"state\":" + sectionsJson(stateSnapshot()) +
        ",\"runtime\":" + runtimeSnapshot() + "}");
    if (!sendSseEvent(client, hello)) {
        unregister();
        return;
    }
    bool active = true;
    while (active && !g_shutdown.load()) {
        std::deque<std::string> pending;
        {
            std::unique_lock<std::mutex> lock(g_bus_mutex);
            g_bus_cv.wait_for(lock, std::chrono::milliseconds(250),
                              [&] { return !queue->empty() || g_shutdown.load(); });
            if (g_shutdown.load()) break;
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

std::mutex g_socket_mutex;
std::uintptr_t g_listen_socket = kInvalidSocket;
std::vector<std::uintptr_t> g_client_sockets;
std::mutex g_connection_mutex;
std::deque<std::pair<std::jthread, std::shared_ptr<std::atomic<bool>>>> g_connections;

void unregisterSocket(std::uintptr_t client) {
    std::lock_guard<std::mutex> lock(g_socket_mutex);
    const auto found = std::find(g_client_sockets.begin(), g_client_sockets.end(), client);
    if (found != g_client_sockets.end()) g_client_sockets.erase(found);
}

void servePreview(std::uintptr_t client) {
    const std::filesystem::path temp = tempDirectory();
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

void handlePutState(std::uintptr_t client, std::string_view body) {
    std::size_t pos = 0;
    const auto members = rtx::json::scanObject(body, pos);
    if (!members) {
        sendError(client, 400, "state payload must be a JSON object");
        return;
    }
    for (const auto& [key, value] : *members) {
        (void)value;
        if (key == "queue" || key == "runtime") {
            sendError(client, 400, "section '" + key + "' is server-owned");
            return;
        }
    }
    constexpr std::array<std::string_view, 5> kOwned{"ui", "profile", "engine", "player", "nle"};
    for (const std::string_view section : kOwned) {
        const auto* member = rtx::json::findMember(*members, section);
        if (member != nullptr && !jsonIsObject(member->second)) {
            sendError(client, 400, std::format("section '{}' must be an object", section));
            return;
        }
    }
    const bool saved = stateMutate([&](std::string& doc) {
        for (const std::string_view section : kOwned) {
            if (const auto* member = rtx::json::findMember(*members, section)) {
                jsonSetMember(doc, section, member->second);
            }
        }
    });
    if (!saved) {
        sendError(client, 500, "failed to persist state document");
        return;
    }
    sendJson(client, "{\"ok\":true}");
}

void handleJob(std::uintptr_t client, std::string_view body) {
    auto result = jobAction(body);
    if (!result) {
        sendError(client, httpStatusFor(result.error().code), result.error().message);
        return;
    }
    sendJson(client, "{\"ok\":true," + *result + "}");
}

void handlePlayerStart(std::uintptr_t client, std::string_view body) {
    auto result = playerStart(body);
    if (!result) {
        sendError(client, httpStatusFor(result.error().code), result.error().message);
        return;
    }
    sendJson(client, "{\"ok\":true," + playerStatusJson().substr(1));
}

void handleAuthorizeMedia(std::uintptr_t client, std::string_view body) {
    std::size_t pos = 0;
    const auto members = rtx::json::scanObject(body, pos);
    if (!members) {
        sendError(client, 400, "media payload must be a JSON object");
        return;
    }
    const auto raw = rtx::json::memberString(*members, "path", "");
    if (!raw) {
        sendError(client, 400, "path must be a string");
        return;
    }
    std::error_code ec;
    const std::filesystem::path path = rtx::str::utf8ToPath(*raw);
    if (raw->empty() || !std::filesystem::is_regular_file(path, ec)) {
        sendError(client, 404, "media not found: " + *raw);
        return;
    }
    allowMedia(path);
    sendJson(client, "{\"ok\":true}");
}

void handleConnection(std::uintptr_t client) {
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
            sendJson(client, stateSnapshot());
        } else if (method == "GET" && route == "/api/state") {
            std::string doc = stateSnapshot();
            jsonSetMember(doc, "runtime", runtimeSnapshot());
            sendJson(client, "{\"ok\":true,\"state\":" + doc + "}");
        } else if (method == "PUT" && route == "/api/state") {
            handlePutState(client, body);
        } else if (method == "GET" && route == "/api/schema") {
            const std::string schema = exportSchemaJson();
            sendJson(client, "{\"ok\":true," + schema.substr(schema.find('{') + 1));
        } else if (method == "GET" && route == "/api/events") {
            serveEvents(client);
        } else if (method == "GET" && route == "/api/fs") {
            auto listing = listDirectory(queryValue(target, "path"));
            if (!listing) {
                sendError(client, httpStatusFor(listing.error().code), listing.error().message);
            } else {
                sendJson(client, "{\"ok\":true," + listing->substr(1));
            }
        } else if (method == "GET" && route == "/api/media") {
            serveMedia(client, queryValue(target, "path"), headers);
        } else if (method == "POST" && route == "/api/media/authorize") {
            handleAuthorizeMedia(client, body);
        } else if (method == "GET" &&
                   route == "/api/v1/stream/latest_frame.jpg") {
            servePreview(client);
        } else if (method == "GET" && route == "/api/player/status") {
            sendJson(client, "{\"ok\":true," + playerStatusJson().substr(1));
        } else if (method == "POST" && route == "/api/player/start") {
            handlePlayerStart(client, body);
        } else if (method == "POST" && route == "/api/player/stop") {
            stopPlayer();
            removePlayerOutput();
            sendJson(client, "{\"ok\":true," + playerStatusJson().substr(1));
        } else if (method == "POST" && route == "/api/probe") {
            handleProbe(client);
        } else if (method == "POST" && route == "/api/job") {
            handleJob(client, body);
        } else {
            sendError(client, 404, "unknown route " + route);
        }
    }
    unregisterSocket(client);
    (void)rtx::sys::wsClosesocket(client);
}

BOOL WINAPI consoleCtrlHandler(DWORD event) {
    if (event != CTRL_C_EVENT && event != CTRL_BREAK_EVENT) return FALSE;
    g_shutdown.store(true);
    {
        std::lock_guard<std::mutex> lock(g_socket_mutex);
        if (g_listen_socket != kInvalidSocket) {
            (void)rtx::sys::wsClosesocket(g_listen_socket);
            g_listen_socket = kInvalidSocket;
        }
        for (const auto client : g_client_sockets) {
            (void)rtx::sys::wsShutdown(client, SD_BOTH);
        }
    }
    g_bus_cv.notify_all();
    return TRUE;
}

bool validateWebSchema(std::string& problem) {
    const std::string schema = exportSchemaJson();
    std::size_t pos = 0;
    const auto members = rtx::json::scanObject(schema, pos);
    if (!members) {
        problem = "schema is not a JSON object";
        return false;
    }
    const auto* params = rtx::json::findMember(*members, "params");
    if (params == nullptr || params->second.empty() || params->second == "[]") {
        problem = "schema lacks params";
        return false;
    }
    if (rtx::json::findMember(*members, "i18n") == nullptr) {
        problem = "schema lacks i18n";
        return false;
    }
    const auto* player = rtx::json::findMember(*members, "player");
    if (player == nullptr) {
        problem = "schema lacks player params";
        return false;
    }
    std::size_t player_pos = 0;
    const auto player_members = rtx::json::scanObject(player->second, player_pos);
    if (!player_members) {
        problem = "schema player is not an object";
        return false;
    }
    const auto* player_params = rtx::json::findMember(*player_members, "params");
    if (player_params == nullptr || player_params->second.empty()) {
        problem = "schema lacks player params";
        return false;
    }
    return true;
}

void seedRuntime() {
    std::string runtime = defaultRuntimeJson();
    const std::string doc = stateSnapshot();
    if (const auto stored = jsonMember(doc, "runtime")) {
        if (jsonIsObject(*stored)) {
            for (const std::string_view key : {"probe", "engine", "job"}) {
                const auto patch = jsonMember(*stored, key);
                if (!patch) continue;
                const auto base = jsonMember(runtime, key);
                if (base && jsonIsObject(*base) && jsonIsObject(*patch)) {
                    std::string nested(*base);
                    mergeJsonObject(nested, *patch);
                    jsonSetMember(runtime, key, nested);
                } else {
                    jsonSetMember(runtime, key, *patch);
                }
            }
        }
    }
    // A "running" job cannot survive a process restart: the queue is empty at
    // startup, and the UI disables its start button while the status says running.
    if (jsonStringOr(jsonMemberOr(runtime, "job", job0Json()), "status") == "running") {
        jsonSetMember(runtime, "job", job0Json());
    }
    {
        std::lock_guard<std::mutex> lock(g_runtime_mutex);
        g_runtime_doc = runtime;
    }
}

void seedEngineInfo() {
    std::wstring buffer(MAX_PATH, L'\0');
    DWORD length = 0;
    for (;;) {
        length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length == 0 || length < buffer.size()) break;
        buffer.resize(buffer.size() * 2);
    }
    const std::string exe =
        length > 0 ? rtx::str::wideToUtf8(std::wstring_view(buffer.data(), length)) : std::string();
    const std::string engine =
        std::format("{{\"found\":true,\"resolved\":{},\"version\":{}}}",
                    rtx::json::jsonQuoted(exe),
                    rtx::json::jsonQuoted(std::format("CineRTX {}", RTX_VERSION_STRING)));
    house([&](std::string& runtime) { jsonSetMember(runtime, "engine", engine); });
}

void restorePendingJobs() {
    const std::string doc = stateSnapshot();
    const auto queue = jsonMember(doc, "queue");
    if (!queue) return;
    std::size_t pos = 0;
    const auto items = rtx::json::scanArray(*queue, pos);
    if (!items) return;
    for (const auto item : *items) {
        if (jsonStringOr(item, "status") != "pending") continue;
        std::vector<std::filesystem::path> inputs;
        if (const auto raw = jsonMember(item, "inputs")) {
            auto parsed = parseInputs(*raw);
            if (parsed) inputs = std::move(*parsed);
        }
        if (inputs.empty()) {
            const std::string single = jsonStringOr(item, "input");
            if (!single.empty()) inputs.push_back(rtx::str::utf8ToPath(single));
        }
        if (inputs.empty()) continue;
        TranscodeProfile profile{};
        if (const auto raw_profile = jsonMember(item, "profile")) {
            auto parsed = parseProfileFromJson(*raw_profile);
            if (!parsed) {
                rtx::logWarn("webui: dropping pending job with invalid profile: " +
                             parsed.error().toString());
                continue;
            }
            profile = std::move(*parsed);
        }
        profile.input = rtx::str::pathToUtf8(inputs.front());
        if (profile.output.empty()) profile.output = deriveOutputPath(profile.input, profile.codec);
        const auto valid = validateAndNormalizeProfile(profile, true);
        if (!valid) {
            rtx::logWarn("webui: dropping pending job with invalid profile: " +
                         valid.error().toString());
            continue;
        }
        const std::filesystem::path output_dir = rtx::str::utf8ToPath(profile.output).parent_path();
        (void)g_job_queue->enqueueJob(inputs, profile, output_dir);
        for (const auto& input : inputs) allowMedia(input);
    }
    syncQueueFromEngine();
}

}  // namespace

int runWebUiServer(int port, const std::filesystem::path& state_path) {
    std::error_code ec;
    g_state_path = std::filesystem::absolute(state_path, ec);
    if (ec) g_state_path = state_path;
    {
        std::ifstream probe(g_state_path);
        if (!probe) {
            std::cerr << "FATAL: state document not found at "
                      << rtx::str::pathToUtf8(g_state_path) << "\n";
            return 2;
        }
    }
    g_state_doc = readWholeFile(g_state_path);
    if (!jsonIsObject(g_state_doc)) {
        std::cerr << "FATAL: state document must hold a JSON object\n";
        return 2;
    }
    try {
        g_temp_dir = std::filesystem::temp_directory_path();
    } catch (const std::exception& error) {
        std::cerr << "FATAL: temp directory unavailable: " << error.what() << "\n";
        return 2;
    }

    std::string schema_problem;
    if (!validateWebSchema(schema_problem)) {
        std::cerr << "FATAL: engine schema unavailable: " << schema_problem << "\n";
        return 2;
    }
    seedRuntime();
    seedEngineInfo();

    g_job_queue = std::make_unique<EncoderJobQueue>();
    g_job_queue->setEventCallback(applyJobEvent);
    restorePendingJobs();

    WSADATA wsa{};
    if (rtx::sys::wsaStartup(MAKEWORD(2, 2), &wsa) != 0) {
        std::cerr << "FATAL: Winsock startup failed\n";
        return 2;
    }
    const std::uintptr_t listen_socket = rtx::sys::wsSocket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listen_socket == kInvalidSocket) {
        std::cerr << "FATAL: socket creation failed\n";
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
        (void)rtx::sys::wsaCleanup();
        return 2;
    }
    if (rtx::sys::wsListen(listen_socket, SOMAXCONN) != 0) {
        std::cerr << std::format("FATAL: listen 127.0.0.1:{} failed\n", port);
        (void)rtx::sys::wsClosesocket(listen_socket);
        (void)rtx::sys::wsaCleanup();
        return 2;
    }
    {
        std::lock_guard<std::mutex> lock(g_socket_mutex);
        g_listen_socket = listen_socket;
    }
    ::SetConsoleCtrlHandler(consoleCtrlHandler, TRUE);
    std::cout << std::format("CineRTX WebUI -> http://127.0.0.1:{}/  state={}\n", port,
                            rtx::str::pathToUtf8(g_state_path))
              << std::flush;

    for (;;) {
        const std::uintptr_t client = rtx::sys::wsAccept(listen_socket, nullptr, nullptr);
        if (g_shutdown.load()) break;
        if (client == kInvalidSocket) break;
        {
            std::lock_guard<std::mutex> lock(g_socket_mutex);
            g_client_sockets.push_back(client);
        }
        auto done = std::make_shared<std::atomic<bool>>(false);
        std::jthread worker([client, done] {
            handleConnection(client);
            done->store(true);
        });
        {
            std::lock_guard<std::mutex> lock(g_connection_mutex);
            std::erase_if(g_connections, [](const auto& entry) { return entry.second->load(); });
            g_connections.emplace_back(std::move(worker), std::move(done));
        }
    }

    g_shutdown.store(true);
    {
        std::lock_guard<std::mutex> lock(g_job_control_mutex);
        g_job_queue->stopQueue(true);
    }
    stopPlayer();
    {
        std::lock_guard<std::mutex> lock(g_socket_mutex);
        if (g_listen_socket != kInvalidSocket) {
            (void)rtx::sys::wsClosesocket(g_listen_socket);
            g_listen_socket = kInvalidSocket;
        }
        for (const auto client : g_client_sockets) {
            (void)rtx::sys::wsShutdown(client, SD_BOTH);
        }
    }
    g_bus_cv.notify_all();
    {
        std::lock_guard<std::mutex> lock(g_connection_mutex);
        g_connections.clear();
    }
    g_job_queue.reset();
    (void)rtx::sys::wsaCleanup();
    return 0;
}

}  // namespace rtx::web
