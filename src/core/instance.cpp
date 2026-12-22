// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors
//
// Single-instance arbitration and the local control pipe. The instance owns
// the named mutex for its whole lifetime; every later launch is a connector
// that asks the instance over the pipe. All jobs of the process enter the one
// EncoderJobQueue, which is also the GPU gate: its worker pool runs one job at
// a time by default, so a new task waits instead of competing for VRAM.

#include "rtx/instance.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <format>
#include <string>
#include <vector>

#include "rtx/job_queue.h"
#include "rtx/logger.h"
#include "rtx/param_schema.h"
#include "rtx/string_utils.h"

namespace rtx::instance {
namespace {

constexpr DWORD kPipeBufferBytes = 64u * 1024u;
constexpr std::size_t kMaxLineBytes = 4u * 1024u * 1024u;
constexpr auto kPollInterval = std::chrono::milliseconds(100);
constexpr auto kProgressInterval = std::chrono::milliseconds(100);
constexpr auto kWaitNoticeDelay = std::chrono::milliseconds(300);

// The pipe must answer only its owner: an owner-only DACL from SDDL. advapi32
// is a dynamic-load boundary (SPEC §4.3), so the one entry point needed here is
// resolved at run time and never enters the static IAT.
bool makeOwnerOnlySecurity(SECURITY_ATTRIBUTES& attributes,
                           std::unique_ptr<void, rtx::FnDeleter<&LocalFree>>& descriptor) {
    HMODULE advapi = GetModuleHandleW(L"advapi32.dll");
    rtx::UniqueModule loaded;
    if (advapi == nullptr) {
        advapi = LoadLibraryW(L"advapi32.dll");
        if (advapi == nullptr) return false;
        loaded.reset(advapi);
    }
    // The optional size out-parameter still occupies its register slot, so the
    // pointer type must spell out all four parameters and pass nullptr for it.
    using Fn = BOOL(WINAPI*)(LPCWSTR, DWORD, PSECURITY_DESCRIPTOR*, PULONG);
    const auto convert = reinterpret_cast<Fn>(
        reinterpret_cast<void*>(GetProcAddress(advapi, "ConvertStringSecurityDescriptorToSecurityDescriptorW")));
    if (convert == nullptr) return false;
    PSECURITY_DESCRIPTOR raw = nullptr;
    // Protected DACL granting generic access to the owner rights SID only.
    if (!convert(L"D:P(A;;GA;;;OW)", 1 /* SDDL_REVISION_1 */, &raw, nullptr)) return false;
    descriptor.reset(raw);
    attributes.nLength = sizeof(attributes);
    attributes.lpSecurityDescriptor = raw;
    attributes.bInheritHandle = FALSE;
    return true;
}

std::optional<std::string> readRequestLine(HANDLE pipe) {
    std::string line;
    std::array<char, 512> buffer{};
    for (;;) {
        DWORD read = 0;
        if (!ReadFile(pipe, buffer.data(), static_cast<DWORD>(buffer.size()), &read, nullptr) ||
            read == 0) {
            break;
        }
        const std::string_view chunk(buffer.data(), read);
        const std::size_t newline = chunk.find('\n');
        if (newline != std::string_view::npos) {
            line.append(chunk.substr(0, newline));
            return line;
        }
        line.append(chunk);
        if (line.size() > kMaxLineBytes) return std::nullopt;
    }
    if (line.empty()) return std::nullopt;
    return line;
}

int finish(const Emit& emit, int exit_code, std::string error, std::string report = {}) {
    rtx::json::Json reply{{"event", "done"}, {"exitCode", exit_code}};
    if (!error.empty()) reply["error"] = std::move(error);
    if (!report.empty()) reply["report"] = std::move(report);
    (void)emit(reply);
    return exit_code;
}

// Cancels exactly this job: a pending one leaves the queue, a running one is
// skipped. Never cancels an unrelated job.
void cancelJob(EncoderJobQueue& queue, std::uint64_t job_id) {
    const Result<void> removed = queue.removeJob(job_id);
    if (!removed && removed.error().code == ErrorCode::State) queue.skipCurrentJob();
}

}  // namespace

std::string encodeLine(const rtx::json::Json& document) {
    return rtx::json::dumpJson(document).value_or("{\"ok\":false,\"error\":\"unserializable\"}");
}

std::optional<rtx::json::Json> decodeLine(std::string_view line) {
    const std::string_view trimmed = rtx::str::trimAscii(line);
    if (trimmed.empty()) return std::nullopt;
    auto parsed = rtx::json::parseJson(trimmed);
    if (!parsed || !parsed->is_object()) return std::nullopt;
    return std::move(*parsed);
}

std::optional<std::string> reuseWebUi(int running_port,
                                     const std::filesystem::path& running_state,
                                     std::string_view running_url, int port,
                                     const std::filesystem::path& state, std::string& error) {
    if (port == running_port && state == running_state) return std::string(running_url);
    error = std::format(
        "the WebUI is already running on port {} at {}; request the same port and state file "
        "or close it first",
        running_port, running_url);
    return std::nullopt;
}

rtx::UniqueHandle acquireMutex(std::wstring_view name) {
    const std::wstring mutex_name(name);
    HANDLE raw = CreateMutexW(nullptr, FALSE, mutex_name.c_str());
    if (raw == nullptr) return {};
    const DWORD wait = WaitForSingleObject(raw, 0);
    // Abandoned: the previous instance died without releasing it; ownership is
    // ours now.
    if (wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED) {
        return rtx::UniqueHandle(raw);
    }
    CloseHandle(raw);
    return {};
}

Pipe connectPipe(std::wstring_view name, std::chrono::milliseconds timeout) {
    Pipe pipe;
    const std::wstring pipe_name(name);
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    for (;;) {
        HANDLE raw = CreateFileW(pipe_name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                                 OPEN_EXISTING, 0, nullptr);
        if (raw != INVALID_HANDLE_VALUE) {
            pipe.first.reset(raw);
            break;
        }
        const DWORD error = GetLastError();
        // The instance takes the mutex before it creates the pipe, so a
        // connector can arrive first; a busy pipe means every instance is
        // occupied. Any other error is not worth retrying.
        if (error != ERROR_PIPE_BUSY && error != ERROR_FILE_NOT_FOUND) break;
        if (std::chrono::steady_clock::now() >= deadline) break;
        if (error == ERROR_PIPE_BUSY) {
            (void)WaitNamedPipeW(pipe_name.c_str(), 100);
        } else {
            std::this_thread::sleep_for(kPollInterval);
        }
    }
    return pipe;
}

bool sendLine(const rtx::UniqueHandle& pipe, std::string_view line) {
    if (!pipe) return false;
    std::string framed(line);
    framed.push_back('\n');
    DWORD written = 0;
    return WriteFile(pipe.get(), framed.data(), static_cast<DWORD>(framed.size()), &written,
                     nullptr) != 0;
}

std::optional<std::string> readLine(Pipe& pipe) {
    auto& [handle, buffered] = pipe;
    if (!handle) return std::nullopt;
    for (;;) {
        if (const std::size_t newline = buffered.find('\n'); newline != std::string::npos) {
            std::string line = buffered.substr(0, newline);
            buffered.erase(0, newline + 1);
            return line;
        }
        std::array<char, 4096> chunk{};
        DWORD read = 0;
        if (!ReadFile(handle.get(), chunk.data(), static_cast<DWORD>(chunk.size()), &read,
                      nullptr) ||
            read == 0) {
            if (buffered.empty()) return std::nullopt;
            std::string line = std::move(buffered);
            buffered.clear();
            return line;
        }
        buffered.append(chunk.data(), read);
    }
}

bool serve(std::wstring_view name, Handler handler, std::stop_token stop) {
    const std::wstring pipe_name(name);
    std::vector<std::thread> workers;
    bool established = true;
    while (!stop.stop_requested()) {
        SECURITY_ATTRIBUTES attributes{};
        std::unique_ptr<void, rtx::FnDeleter<&LocalFree>> descriptor;
        if (!makeOwnerOnlySecurity(attributes, descriptor)) {
            // Never fall back to the default DACL: a control pipe that accepts
            // other users' requests is worse than no pipe at all.
            established = false;
            break;
        }
        HANDLE raw = CreateNamedPipeW(
            pipe_name.c_str(), PIPE_ACCESS_DUPLEX,
            PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
            PIPE_UNLIMITED_INSTANCES, kPipeBufferBytes, kPipeBufferBytes, 0, &attributes);
        if (raw == INVALID_HANDLE_VALUE) {
            established = false;
            break;
        }
        rtx::UniqueHandle pipe(raw);
        const BOOL connected = ConnectNamedPipe(pipe.get(), nullptr)
                                   ? TRUE
                                   : (GetLastError() == ERROR_PIPE_CONNECTED);
        if (stop.stop_requested()) break;
        if (!connected) continue;
        workers.emplace_back([connection = std::move(pipe), handler, stop]() mutable {
            const std::optional<std::string> request_text = readRequestLine(connection.get());
            const std::optional<rtx::json::Json> request =
                request_text ? decodeLine(*request_text) : std::nullopt;
            if (request) {
                const Emit emit = [&connection](const rtx::json::Json& document) {
                    std::string line = encodeLine(document);
                    line.push_back('\n');
                    DWORD written = 0;
                    return WriteFile(connection.get(), line.data(),
                                     static_cast<DWORD>(line.size()), &written, nullptr) != 0;
                };
                handler(*request, emit, stop);
            }
            (void)FlushFileBuffers(connection.get());
            (void)DisconnectNamedPipe(connection.get());
        });
    }
    for (auto& worker : workers) {
        if (worker.joinable()) worker.join();
    }
    return established;
}

void stopServer(std::jthread& server, std::wstring_view name) {
    if (!server.joinable()) return;
    server.request_stop();
    // A throwaway connection completes a blocked ConnectNamedPipe; the accept
    // loop then sees the stop request and exits. Repeat while an instance is
    // still listening, bounded so a dead loop cannot spin forever. Each attempt
    // uses a short timeout: the connector's 5 s budget would only delay closing.
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (std::chrono::steady_clock::now() < deadline) {
        Pipe wake = connectPipe(name, std::chrono::milliseconds(250));
        if (!wake.first) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    server.join();
}

int runQueuedTranscode(EncoderJobQueue& queue, LanguageState& language,
                       const rtx::json::Json& request, const Emit& emit,
                       std::stop_token stop) {
    const auto profile_member = request.find("profile");
    if (profile_member == request.end() || !profile_member->is_object()) {
        return finish(emit, 2, "transcode request lacks a profile");
    }
    const std::string profile_text = rtx::json::dumpJson(*profile_member).value_or("{}");
    auto parsed = parseProfileFromJson(profile_text, language);
    if (!parsed) return finish(emit, 2, parsed.error().toString());
    TranscodeProfile profile = std::move(*parsed);
    std::vector<std::filesystem::path> inputs;
    if (const auto found = request.find("inputs"); found != request.end() && found->is_array()) {
        for (const auto& item : *found) {
            if (item.is_string()) inputs.push_back(rtx::str::utf8ToPath(item.get<std::string>()));
        }
    }
    if (inputs.empty() && !profile.input.empty()) {
        inputs.push_back(rtx::str::utf8ToPath(profile.input));
    }
    if (inputs.empty()) return finish(emit, 2, "transcode request has no input file");
    profile.input = rtx::str::pathToUtf8(inputs.front());
    if (profile.output.empty()) {
        profile.output = deriveOutputPath(profile.input, profile.codec);
        profile.auto_output = true;
    }
    if (auto valid = validateAndNormalizeProfile(profile, /*require_io_paths=*/true); !valid) {
        return finish(emit, 2, valid.error().toString());
    }
    const std::filesystem::path output_dir = rtx::str::utf8ToPath(profile.output).parent_path();
    auto enqueued = queue.enqueueJob(inputs, profile, output_dir);
    if (!enqueued) return finish(emit, 2, enqueued.error().toString());
    const std::uint64_t job_id = *enqueued;
    queue.startWorker();
    if (!emit(rtx::json::Json{{"event", "queued"}, {"jobId", std::format("{}", job_id)}})) {
        cancelJob(queue, job_id);
        return 130;
    }
    const auto submitted = std::chrono::steady_clock::now();
    auto last_emit = submitted - std::chrono::seconds(1);
    bool wait_announced = false;
    for (;;) {
        if (stop.stop_requested()) {
            // The instance is going away: cancel this job instead of holding
            // the shutdown open for a full transcode.
            cancelJob(queue, job_id);
            return finish(emit, 130, "the instance is shutting down");
        }
        const std::optional<EncoderJob> job = queue.findJob(job_id);
        if (!job) return finish(emit, 1, "submitted job disappeared from the queue");
        // EncoderJob is the standard tuple (include/rtx/job_queue.h); read only
        // the members this loop needs instead of binding all sixteen.
        const JobStatus status = rtx::encoderJobStatus(*job);
        const double total_pct = std::get<9>(*job);
        const double fps = std::get<10>(*job);
        const std::string& error = std::get<12>(*job);
        const std::vector<HwTranscodeReport>& reports = std::get<13>(*job);
        const std::uint64_t task_frames = std::get<14>(*job);
        const std::uint64_t task_total = std::get<15>(*job);
        if (status == JobStatus::Pending) {
            if (!wait_announced &&
                std::chrono::steady_clock::now() - submitted >= kWaitNoticeDelay) {
                wait_announced = true;
                if (!emit(rtx::json::Json{{"event", "waiting"}})) {
                    cancelJob(queue, job_id);
                    return 130;
                }
            }
        } else if (status == JobStatus::Running) {
            const auto now = std::chrono::steady_clock::now();
            if (now - last_emit >= kProgressInterval) {
                last_emit = now;
                if (!emit(rtx::json::Json{{"event", "progress"}, {"pct", total_pct},
                                          {"frames", task_frames}, {"total", task_total},
                                          {"fps", fps}})) {
                    cancelJob(queue, job_id);
                    return 130;
                }
            }
        } else if (status == JobStatus::Completed) {
            return finish(emit, 0, {}, reports.empty() ? std::string() : reports.back().toJson());
        } else if (status == JobStatus::Failed) {
            return finish(emit, 1, error);
        } else {
            return finish(emit, 130, error.empty() ? "cancelled" : error);
        }
        std::this_thread::sleep_for(kPollInterval);
    }
}

void handleRequest(const rtx::json::Json& request, const Emit& emit, EncoderJobQueue& queue,
                   LanguageState& language,
                   const std::function<bool(const std::optional<std::filesystem::path>&)>& activate,
                   const std::function<std::optional<std::string>(int, const std::filesystem::path&,
                                                                 std::string&)>& webui,
                   std::stop_token stop) {
    const std::string op = request.value("op", std::string());
    if (op == "activate") {
        const bool window = activate ? activate(std::nullopt) : false;
        (void)emit(rtx::json::Json{{"ok", true}, {"window", window}});
    } else if (op == "open") {
        std::filesystem::path path;
        if (const auto found = request.find("path"); found != request.end() && found->is_string()) {
            path = rtx::str::utf8ToPath(found->get<std::string>());
        }
        const bool window = !path.empty() && activate && activate(path);
        (void)emit(rtx::json::Json{{"ok", window}, {"window", window}});
    } else if (op == "webui") {
        const int port = request.value("port", 8787);
        std::filesystem::path state;
        if (const auto found = request.find("state");
            found != request.end() && found->is_string()) {
            state = rtx::str::utf8ToPath(found->get<std::string>());
        }
        std::string error;
        const std::optional<std::string> url = webui ? webui(port, state, error) : std::nullopt;
        if (url) {
            (void)emit(rtx::json::Json{{"ok", true}, {"url", *url}});
        } else {
            (void)emit(rtx::json::Json{
                {"ok", false},
                {"error", error.empty() ? "the WebUI could not be started" : error}});
        }
    } else if (op == "transcode") {
        (void)runQueuedTranscode(queue, language, request, emit, stop);
    } else if (op == "cancel") {
        queue.skipCurrentJob();
        (void)emit(rtx::json::Json{{"ok", true}});
    } else if (op == "ping") {
        (void)emit(rtx::json::Json{{"ok", true}});
    } else {
        (void)emit(rtx::json::Json{{"ok", false}, {"error", "unknown op: " + op}});
    }
}

}  // namespace rtx::instance
