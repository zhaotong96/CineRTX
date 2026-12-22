// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors
//
// Focused tests for the single-instance arbitration and the local control
// pipe protocol (SPEC §3.6): line codec, mutex ownership, pipe round-trip.
// The endpoints are injected so the suite never touches the production
// instance names.

#include "test_framework.h"

#if defined(_WIN32)
#include <atomic>
#include <chrono>
#include <string>
#include <thread>

#include "rtx/instance.h"
#include "rtx/json.h"
#include "rtx/raii_owners.h"

namespace {

constexpr wchar_t kTestMutex[] = L"Local\\CineRTX.Test.SingleInstance";
constexpr wchar_t kTestPipe[] = L"\\\\.\\pipe\\CineRTX.Test.Instance";

rtx::instance::Pipe connectWithRetry() {
    rtx::instance::Pipe client;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!client.first && std::chrono::steady_clock::now() < deadline) {
        client = rtx::instance::connectPipe(kTestPipe);
    }
    return client;
}

}  // namespace

RTX_TEST(instance_protocol_line_codec_round_trips) {
    const rtx::json::Json document{{"op", "webui"}, {"port", 8787}};
    const std::string line = rtx::instance::encodeLine(document);
    RTX_CHECK(line.find('\n') == std::string::npos);
    const auto decoded = rtx::instance::decodeLine(line);
    RTX_REQUIRE(decoded.has_value());
    RTX_CHECK((*decoded)["op"].get<std::string>() == "webui");
    RTX_CHECK((*decoded)["port"].get<int>() == 8787);
    RTX_CHECK(!rtx::instance::decodeLine("").has_value());
    RTX_CHECK(!rtx::instance::decodeLine("not json").has_value());
    RTX_CHECK(!rtx::instance::decodeLine("[1,2,3]").has_value());
}

RTX_TEST(instance_mutex_is_exclusive_and_released) {
    rtx::UniqueHandle owner = rtx::instance::acquireMutex(kTestMutex);
    RTX_REQUIRE(owner != nullptr);
    std::atomic<bool> other_acquired{true};
    std::thread contender([&other_acquired] {
        rtx::UniqueHandle handle = rtx::instance::acquireMutex(kTestMutex);
        other_acquired.store(handle != nullptr);
    });
    contender.join();
    RTX_CHECK(!other_acquired.load());
    owner.reset();
    std::thread successor([&other_acquired] {
        rtx::UniqueHandle handle = rtx::instance::acquireMutex(kTestMutex);
        other_acquired.store(handle != nullptr);
    });
    successor.join();
    RTX_CHECK(other_acquired.load());
}

RTX_TEST(instance_pipe_round_trips_one_json_line) {
    std::jthread server([](std::stop_token stop) {
        rtx::instance::serve(
            kTestPipe,
            [](const rtx::json::Json& request, const rtx::instance::Emit& emit,
               std::stop_token) {
                (void)emit(rtx::json::Json{
                    {"ok", true}, {"echo", request.value("op", std::string())}});
                // A second reply proves every reply is its own line.
                (void)emit(rtx::json::Json{{"ok", true}, {"final", true}});
            },
            stop);
    });
    rtx::instance::Pipe client = connectWithRetry();
    RTX_REQUIRE(client.first != nullptr);
    RTX_REQUIRE(rtx::instance::sendLine(
        client.first, rtx::instance::encodeLine(rtx::json::Json{{"op", "ping"}})));
    const auto line = rtx::instance::readLine(client);
    RTX_REQUIRE(line.has_value());
    const auto reply = rtx::instance::decodeLine(*line);
    RTX_REQUIRE(reply.has_value());
    RTX_CHECK((*reply)["ok"].get<bool>());
    RTX_CHECK((*reply)["echo"].get<std::string>() == "ping");
    const auto final_line = rtx::instance::readLine(client);
    RTX_REQUIRE(final_line.has_value());
    const auto final_reply = rtx::instance::decodeLine(*final_line);
    RTX_REQUIRE(final_reply.has_value());
    RTX_CHECK((*final_reply)["final"].get<bool>());
    rtx::instance::stopServer(server, kTestPipe);
}

#endif  // _WIN32
