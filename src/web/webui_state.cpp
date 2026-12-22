// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors
//
// State document, runtime document, media allowlist and filesystem listing.

#include "webui_internal.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "rtx/json.h"
#include "rtx/logger.h"
#include "rtx/param_schema.h"
#include "rtx/string_utils.h"

namespace rtx::web {

constexpr std::size_t kMaxEvents = 512;
constexpr std::size_t kMaxDirectoryEntries = 2000;
constexpr auto kRuntimePublishInterval = std::chrono::milliseconds(250);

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
                 std::move_only_function<void(rtx::json::Json&)> fn, bool persist) {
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
                         std::string_view fallback) {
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
void house(WebUiServer& server, std::move_only_function<void(rtx::json::Json&)> fn, bool force,
           bool persist) {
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

// Adds the derived pipeline plan to an outgoing state view. The plan is a
// projection of the stored profile; it is never written back to the document.
void attachPipelinePlan(rtx::json::Json& doc, LanguageState& language) {
    const auto profile = parseProfileFromJson(rtx::json::dumpJson(doc).value_or("{}"), language);
    if (!profile) return;
    auto plan = rtx::json::parseJson(pipelinePlanDocument(*profile));
    if (!plan) return;
    doc["pipelinePlan"] = std::move(*plan);
}

rtx::json::Json outgoingState(WebUiServer& server) {
    rtx::json::Json state = sectionsJson(stateSnapshot(stateOf(server)));
    attachPipelinePlan(state, languageOf(server));
    return state;
}

void publishStateFile(WebUiServer& server) {
    publishEvent(busOf(server),
                 rtx::json::Json{{"type", "state-file"}, {"state", outgoingState(server)}});
}

// ---------------------------------------------------------------------------
// Filesystem browsing and media streaming (read-only).

// ---------------------------------------------------------------------------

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
    if (ext == ".ts" || ext == ".m2ts") return "video/mp2t";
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

}  // namespace rtx::web
