// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors
//
// D-3 integration test: boots the real CineRTX.exe --webui service on a loopback
// port and verifies the HTTP contract over a raw socket (no extra linkage).

#include "test_framework.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include "rtx/instance.h"
#include "rtx/json.h"
#include "rtx/sys_dynload.h"

namespace {

std::uintptr_t connectRaw(std::uint16_t port) {
    const std::uintptr_t socket = rtx::sys::wsSocket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (socket == static_cast<std::uintptr_t>(INVALID_SOCKET)) return socket;
    sockaddr_in address{};
    address.sin_family = AF_INET;
    // Byte-order literals avoid htons/htonl; the test binary keeps its dynamic
    // ws2_32 loading even though CineRTX.exe may import ws2_32 statically.
    address.sin_port = static_cast<unsigned short>((port >> 8) | (port << 8));
    address.sin_addr.s_addr = 0x0100007Fu;  // 127.0.0.1
    if (rtx::sys::wsConnect(socket, &address, static_cast<int>(sizeof address)) != 0) {
        (void)rtx::sys::wsClosesocket(socket);
        return static_cast<std::uintptr_t>(INVALID_SOCKET);
    }
    return socket;
}

std::string httpRequest(std::uint16_t port, const std::string& request,
                        DWORD recv_timeout_ms = 0) {
    const std::uintptr_t socket = connectRaw(port);
    if (socket == static_cast<std::uintptr_t>(INVALID_SOCKET)) return {};
    if (recv_timeout_ms != 0) {
        (void)rtx::sys::wsSetSockOpt(socket, SOL_SOCKET, SO_RCVTIMEO, &recv_timeout_ms,
                                    static_cast<int>(sizeof recv_timeout_ms));
    }
    std::string response;
    (void)rtx::sys::wsSend(socket, request.data(), static_cast<int>(request.size()), 0);
    std::array<char, 65536> buffer{};
    for (;;) {
        const int read = rtx::sys::wsRecv(socket, buffer.data(), static_cast<int>(buffer.size()), 0);
        if (read <= 0) break;
        response.append(buffer.data(), static_cast<size_t>(read));
        if (response.size() > (32u << 20)) break;
        const std::size_t header_end = response.find("\r\n\r\n");
        if (header_end == std::string::npos) continue;
        std::size_t content_length = 0;
        const std::size_t cl = response.find("Content-Length: ");
        if (cl != std::string::npos && cl < header_end) {
            content_length = static_cast<std::size_t>(std::stoull(response.substr(cl + 16)));
        }
        if (response.size() >= header_end + 4 + content_length) break;
    }
    (void)rtx::sys::wsClosesocket(socket);
    return response;
}

std::string jsonQuote(const std::string& text) {
    std::string out = "\"";
    for (const char c : text) {
        if (c == '\\' || c == '"') out += '\\';
        out += c;
    }
    out += '"';
    return out;
}

std::string urlEncode(const std::string& text) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out;
    for (const unsigned char c : text) {
        const bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                           (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~';
        if (plain) {
            out += static_cast<char>(c);
        } else {
            out += '%';
            out += kHex[c >> 4];
            out += kHex[c & 0x0Fu];
        }
    }
    return out;
}

bool hasStatus(const std::string& response, int status) {
    return response.starts_with("HTTP/1.1 " + std::to_string(status));
}

std::string get(std::uint16_t port, const std::string& route, const std::string& extra_headers = {}) {
    return httpRequest(port, "GET " + route + " HTTP/1.1\r\nHost: 127.0.0.1\r\n" + extra_headers +
                                "Connection: close\r\n\r\n");
}

std::string put(std::uint16_t port, const std::string& route, const std::string& body,
                const std::string& extra_headers = {}) {
    return httpRequest(port, "PUT " + route + " HTTP/1.1\r\nHost: 127.0.0.1\r\n" +
                                "Content-Type: application/json\r\nContent-Length: " +
                                std::to_string(body.size()) + "\r\n" + extra_headers +
                                "Connection: close\r\n\r\n" + body);
}

std::string post(std::uint16_t port, const std::string& route, const std::string& body,
                 const std::string& extra_headers = {}) {
    return httpRequest(port, "POST " + route + " HTTP/1.1\r\nHost: 127.0.0.1\r\n" +
                                "Content-Type: application/json\r\nContent-Length: " +
                                std::to_string(body.size()) + "\r\n" + extra_headers +
                                "Connection: close\r\n\r\n" + body);
}

}  // namespace

RTX_TEST(webui_server_serves_http_contract) {
    wchar_t exe_buf[1024]{};
    const DWORD length = GetModuleFileNameW(nullptr, exe_buf, static_cast<DWORD>(std::size(exe_buf)));
    RTX_REQUIRE(length > 0);
    const std::filesystem::path engine =
        std::filesystem::path(std::wstring_view(exe_buf, length)).parent_path() / "CineRTX.exe";
    if (!std::filesystem::exists(engine)) {
        RTX_SKIP("[SKIP-ENV] webui_server: CineRTX.exe not deployed beside rtx_tests\n");
        return;
    }
    // A running CineRTX instance takes the child launch over (it prints the
    // existing address and exits 0), so the HTTP contract would never be
    // served. Probe the instance mutex and release it before CreateProcess:
    // the child must be able to become the instance itself.
    {
        rtx::UniqueHandle instance_probe =
            rtx::instance::acquireMutex(rtx::instance::kMutexName);
        if (!instance_probe) {
            RTX_SKIP("[SKIP-ENV] webui_server: a CineRTX instance is already running; close it "
                     "to run this case\n");
            return;
        }
    }
    WSADATA wsa{};
    if (rtx::sys::wsaStartup(MAKEWORD(2, 2), &wsa) != 0) {
        RTX_SKIP("[SKIP-ENV] webui_server: winsock unavailable\n");
        return;
    }
    const std::filesystem::path dir =
        std::filesystem::temp_directory_path() /
        ("cinertx_webui_test_" + std::to_string(GetCurrentProcessId()));
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir, ec);
    RTX_REQUIRE(!ec);
    const std::filesystem::path state = dir / "state.json";
    const std::filesystem::path engine_dir = engine.parent_path();
    const std::filesystem::path fixture = engine_dir / "fixtures" / "h264_25fps_gop12.mkv";
    const bool have_fixture = std::filesystem::exists(fixture);
    {
        std::ofstream out(state, std::ios::binary | std::ios::trunc);
        out << "{\"version\":1,\"ui\":{},\"engine\":{},"
            << "\"profile\":{\"input\":" << jsonQuote(fixture.string()) << ",\"codec\":\"hevc\"},"
            << "\"queue\":[{\"id\":\"1\",\"status\":\"pending\",\"input\":"
            << jsonQuote(fixture.string()) << ",\"inputs\":[" << jsonQuote(fixture.string())
            << "],\"profile\":{\"codec\":\"hevc\"}}],"
            << "\"player\":{},\"nle\":{},"
            << "\"runtime\":{\"job\":{\"status\":\"running\",\"progress\":{\"pct\":50.0},"
            << "\"logTail\":[]}}}";
    }
    const std::uint16_t port = static_cast<std::uint16_t>(20000u + (GetCurrentProcessId() % 20000u));
    std::wstring command = L"\"" + engine.wstring() + L"\" --webui --webui-port " +
        std::to_wstring(port) + L" --webui-state \"" + state.wstring() + L"\"";
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    RTX_REQUIRE(CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE,
                               CREATE_NO_WINDOW, nullptr, dir.wstring().c_str(), &startup, &process));

    // Wait for the service to accept connections (bounded).
    std::string root;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (std::chrono::steady_clock::now() < deadline) {
        root = httpRequest(port, "GET / HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n");
        if (!root.empty()) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    RTX_CHECK(!root.empty());
    RTX_CHECK(root.find("HTTP/1.1 200") != std::string::npos);
    RTX_CHECK(root.find("<!DOCTYPE html") != std::string::npos ||
              root.find("<html") != std::string::npos);

    const std::string schema =
        httpRequest(port, "GET /api/schema HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n");
    RTX_CHECK(schema.find("HTTP/1.1 200") != std::string::npos);
    RTX_CHECK(schema.find("\"params\"") != std::string::npos);
    RTX_CHECK(schema.find("\"i18n\"") != std::string::npos);
    const auto schema_doc = rtx::json::parseJson(schema.substr(schema.find("\r\n\r\n") + 4));
    RTX_REQUIRE(schema_doc.has_value());
    RTX_CHECK_EQ((*schema_doc)["presets"].size(), 6u);

    const std::string missing =
        httpRequest(port, "GET /api/nope HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n");
    RTX_CHECK(missing.find("HTTP/1.1 404") != std::string::npos);

    // DNS-rebinding guard: a non-loopback Host is refused before routing.
    const std::string rebound =
        httpRequest(port, "GET / HTTP/1.1\r\nHost: evil.example\r\nConnection: close\r\n\r\n");
    RTX_CHECK(hasStatus(rebound, 403));

    // Cross-site state changes are refused; same-origin writes pass.
    const std::string evil_origin = put(port, "/api/state", "{\"ui\":{}}", "Origin: http://evil.example\r\n");
    RTX_CHECK(hasStatus(evil_origin, 403));
    const std::string evil_fetch =
        put(port, "/api/state", "{\"ui\":{}}", "Sec-Fetch-Site: cross-site\r\n");
    RTX_CHECK(hasStatus(evil_fetch, 403));
    const std::string local_origin =
        "Origin: http://127.0.0.1:" + std::to_string(port) + "\r\nSec-Fetch-Site: same-origin\r\n";
    RTX_CHECK(hasStatus(put(port, "/api/state", "{\"ui\":{}}", local_origin), 200));

    // A "running" job persisted before a crash is reset at startup. The state
    // document is a JSON DOM now, so assert the value, not the byte layout.
    const std::string api_state = get(port, "/api/state");
    const std::string api_body = api_state.substr(api_state.find("\r\n\r\n") + 4);
    const auto api_doc = rtx::json::parseJson(api_body);
    RTX_REQUIRE(api_doc);
    RTX_CHECK((*api_doc)["state"]["runtime"]["job"]["status"] == "idle");

    // The executed pipeline plan is derived by the server and travels with the
    // state view; a client-sent plan is never persisted.
    RTX_REQUIRE((*api_doc)["state"].contains("pipelinePlan"));
    const rtx::json::Json& plan = (*api_doc)["state"]["pipelinePlan"];
    RTX_CHECK(plan.contains("order"));
    RTX_CHECK(plan.contains("aiLocked"));
    RTX_REQUIRE(plan.contains("track"));
    RTX_CHECK_EQ(plan["track"].size(), 6u);
    RTX_CHECK(hasStatus(put(port, "/api/state",
                            "{\"profile\":{},\"pipelinePlan\":{\"order\":\"fg-first\"}}"), 200));
    const std::string plan_state = get(port, "/state.json");
    RTX_CHECK(plan_state.find("pipelinePlan") == std::string::npos);

    // Pending queue entries survive a restart (status and input are JSON strings).
    if (have_fixture) {
        const std::string persisted = get(port, "/state.json");
        RTX_CHECK(persisted.find("\"queue\":[{") != std::string::npos);
        RTX_CHECK(persisted.find(jsonQuote(fixture.string())) != std::string::npos);
    }

    // The media allowlist is not driven by the browser-writable state document.
    const std::string state_text = state.string();
    RTX_CHECK(hasStatus(get(port, "/api/media?path=" + urlEncode(state_text)), 403));
    RTX_CHECK(hasStatus(put(port, "/api/state",
                            "{\"profile\":{\"input\":" + jsonQuote(state_text) + "}}"), 200));
    RTX_CHECK(hasStatus(get(port, "/api/media?path=" + urlEncode(state_text)), 403));
    RTX_CHECK(hasStatus(post(port, "/api/media/authorize",
                             "{\"path\":" + jsonQuote(state_text) + "}"), 200));
    RTX_CHECK(hasStatus(get(port, "/api/media?path=" + urlEncode(state_text)), 200));
    if (have_fixture) {
        // Registered by the restored pending job, not by state.profile.
        RTX_CHECK(hasStatus(get(port, "/api/media?path=" + urlEncode(fixture.string())), 200));
    }

    // /api/job without a profile uses state.profile, not the whole state document.
    RTX_CHECK(hasStatus(put(port, "/api/state",
                            "{\"profile\":{\"input\":" + jsonQuote(fixture.string()) + "}}"), 200));
    if (have_fixture) {
        RTX_CHECK(hasStatus(post(port, "/api/job", "{\"action\":\"enqueue\"}"), 200));

        // Invalid player gear values are rejected, not silently mapped to Off.
        RTX_CHECK(hasStatus(post(port, "/api/player/start",
                                 "{\"input\":" + jsonQuote(fixture.string()) +
                                     ",\"gears\":{\"interp\":\"bogus\"}}"), 400));
        RTX_CHECK(hasStatus(post(port, "/api/player/start",
                                 "{\"input\":" + jsonQuote(fixture.string()) +
                                     ",\"gears\":{\"interpFactor\":\"5\"}}"), 400));

        // Removed player gears stay rejected: the schema is interpolation-only
        // (VSR and TrueHDR belong to the browser), so unknown keys never reach the engine.
        for (const char* removed : {"vsrScale", "truehdr", "peakNits"}) {
            RTX_CHECK(hasStatus(post(port, "/api/player/start",
                                     "{\"input\":" + jsonQuote(fixture.string()) +
                                         ",\"gears\":{\"" + removed + "\":\"off\"}}"),
                                400));
        }

        // The player must converge at EOF (state Ended) and finalize its output;
        // before the fix the status stayed running forever.
        RTX_CHECK(hasStatus(post(port, "/api/player/start",
                                 "{\"input\":" + jsonQuote(fixture.string()) +
                                     ",\"gears\":{\"interp\":\"off\"}}"), 200));
        std::string status;
        const auto player_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
        while (std::chrono::steady_clock::now() < player_deadline) {
            status = get(port, "/api/player/status");
            if (status.find("\"running\":false") != std::string::npos) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
        }
        RTX_CHECK(status.find("\"running\":false") != std::string::npos);
        RTX_CHECK(status.find("\"exitCode\":null") == std::string::npos);
        RTX_CHECK(status.find("\"output\":\"\"") == std::string::npos);
        // Fixed gears: the WebUI never enables VSR/TrueHDR or the auto target fps ladder.
        RTX_CHECK(status.find("\"gears\":{\"interp\":") != std::string::npos);
        RTX_CHECK(status.find("vsrScale") == std::string::npos);
        RTX_CHECK(status.find("truehdr") == std::string::npos);
        RTX_CHECK(status.find("peakNits") == std::string::npos);

        // The finalized fMP4 is served by byte ranges from %TEMP%, and stopping
        // the player deletes the temporary fragments.
        const std::filesystem::path player_output =
            std::filesystem::temp_directory_path() / "cinertx_player_out.mp4";
        RTX_CHECK(std::filesystem::exists(player_output));
        RTX_CHECK(hasStatus(get(port, "/api/media?path=" + urlEncode(player_output.string()),
                                "Range: bytes=0-99\r\n"), 206));
        RTX_CHECK(hasStatus(post(port, "/api/player/stop", ""), 200));
        RTX_CHECK(!std::filesystem::exists(player_output));
        // Failure propagation: a regular file that is not media fails in the demuxer, and the
        // worker must surface it as exitCode 1 with an error. exitCode is set only when the
        // worker finishes, so poll for it rather than for running:false (avoids the startup race).
        const std::filesystem::path garbage =
            std::filesystem::temp_directory_path() / "cinertx_player_garbage.mp4";
        {
            std::ofstream out(garbage, std::ios::binary | std::ios::trunc);
            out << "not a media file";
        }
        RTX_CHECK(hasStatus(post(port, "/api/player/start",
                                 "{\"input\":" + jsonQuote(garbage.string()) +
                                     ",\"gears\":{\"interp\":\"off\"}}"), 200));
        std::string failed;
        const auto failed_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
        while (std::chrono::steady_clock::now() < failed_deadline) {
            failed = get(port, "/api/player/status");
            if (failed.find("\"exitCode\":1") != std::string::npos) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
        }
        RTX_CHECK(failed.find("\"running\":false") != std::string::npos);
        RTX_CHECK(failed.find("\"exitCode\":1") != std::string::npos);
        RTX_CHECK(failed.find("demuxer open failed") != std::string::npos);
        RTX_CHECK(hasStatus(post(port, "/api/player/stop", ""), 200));
        std::error_code remove_ec;
        std::filesystem::remove(garbage, remove_ec);
    }

    // -----------------------------------------------------------------------
    // Characterization of the rest of the HTTP contract (no source change):
    // job actions (webui_server.cpp jobAction 1057-1261), PUT /api/state
    // validation (1679-1712), /api/fs (819-891), /api/probe (1566-1591),
    // static assets (624-631), media Range (664-697, 745-817) and malformed
    // requests (readRequest 507-557).
    // -----------------------------------------------------------------------
    {
        // Guarantee a pending job, then read the ids the server assigned.
        RTX_CHECK(hasStatus(post(port, "/api/job",
                                 "{\"action\":\"enqueue\",\"inputs\":[" +
                                     jsonQuote(fixture.string()) + "]}"),
                            200));
        const std::string queue_text = get(port, "/state.json");
        const auto queue_doc =
            rtx::json::parseJson(queue_text.substr(queue_text.find("\r\n\r\n") + 4));
        RTX_REQUIRE(queue_doc);
        RTX_REQUIRE((*queue_doc)["queue"].is_array());
        RTX_REQUIRE(!(*queue_doc)["queue"].empty());
        const std::string job_a = (*queue_doc)["queue"][0]["id"].get<std::string>();
        const std::string job_b = (*queue_doc)["queue"].size() > 1
                                      ? (*queue_doc)["queue"][1]["id"].get<std::string>()
                                      : job_a;

        // job action: update (valid, missing jobId, unknown id)
        const std::string updated =
            post(port, "/api/job", "{\"action\":\"update\",\"jobId\":\"" + job_a + "\"}");
        RTX_CHECK(hasStatus(updated, 200));
        RTX_CHECK(updated.find("\"ok\":true") != std::string::npos);
        RTX_CHECK(updated.find("\"updated\":true") != std::string::npos);
        const std::string update_no_id = post(port, "/api/job", "{\"action\":\"update\"}");
        RTX_CHECK(hasStatus(update_no_id, 400));
        RTX_CHECK(update_no_id.find("\"ok\":false") != std::string::npos);
        const std::string update_unknown =
            post(port, "/api/job", "{\"action\":\"update\",\"jobId\":\"999999\"}");
        RTX_CHECK(hasStatus(update_unknown, 404));

        // job action: move (valid, missing jobId, unknown id)
        const std::string moved = post(
            port, "/api/job", "{\"action\":\"move\",\"jobId\":\"" + job_a + "\",\"delta\":1}");
        RTX_CHECK(hasStatus(moved, 200));
        RTX_CHECK(moved.find("\"ok\":true") != std::string::npos);
        RTX_CHECK(moved.find("\"moved\":true") != std::string::npos);
        RTX_CHECK(hasStatus(post(port, "/api/job", "{\"action\":\"move\"}"), 400));
        // delta must be non-zero: moveJob returns early for delta 0 before the lookup.
        RTX_CHECK(hasStatus(post(port, "/api/job",
                                 "{\"action\":\"move\",\"jobId\":\"999999\",\"delta\":1}"),
                            404));

        // job action: retry (valid without id, unknown id)
        const std::string retried = post(port, "/api/job", "{\"action\":\"retry\"}");
        RTX_CHECK(hasStatus(retried, 200));
        RTX_CHECK(retried.find("\"ok\":true") != std::string::npos);
        RTX_CHECK(retried.find("\"retried\":") != std::string::npos);
        RTX_CHECK(
            hasStatus(post(port, "/api/job", "{\"action\":\"retry\",\"jobId\":\"999999\"}"), 404));

        // job action: remove (valid, missing jobId, unknown id)
        const std::string removed =
            post(port, "/api/job", "{\"action\":\"remove\",\"jobId\":\"" + job_b + "\"}");
        RTX_CHECK(hasStatus(removed, 200));
        RTX_CHECK(removed.find("\"ok\":true") != std::string::npos);
        RTX_CHECK(removed.find("\"removed\":true") != std::string::npos);
        RTX_CHECK(hasStatus(post(port, "/api/job", "{\"action\":\"remove\"}"), 400));
        RTX_CHECK(
            hasStatus(post(port, "/api/job", "{\"action\":\"remove\",\"jobId\":\"999999\"}"), 404));

        // job action: clear (valid, invalid completedOnly)
        const std::string cleared = post(port, "/api/job", "{\"action\":\"clear\"}");
        RTX_CHECK(hasStatus(cleared, 200));
        RTX_CHECK(cleared.find("\"ok\":true") != std::string::npos);
        RTX_CHECK(cleared.find("\"cleared\":true") != std::string::npos);
        RTX_CHECK(hasStatus(
            post(port, "/api/job", "{\"action\":\"clear\",\"completedOnly\":\"yes\"}"), 400));

        // job action: skip
        const std::string skipped = post(port, "/api/job", "{\"action\":\"skip\"}");
        RTX_CHECK(hasStatus(skipped, 200));
        RTX_CHECK(skipped.find("\"ok\":true") != std::string::npos);
        RTX_CHECK(skipped.find("\"skipped\":true") != std::string::npos);

        // job action: start (valid: empty queue + explicit profile), stop, cancel.
        // The queued job is a non-media file, so the worker fails it quickly.
        RTX_CHECK(hasStatus(
            post(port, "/api/job", "{\"action\":\"clear\",\"completedOnly\":false}"), 200));
        const std::filesystem::path garbage =
            std::filesystem::temp_directory_path() /
            ("cinertx_webui_job_" + std::to_string(GetCurrentProcessId()) + ".mp4");
        const std::filesystem::path garbage_out =
            std::filesystem::temp_directory_path() /
            ("cinertx_webui_job_out_" + std::to_string(GetCurrentProcessId()) + ".mp4");
        {
            std::ofstream out(garbage, std::ios::binary | std::ios::trunc);
            out << "not a media file";
        }
        const std::string started = post(
            port, "/api/job",
            "{\"action\":\"start\",\"profile\":{\"input\":" + jsonQuote(garbage.string()) +
                ",\"output\":" + jsonQuote(garbage_out.string()) + ",\"codec\":\"hevc\"}}");
        RTX_CHECK(hasStatus(started, 200));
        RTX_CHECK(started.find("\"ok\":true") != std::string::npos);
        RTX_CHECK(started.find("\"started\":true") != std::string::npos);

        // job action: stop / cancel
        const std::string stopped = post(port, "/api/job", "{\"action\":\"stop\"}");
        RTX_CHECK(hasStatus(stopped, 200));
        RTX_CHECK(stopped.find("\"ok\":true") != std::string::npos);
        RTX_CHECK(stopped.find("\"stopped\":true") != std::string::npos);
        const std::string cancelled = post(port, "/api/job", "{\"action\":\"cancel\"}");
        RTX_CHECK(hasStatus(cancelled, 200));
        RTX_CHECK(cancelled.find("\"ok\":true") != std::string::npos);
        RTX_CHECK(cancelled.find("\"cancelled\":true") != std::string::npos);

        // Invalid start payload: after stop the worker is idle, the queue is
        // emptied, and a non-object profile is a 400.
        RTX_CHECK(hasStatus(
            post(port, "/api/job", "{\"action\":\"clear\",\"completedOnly\":false}"), 200));
        RTX_CHECK(
            hasStatus(post(port, "/api/job", "{\"action\":\"start\",\"profile\":42}"), 400));
        std::error_code garbage_ec;
        std::filesystem::remove(garbage, garbage_ec);
        std::filesystem::remove(garbage_out, garbage_ec);

        // PUT /api/state: server-owned sections, non-object section, valid section.
        const std::string owned_queue = put(port, "/api/state", "{\"queue\":[]}");
        RTX_CHECK(hasStatus(owned_queue, 400));
        RTX_CHECK(owned_queue.find("\"ok\":false") != std::string::npos);
        RTX_CHECK(owned_queue.find("server-owned") != std::string::npos);
        RTX_CHECK(hasStatus(put(port, "/api/state", "{\"runtime\":{}}"), 400));
        const std::string bad_section = put(port, "/api/state", "{\"ui\":42}");
        RTX_CHECK(hasStatus(bad_section, 400));
        RTX_CHECK(bad_section.find("must be an object") != std::string::npos);
        const std::string good_section = put(port, "/api/state", "{\"ui\":{\"theme\":\"dark\"}}");
        RTX_CHECK(hasStatus(good_section, 200));
        RTX_CHECK(good_section.find("\"ok\":true") != std::string::npos);

        // GET /api/fs: known directory, missing path (drive roots), non-existing path.
        const std::string listing = get(port, "/api/fs?path=" + urlEncode(dir.string()));
        RTX_CHECK(hasStatus(listing, 200));
        RTX_CHECK(listing.find("\"ok\":true") != std::string::npos);
        RTX_CHECK(listing.find("\"entries\"") != std::string::npos);
        const std::string roots = get(port, "/api/fs");
        RTX_CHECK(hasStatus(roots, 200));
        RTX_CHECK(roots.find("\"ok\":true") != std::string::npos);
        const std::string missing_listing =
            get(port, "/api/fs?path=" + urlEncode((dir / "does_not_exist").string()));
        RTX_CHECK(hasStatus(missing_listing, 404));
        RTX_CHECK(missing_listing.find("\"ok\":false") != std::string::npos);

        // POST /api/probe: handleProbe takes no path and always answers 200.
        const std::string probe = post(port, "/api/probe", "{}");
        RTX_CHECK(hasStatus(probe, 200));
        RTX_CHECK(probe.find("\"ok\":true") != std::string::npos);
        RTX_CHECK(probe.find("\"result\":") != std::string::npos);
        RTX_CHECK(probe.find("\"available\":") != std::string::npos);
        const std::string probe_missing = post(
            port, "/api/probe", "{\"path\":" + jsonQuote("Z:\\no_such_dir\\no_such_file.mkv") + "}");
        RTX_CHECK(hasStatus(probe_missing, 200));  // the body is ignored

        // GET /app.js and GET /app.css: 200 with the JavaScript / CSS content type.
        const std::string app_js = get(port, "/app.js");
        RTX_CHECK(hasStatus(app_js, 200));
        RTX_CHECK(app_js.find("Content-Type: text/javascript") != std::string::npos);
        const std::string app_css = get(port, "/app.css");
        RTX_CHECK(hasStatus(app_css, 200));
        RTX_CHECK(app_css.find("Content-Type: text/css") != std::string::npos);

        // GET /api/media Range: unsatisfiable -> 416, suffix range -> 206.
        const std::string media_route = "/api/media?path=" + urlEncode(state.string());
        RTX_CHECK(hasStatus(get(port, media_route, "Range: bytes=999999999-\r\n"), 416));
        const std::string suffix = get(port, media_route, "Range: bytes=-10\r\n");
        RTX_CHECK(hasStatus(suffix, 206));
        RTX_CHECK(suffix.find("Content-Range: bytes ") != std::string::npos);
        RTX_CHECK(suffix.find("Accept-Ranges: bytes") != std::string::npos);

        // readRequest: malformed request line -> 400, oversized Content-Length -> 413,
        // and an HTTP/1.1 request without Host is refused with 400 (RFC 9112 §3.2).
        RTX_CHECK(hasStatus(httpRequest(port, "BOGUS\r\n\r\n"), 400));
        RTX_CHECK(hasStatus(httpRequest(port,
                                        "POST /api/state HTTP/1.1\r\nHost: 127.0.0.1\r\n"
                                        "Content-Length: 4194305\r\nConnection: close\r\n\r\n"),
                            413));
        RTX_CHECK(hasStatus(httpRequest(port, "GET / HTTP/1.1\r\nConnection: close\r\n\r\n"), 400));
    }

    // Hardening (W-11): a client that connects and then stalls mid-request is
    // cut off by the server-side receive timeout instead of pinning a thread.
    {
        const std::uintptr_t slow = connectRaw(port);
        RTX_REQUIRE(slow != static_cast<std::uintptr_t>(INVALID_SOCKET));
        const std::string partial = "GET / HTTP/1.1\r\nHost: 127.0.0.1\r\n";
        RTX_REQUIRE(rtx::sys::wsSend(slow, partial.data(), static_cast<int>(partial.size()), 0) ==
                    static_cast<int>(partial.size()));
        DWORD client_timeout_ms = 10000;  // above the server's receive timeout
        (void)rtx::sys::wsSetSockOpt(slow, SOL_SOCKET, SO_RCVTIMEO, &client_timeout_ms,
                                    static_cast<int>(sizeof client_timeout_ms));
        std::string drained;
        std::array<char, 4096> buffer{};
        for (;;) {
            const int read = rtx::sys::wsRecv(slow, buffer.data(), static_cast<int>(buffer.size()), 0);
            if (read <= 0) break;
            drained.append(buffer.data(), static_cast<std::size_t>(read));
        }
        (void)rtx::sys::wsClosesocket(slow);
        RTX_CHECK(drained.find("HTTP/1.1 400") != std::string::npos);
    }

    // Hardening (W-11): excess connections get 503 and no thread; 64 mirrors kMaxConnections.
    {
        constexpr int kConnectionCap = 64;
        std::vector<std::uintptr_t> held;
        held.reserve(kConnectionCap);
        for (int i = 0; i < kConnectionCap; ++i) {
            const std::uintptr_t hog = connectRaw(port);
            if (hog == static_cast<std::uintptr_t>(INVALID_SOCKET)) break;
            held.push_back(hog);
        }
        RTX_REQUIRE(held.size() == static_cast<std::size_t>(kConnectionCap));
        // Let the single accept loop drain the backlog so every held socket is
        // counted before the probe arrives (accept order is FIFO).
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
        const std::string rejected = httpRequest(
            port, "GET / HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n", 10000);
        for (const std::uintptr_t hog : held) (void)rtx::sys::wsClosesocket(hog);
        RTX_CHECK(hasStatus(rejected, 503));
    }

    // GET /api/events: 200, text/event-stream, and the first event is hello.
    // Only the first chunk is read; the stream is then closed.
    {
        const std::uintptr_t stream = connectRaw(port);
        RTX_REQUIRE(stream != static_cast<std::uintptr_t>(INVALID_SOCKET));
        DWORD stream_timeout_ms = 10000;
        (void)rtx::sys::wsSetSockOpt(stream, SOL_SOCKET, SO_RCVTIMEO, &stream_timeout_ms,
                                    static_cast<int>(sizeof stream_timeout_ms));
        const std::string request =
            "GET /api/events HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n";
        RTX_REQUIRE(rtx::sys::wsSend(stream, request.data(), static_cast<int>(request.size()), 0) ==
                    static_cast<int>(request.size()));
        std::string first;
        std::array<char, 4096> buffer{};
        const auto stream_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (std::chrono::steady_clock::now() < stream_deadline &&
               first.find("\"type\":\"hello\"") == std::string::npos) {
            const int read =
                rtx::sys::wsRecv(stream, buffer.data(), static_cast<int>(buffer.size()), 0);
            if (read <= 0) break;
            first.append(buffer.data(), static_cast<std::size_t>(read));
        }
        (void)rtx::sys::wsClosesocket(stream);
        RTX_CHECK(hasStatus(first, 200));
        RTX_CHECK(first.find("Content-Type: text/event-stream") != std::string::npos);
        RTX_CHECK(first.find("data: ") != std::string::npos);
        RTX_CHECK(first.find("\"type\":\"hello\"") != std::string::npos);
    }

    // GET /api/v1/stream/latest_frame.jpg with no preview frame on disk -> 204.
    {
        for (const char* name : {"cinertx_latest_preview.jpg", "cinertx_latest_preview.bmp"}) {
            std::error_code remove_ec;
            std::filesystem::remove(std::filesystem::temp_directory_path() / name, remove_ec);
        }
        RTX_CHECK(hasStatus(get(port, "/api/v1/stream/latest_frame.jpg"), 204));
    }

    (void)TerminateProcess(process.hProcess, 0);
    (void)WaitForSingleObject(process.hProcess, 5000);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    std::filesystem::remove_all(dir, ec);
    (void)rtx::sys::wsaCleanup();
}
