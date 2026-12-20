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

#include "rtx/json.h"
#include "rtx/sys_dynload.h"

namespace {

std::uintptr_t connectRaw(std::uint16_t port) {
    const std::uintptr_t socket = rtx::sys::wsSocket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (socket == static_cast<std::uintptr_t>(INVALID_SOCKET)) return socket;
    sockaddr_in address{};
    address.sin_family = AF_INET;
    // Byte-order literals avoid htons/htonl, which would statically import ws2_32.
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

    (void)TerminateProcess(process.hProcess, 0);
    (void)WaitForSingleObject(process.hProcess, 5000);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    std::filesystem::remove_all(dir, ec);
    (void)rtx::sys::wsaCleanup();
}
