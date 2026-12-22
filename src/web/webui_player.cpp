// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors
//
// In-process player: PlaybackPipeline + MediaPlaybackSession in a jthread.

#include "webui_internal.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#include "rtx/io.h"
#include "rtx/json.h"
#include "rtx/logger.h"
#include "rtx/playback_enhance.h"
#include "rtx/playback_pipeline.h"
#include "rtx/playback_session.h"
#include "rtx/string_utils.h"

namespace rtx::web {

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

}  // namespace rtx::web
