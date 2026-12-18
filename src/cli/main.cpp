// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <iomanip>
#include <initializer_list>
#include <iostream>
#include <mutex>
#include <string>
#include <string_view>
#include <span>
#include <thread>
#include <vector>

#include "rtx/hw_transcode.h"
#include "rtx/geometry.h"
#include "rtx/i18n.h"
#include "rtx/logger.h"
#include "rtx/ngx_remaster.h"
#include "rtx/param_schema.h"
#include "rtx/playback_enhance.h"
#include "rtx/string_utils.h"
#include "rtx/runtime_env.h"
#include "rtx/status.h"
#include "rtx/string_utils.h"
#include "rtx/types.h"
#include "shim/ngx_bridge_abi.h"
#include "shim/rtx_shim_abi.h"
#include "playback_cli.h"
#include "shim_probe.h"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "rtx/sys_dynload.h"
#include "webui_server.h"

extern "C" {
// Wake NVIDIA discrete GPU high performance profile on Optimus laptops
__declspec(dllexport) DWORD NvOptimusEnablement = 0x00000001;
}
#endif

namespace {

using namespace rtx;

enum class Mode {
    None,
    Probe,
    SchemaJson,
    SessionStdio,
    Container,
    Help,
    Version,
    BuildRifeEngine,
    Play,
    WebUi,
};

// @rtx-type-justification
// Category: Domain-Model
// Why-Std-Fails: 命令行解析结果是二十余个相互独立、类型各异的开关、路径与聚合（TranscodeProfile、PlayerEnhancement）的集合；压进 std::tuple 会丢失字段名与默认值契约，而它必须跨 parseOptions 与各运行模式按引用传递。
// Invariant: 仅在 rtxCliMain 的调用栈内存在；parseOptions 成功返回后字段即冻结，各运行模式只读。
struct CliOptions {
    Mode mode = Mode::None;
    TranscodeProfile profile{};
    bool explicit_target_dims = false;
    bool json = false;
    bool quiet = false;
    bool verbose = false;
    std::string language;
    std::filesystem::path onnx_path;
    std::filesystem::path engine_path;
    int opt_w = 1920;
    int opt_h = 1080;
    std::filesystem::path play_path;
    std::filesystem::path play_snapshot;
    std::filesystem::path play_preview;
    std::filesystem::path play_output;
    int play_seconds = 3;
    PlayerEnhancement player{};
    int webui_port = 8787;
    std::filesystem::path webui_state = "webui/state.json";
    // Explicit --player-target-fps wins; otherwise a manual gear flag turns auto gears off (target N/A).
    bool player_target_explicit = false;
    bool player_manual_gears = false;
};

std::string localizedMessage(
    const LanguageState& language,
    StrId id,
    std::initializer_list<std::pair<std::string_view, std::string_view>> args) {
    return formatI18nNamed(language, id,
                           std::span<const std::pair<std::string_view, std::string_view>>(
                               args.begin(), args.size()));
}

void printHelp(const LanguageState& language) {
    std::cout << "CineRTX " << RTX_VERSION_STRING << "\n"
              << tr(language, StrId::AppTitle) << "\n"
              << rtx::formatCliHelp(language) << rtx::formatPlayerCliHelp(language)
              << "\n  --play <file>  --play-seconds <n>  --play-preview <bmp>  --play-output <mp4>\n"
#if defined(_WIN32)
              << "\n  --webui  --webui-port <n>  --webui-state <state.json>\n"
#endif
              << std::endl;
}
bool parseInteger(const std::string& text, int& value);
bool applyPlayerFlag(const LanguageState& language, std::string_view flag, const std::string& value,
                     PlayerEnhancement& gears, std::string& error) {
    const auto invalid = [&] {
        error = localizedMessage(language, StrId::CliInvalidProfile,
                                 {{"detail", std::string(flag) + "=" + value}});
        return false;
    };
    int number = 0;
    if (flag == "--player-vsr-scale") {
        const auto scale = parsePlayerVsrScale(value);
        if (!scale) return invalid();
        gears.vsr_scale = *scale;
    } else if (flag == "--player-vsr-quality") {
        if (!parseInteger(value, number) || number < 1 || number > 4) return invalid();
        gears.vsr_quality = number;
    } else if (flag == "--player-truehdr") {
        if (value != "on" && value != "off") return invalid();
        gears.truehdr = value == "on";
    } else if (flag == "--player-interp") {
        const auto interp = parsePlayerInterp(value);
        if (!interp) return invalid();
        gears.interp = *interp;
    } else if (flag == "--player-interp-factor") {
        if (!parseInteger(value, number) || !validPlayerInterpFactor(number)) return invalid();
        gears.interp_factor = number;
    } else if (flag == "--player-target-fps") {
        if (!parseInteger(value, number) || !validPlayerTargetFps(number)) return invalid();
        gears.target_fps = number;
    } else if (flag == "--player-peak-nits") {
        if (!parseInteger(value, number) || number < 400 || number > 4000) return invalid();
        gears.peak_nits = number;
    } else if (flag == "--player-rife-engine") {
        gears.rife_engine = std::filesystem::path(value);
    } else {
        return invalid();
    }
    return true;
}

bool parseInteger(const std::string& text, int& value) {
    const auto parsed = rtx::str::parseInt<int>(text);
    if (!parsed.has_value()) return false;
    value = *parsed;
    return true;
}
bool requireValue(const LanguageState& language, int argc, char** argv, int& index,
                  std::string& value, std::string& error) {
    if (index + 1 >= argc) {
        error = localizedMessage(language, StrId::CliRequiresValue, {{"argument", argv[index]}});
        return false;
    }
    value = argv[++index];
    return true;
}
bool requirePath(const LanguageState& language, int argc, char** argv, int& index,
                 std::filesystem::path& path, std::string& error) {
    if (index + 1 >= argc) {
        error = localizedMessage(language, StrId::CliRequiresValue, {{"argument", argv[index]}});
        return false;
    }
    const std::string_view s(argv[++index]);
    path = std::filesystem::path(std::u8string_view(reinterpret_cast<const char8_t*>(s.data()), s.size()));
    return true;
}
bool parseOptions(LanguageState& language, int argc, char** argv, std::string& error,
                  CliOptions& opts) {
    std::string target_fps;
    bool target_fps_set = false;

    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        std::string value;
        if (argument == "--headless") {
            continue;
        } else if (argument == "--help" || argument == "-h") {
            opts.mode = Mode::Help;
        } else if (argument == "--version") {
            opts.mode = Mode::Version;
        } else if (argument == "--probe") {
            opts.mode = Mode::Probe;
        } else if (argument == "--schema-json" || argument == "--dump-schema-json") {
            opts.mode = Mode::SchemaJson;
        } else if (argument == "--session-stdio") {
            opts.mode = Mode::SessionStdio;
        } else if (argument == "--webui") {
            opts.mode = Mode::WebUi;
        } else if (argument == "--webui-port") {
            if (!requireValue(language, argc, argv, i, value, error)) {
                return false;
            }
            int parsed = 0;
            if (!parseInteger(value, parsed) || parsed < 1 || parsed > 65535) {
                error = localizedMessage(language, StrId::CliInvalidInteger,
                                         {{"argument", argument}, {"value", value}});
                return false;
            }
            opts.webui_port = parsed;
        } else if (argument == "--webui-state") {
            if (!requirePath(language, argc, argv, i, opts.webui_state, error)) {
                return false;
            }
        } else if (argument == "--lang") {
            if (!requireValue(language, argc, argv, i, opts.language, error)) {
                return false;
            }
            const Result<Language> parsed = parseLanguage(opts.language);
            if (!parsed.has_value()) {
                error = localizedMessage(language, StrId::CliUnknownLanguage, {{"tag", opts.language}});
                return false;
            }
            setLanguage(language, parsed.value());
        } else if (argument == "--target-width" || argument == "--target-height" ||
                   argument == "--opt-w" || argument == "--opt-h") {
            if (!requireValue(language, argc, argv, i, value, error)) {
                return false;
            }
            int parsed = 0;
            if (!parseInteger(value, parsed)) {
                error = localizedMessage(language, StrId::CliInvalidInteger,
                                         {{"argument", argument}, {"value", value}});
                return false;
            }
            if (argument == "--target-width") {
                opts.profile.target_width = parsed;
                opts.explicit_target_dims = true;
            } else if (argument == "--target-height") {
                opts.profile.target_height = parsed;
                opts.explicit_target_dims = true;
            } else if (argument == "--opt-w") {
                opts.opt_w = parsed;
            } else {
                opts.opt_h = parsed;
            }
        } else if (const ProfileMemberPtr* binding =
                       findCliFieldBinding<TranscodeProfile>(argument)) {
            if (!requireValue(language, argc, argv, i, value, error)) {
                return false;
            }
            bool assigned = true;
            std::visit([&](auto member) {
                using T = std::decay_t<decltype(opts.profile.*member)>;
                if constexpr (std::is_same_v<T, int>) {
                    int parsed = 0;
                    if (!parseInteger(value, parsed)) {
                        error = localizedMessage(language, StrId::CliInvalidInteger,
                                                 {{"argument", argument}, {"value", value}});
                        assigned = false;
                        return;
                    }
                    opts.profile.*member = parsed;
                } else if constexpr (std::is_same_v<T, bool>) {
                    opts.profile.*member = (value == "true" || value == "1");
                } else {
                    opts.profile.*member = value;
                }
            }, *binding);
            if (!assigned) {
                return false;
            }
            if (argument == "--input") {
                opts.mode = Mode::Container;
            } else if (argument == "--output") {
                opts.profile.auto_output = false;
            }
        } else if (argument == "--target-fps") {
            if (!requireValue(language, argc, argv, i, value, error)) {
                return false;
            }
            if (!isTargetFpsCliValue(value)) {
                error = localizedMessage(language, StrId::CliInvalidFrameRate,
                                         {{"argument", "--target-fps"}, {"value", value}});
                return false;
            }
            target_fps = value;
            target_fps_set = true;
        } else if (argument == "--play") {
            if (!requirePath(language, argc, argv, i, opts.play_path, error)) {
                return false;
            }
            opts.mode = Mode::Play;
        } else if (argument == "--play-snapshot") {
            if (!requirePath(language, argc, argv, i, opts.play_snapshot, error)) {
                return false;
            }
        } else if (argument == "--play-preview") {
            if (!requirePath(language, argc, argv, i, opts.play_preview, error)) {
                return false;
            }
        } else if (argument == "--play-output") {
            if (!requirePath(language, argc, argv, i, opts.play_output, error)) {
                return false;
            }
        } else if (argument == "--play-seconds") {
            if (!requireValue(language, argc, argv, i, value, error)) {
                return false;
            }
            if (!parseInteger(value, opts.play_seconds)) {
                error = localizedMessage(language, StrId::CliInvalidInteger,
                                         {{"argument", argument}, {"value", value}});
                return false;
            }
        } else if (argument.starts_with("--player-")) {
            if (!requireValue(language, argc, argv, i, value, error)) {
                return false;
            }
            if (!applyPlayerFlag(language, argument, value, opts.player, error)) {
                return false;
            }
            if (argument == "--player-target-fps") {
                opts.player_target_explicit = true;
            } else if (argument == "--player-vsr-scale" || argument == "--player-vsr-quality" ||
                       argument == "--player-interp" || argument == "--player-interp-factor") {
                opts.player_manual_gears = true;
            }
        } else if (argument == "--no-vsr") {
            opts.profile.vsr_enabled = false;
        } else if (argument == "--pillarbox") {
            opts.profile.geometry = std::string(geometryTargetModeName(GeometryTargetMode::Pillarbox));
        } else if (argument == "--no-audio") {
            opts.profile.copy_audio = false;
        } else if (argument == "--hdr10plus") {
            opts.profile.hdr10plus = true;
        } else if (argument == "--build-rife-engine") {
            opts.mode = Mode::BuildRifeEngine;
        } else if (argument == "--onnx") {
            if (!requirePath(language, argc, argv, i, opts.onnx_path, error)) {
                return false;
            }
        } else if (argument == "--engine") {
            if (!requirePath(language, argc, argv, i, opts.engine_path, error)) {
                return false;
            }
        } else if (argument == "--json") {
            opts.json = true;
        } else if (argument == "--quiet") {
            opts.quiet = true;
        } else if (argument == "--verbose") {
            opts.verbose = true;
        } else {
            error = localizedMessage(language, StrId::CliUnknownArgument, {{"argument", argument}});
            return false;
        }
    }
    if (opts.mode == Mode::None) {
        error = tr(language, StrId::CliNoCommand);
        return false;
    }
    if (opts.mode == Mode::Play) {
        if (opts.play_path.empty()) {
            error = localizedMessage(language, StrId::CliRequiresValue, {{"argument", "--play"}});
            return false;
        }
        return true;
    }
    if (opts.mode == Mode::Container) {
        const bool want_rife = !opts.profile.rife_engine.empty();
        if (target_fps_set) {
            opts.profile.fps_mode = *targetFpsToFpsMode(target_fps, want_rife);
        } else {
            opts.profile.fps_mode = want_rife ? "60-rife" : "60-nvofa";
        }
        const int saved_w = opts.profile.target_width;
        const int saved_h = opts.profile.target_height;
        auto valid = validateAndNormalizeProfile(opts.profile, /*require_io_paths=*/true);
        if (!valid.has_value()) {
            error = localizedMessage(language, StrId::CliInvalidProfile,
                                     {{"detail", valid.error().message}});
            return false;
        }
        if (opts.explicit_target_dims) {
            opts.profile.target_width = saved_w;
            opts.profile.target_height = saved_h;
        }
    } else if (opts.mode == Mode::BuildRifeEngine) {
        if (opts.onnx_path.empty()) {
            error = tr(language, StrId::CliBuildRequiresOnnx);
            return false;
        }
        if (opts.engine_path.empty()) {
            error = tr(language, StrId::CliBuildRequiresEngine);
            return false;
        }
    }
    return true;
}
void printNgxBridgeProbe(const LanguageState& language) {
    rtx::NgxRemasterBridge bridge;
    std::string error;
    std::cout << "\n" << tr(language, StrId::CliNgxBridgeProbeTitle) << "\n";
    if (!bridge.open(&error)) {
        std::cout << "  " << localizedMessage(language, StrId::CliStatusLabel,
                                                {{"status", tr(language, StrId::CliUnavailable)}}) << "\n"
                  << "  " << localizedMessage(language, StrId::CliDetailLine, {{"detail", error}}) << "\n";
        return;
    }
    RtxNgxBridgeCaps caps{};
    const RtxResult result = bridge.queryCaps(&caps);
    std::cout << "  " << localizedMessage(language, StrId::CliBridgeLine, {{"path", bridge.path()}}) << "\n";
    const std::string available = tr(language, StrId::CliAvailable);
    const std::string missing = tr(language, StrId::CliMissing);
    const std::string created = tr(language, StrId::CliCreated);
    const std::string not_created = tr(language, StrId::CliNotCreated);
    const std::string unavailable = tr(language, StrId::CliUnavailable);
    std::cout << "  " << localizedMessage(language, StrId::CliBridgeFeaturesLine, {
        {"vsr", caps.vsr_available != 0 ? available : missing},
        {"truehdr", caps.truehdr_available != 0 ? available : missing},
        {"d3d12", caps.d3d12_device_created != 0 ? created : not_created},
        {"cuda_interop", caps.cuda_interop_available != 0 ? available : unavailable},
    }) << "\n";
    std::cout << "  " << localizedMessage(language, StrId::CliDetailLine,
                                            {{"detail", caps.diagnostics}}) << "\n";
    if (result != RTX_OK) {
        const std::string code = std::to_string(static_cast<int>(result));
        std::cout << "  " << localizedMessage(language, StrId::CliQueryCapsError, {{"code", code}}) << "\n";
    }
}
int runProbe(const CliOptions& opts, const LanguageState& language) {
    const cli::ShimProbeResult probe = cli::probeShim();
    if (opts.json) {
        std::cout << cli::formatCombinedProbeJson(probe);
    } else {
        std::cout << cli::formatProbeHuman(language, probe);
        printNgxBridgeProbe(language);
    }
    const auto& [loaded, path, error, abi_ver, result, diag] = probe;
    (void)path; (void)error; (void)abi_ver; (void)diag;
    if (!loaded) {
        return 4;
    }
    if (result != RTX_OK) {
        return 5;
    }
    return 0;
}
void printHwReport(const CliOptions& opts, const HwTranscodeReport& report,
                   const LanguageState& language) {
    if (opts.json) {
        std::cout << report.toJson();
        return;
    }
    const std::string backend = report.backend;
    const std::string device = report.device;
    const std::string path = report.path;
    std::cout << localizedMessage(language, StrId::CliBackendLine,
                                  {{"backend", backend}, {"device", device}}) << "\n";
    std::cout << localizedMessage(language, StrId::CliPathLine, {{"path", path}}) << "\n";
    const std::string input_width = std::to_string(report.input_width);
    const std::string input_height = std::to_string(report.input_height);
    std::cout << localizedMessage(language, StrId::CliInputLine, {
        {"codec", report.input_codec}, {"width", input_width}, {"height", input_height},
        {"container", report.input_container},
    }) << "\n";
    const std::string output_width = std::to_string(report.output_width);
    const std::string output_height = std::to_string(report.output_height);
    const std::string bit_depth = std::to_string(report.output_bit_depth);
    std::cout << localizedMessage(language, StrId::CliOutputLine, {
        {"codec", report.output_codec}, {"width", output_width}, {"height", output_height},
        {"bit_depth", bit_depth}, {"container", report.output_container},
    }) << "\n";
    const std::string decoded = std::to_string(report.frames_decoded);
    const std::string encoded = std::to_string(report.frames_encoded);
    const std::string packets_read = std::to_string(report.packets_read);
    const std::string packets_written = std::to_string(report.packets_written);
    std::cout << localizedMessage(language, StrId::CliFramesLine, {
        {"decoded", decoded}, {"encoded", encoded},
        {"packets_read", packets_read}, {"packets_written", packets_written},
    }) << "\n";
    const std::string bitstream_bytes = std::to_string(report.bitstream_bytes);
    std::cout << localizedMessage(language, StrId::CliBitstreamLine, {{"bytes", bitstream_bytes}}) << "\n";
    const std::string zero_copy = tr(language, report.zero_copy_main_loop ? StrId::CliYes : StrId::CliNo);
    std::cout << localizedMessage(language, StrId::CliZeroCopyLine, {{"status", zero_copy}}) << "\n";
    const std::string decoder_copies = std::to_string(report.decoder_host_pixel_copies);
    const std::string encoder_copies = std::to_string(report.encoder_host_pixel_copies);
    std::cout << localizedMessage(language, StrId::CliHostCopiesLine, {
        {"decoder", decoder_copies}, {"encoder", encoder_copies},
    }) << "\n";
    if (report.fruc_backend != "off") {
        const std::string interpolated = std::to_string(report.frames_interpolated);
        const std::string scene_cuts = std::to_string(report.fruc_scene_cuts);
        const std::string failures = std::to_string(report.fruc_failures);
        std::cout << localizedMessage(language, StrId::CliFrucLine, {
            {"backend", report.fruc_backend}, {"interpolated", interpolated},
            {"scene_cuts", scene_cuts}, {"failures", failures},
        }) << "\n";
    }
    const std::string elapsed = std::format("{:.1f}", report.elapsed_ms);
    std::cout << localizedMessage(language, StrId::CliElapsedLine, {{"milliseconds", elapsed}}) << "\n";
}
int runHardwareMode(Logger& logger, const CliOptions& opts, const LanguageState& language) {
    HwTranscodeOptions hardware = profileToHwOptions(opts.profile);
// Phase 9 (RC-2): the fruc line must be visible whenever the FRUC backend
// is active, even with zero interpolated frames, and must carry the
// interpolation failure count so silent degradation cannot hide.
    if (!opts.quiet && !opts.json) {
        hardware.progress = [&language](const HwTranscodeProgress& p) {
            const auto [frames_dec, frames_enc, total_frames, elapsed_ms] = p;
            (void)frames_dec;
            const double fps = elapsed_ms > 0 ? (frames_enc * 1000.0 / elapsed_ms) : 0.0;
            if (total_frames > 0) {
                const double pct = static_cast<double>(frames_enc) * 100.0 / total_frames;
                const std::string percent = std::format("{:5.1f}", pct);
                const std::string encoded = std::to_string(frames_enc);
                const std::string total = std::to_string(total_frames);
                const std::string fps_text = std::format("{:5.1f}", fps);
                std::cout << localizedMessage(language, StrId::CliProgressKnown, {
                    {"percent", percent}, {"encoded", encoded}, {"total", total}, {"fps", fps_text},
                }) << std::flush;
            } else {
                const std::string encoded = std::to_string(frames_enc);
                const std::string fps_text = std::format("{:5.1f}", fps);
                std::cout << localizedMessage(language, StrId::CliProgressUnknown, {
                    {"encoded", encoded}, {"fps", fps_text},
                }) << std::flush;
            }
        };
    }
    Result<HwTranscodeReport> result = runNvidiaRemasterTranscode(logger, hardware);
    if (!opts.quiet && !opts.json) {
        std::cout << "\n";
    }
    if (!result.has_value()) {
        logError(logger, result.error().toString());
        if (! isConsoleLogEnabled(logger)) {
            std::cerr << tr(language, StrId::CliErrorPrefix) << ": " << result.error().toString() << "\n";
        }
        return 1;
    }
    printHwReport(opts, result.value(), language);
    return 0;
}
int runSessionStdio(Logger& logger, LanguageState& language) {
    setConsoleLogEnabled(logger, false);

    std::mutex out_mutex;
    setLogCallback(logger, [&out_mutex](LogLevel level, std::string_view msg) {
        std::lock_guard<std::mutex> lock(out_mutex);
        std::cout << std::format(
            "{{\"type\":\"log\",\"level\":\"{}\",\"text\":\"{}\"}}\n",
            logLevelName(level), cli::escapeJson(std::string(msg))) << std::flush;
    });

    // The stdin reader is detached and may outlive this frame, so it holds shared ownership of its state.
    auto in_mutex_p = std::make_shared<std::mutex>();
    auto in_cv_p = std::make_shared<std::condition_variable>();
    auto job_lines_p = std::make_shared<std::vector<std::string>>();
    auto cancel_flag_p = std::make_shared<std::atomic<bool>>(false);
    auto stdin_eof_p = std::make_shared<std::atomic<bool>>(false);
    std::atomic<bool>& cancel_flag = *cancel_flag_p;

    std::thread stdin_reader([in_mutex_p, in_cv_p, job_lines_p, cancel_flag_p, stdin_eof_p, &logger]() {
        auto& in_mutex = *in_mutex_p;
        auto& in_cv = *in_cv_p;
        auto& job_lines = *job_lines_p;
        auto& stdin_eof = *stdin_eof_p;
        std::string line;
        while (std::getline(std::cin, line)) {
            std::string trimmed = std::string(rtx::str::trimAscii(line));
            if (trimmed.empty()) continue;
            if (trimmed == "cancel" || trimmed == "stop" ||
                (trimmed.find("\"action\"") != std::string::npos && trimmed.find("cancel") != std::string::npos)) {
                cancel_flag_p->store(true, std::memory_order_release);
                logInfo(logger, "Received cooperative cancel signal over session-stdio");
                continue;
            }
            {
                std::lock_guard<std::mutex> lk(in_mutex);
                job_lines.push_back(std::move(trimmed));
            }
            in_cv.notify_all();
        }
        stdin_eof.store(true, std::memory_order_release);
        in_cv.notify_all();
    });
    stdin_reader.detach();

    auto& in_mutex = *in_mutex_p;
    auto& in_cv = *in_cv_p;
    auto& job_lines = *job_lines_p;
    auto& stdin_eof = *stdin_eof_p;
    int last_exit_code = 0;
    for (;;) {
        std::string payload_line;
        {
            std::unique_lock<std::mutex> lk(in_mutex);
            in_cv.wait(lk, [&] { return !job_lines.empty() || stdin_eof.load(std::memory_order_acquire); });
            if (job_lines.empty()) break;
            payload_line = std::move(job_lines.front());
            job_lines.erase(job_lines.begin());
        }
        if (payload_line == "quit" || payload_line == "exit") break;

        Result<TranscodeProfile> parsed = parseProfileFromJson(payload_line, language);
        if (!parsed.has_value()) {
            std::lock_guard<std::mutex> lock(out_mutex);
            std::cout << std::format(
                "{{\"type\":\"report\",\"status\":\"failed\",\"exitCode\":2,\"error\":\"{}\"}}\n",
                cli::escapeJson(parsed.error().toString())) << std::flush;
            last_exit_code = 2;
            continue;
        }
        TranscodeProfile profile = std::move(parsed.value());
        Result<void> valid = validateAndNormalizeProfile(profile, /*require_io_paths=*/true);
        if (!valid.has_value()) {
            std::lock_guard<std::mutex> lock(out_mutex);
            std::cout << std::format(
                "{{\"type\":\"report\",\"status\":\"failed\",\"exitCode\":2,\"error\":\"{}\"}}\n",
                cli::escapeJson(valid.error().toString())) << std::flush;
            last_exit_code = 2;
            continue;
        }
        cancel_flag.store(false, std::memory_order_release);
        HwTranscodeOptions hw = profileToHwOptions(profile);
        hw.cancel = &cancel_flag;

        auto last_emit = std::chrono::steady_clock::now() - std::chrono::seconds(1);
        hw.progress = [&](const HwTranscodeProgress& p) {
            const auto [frames_dec, frames_enc, total_frames, elapsed_ms] = p;
            (void)frames_dec;
            const auto now = std::chrono::steady_clock::now();
            if (std::chrono::duration<double>(now - last_emit).count() < 0.20 &&
                (total_frames == 0 || frames_enc < total_frames)) {
                return;
            }
            last_emit = now;
            const double pct = total_frames > 0
                                   ? std::min(100.0, static_cast<double>(frames_enc) * 100.0 / total_frames)
                                   : 0.0;
            const double fps = elapsed_ms > 0 ? (frames_enc * 1000.0 / elapsed_ms) : 0.0;
            std::lock_guard<std::mutex> lock(out_mutex);
            std::cout << std::format(
                "{{\"type\":\"progress\",\"pct\":{:.1f},\"frames\":{},\"total\":{},\"fps\":{:.1f}}}\n",
                pct, frames_enc, total_frames, fps) << std::flush;
        };

        Result<HwTranscodeReport> result = runNvidiaRemasterTranscode(logger, hw);

        std::lock_guard<std::mutex> lock(out_mutex);
        if (result.has_value()) {
            std::string report_json = result.value().toJson();
            std::replace(report_json.begin(), report_json.end(), '\n', ' ');
            std::replace(report_json.begin(), report_json.end(), '\r', ' ');
            std::cout << std::format(
                "{{\"type\":\"report\",\"status\":\"completed\",\"exitCode\":0,\"report\":{}}}\n",
                report_json) << std::flush;
            last_exit_code = 0;
        } else {
            const bool was_cancelled = cancel_flag.load(std::memory_order_acquire);
            const char* status_str = was_cancelled ? "cancelled" : "failed";
            const int exit_code = was_cancelled ? 130 : 1;
            std::cout << std::format(
                "{{\"type\":\"report\",\"status\":\"{}\",\"exitCode\":{},\"error\":\"{}\"}}\n",
                status_str, exit_code, cli::escapeJson(result.error().toString())) << std::flush;
            last_exit_code = exit_code;
        }
    }
    setLogCallback(logger, nullptr);
    return last_exit_code;
}
int runBuildRifeEngine(Logger& logger, const CliOptions& opts, const LanguageState& language) {
    rtx::NgxRemasterBridge bridge;
    std::string error;
    if (!bridge.open(&error)) {
        logError(logger, localizedMessage(language, StrId::CliBridgeLoadFailed, {{"detail", error}}));
        return 1;
    }
    if (!bridge.hasRifeApi()) {
        logError(logger, tr(language, StrId::CliRifeApiUnsupported));
        return 1;
    }
    const std::string onnx_str = opts.onnx_path.string();
    const std::string engine_str = opts.engine_path.string();
    const uint32_t opt_w = opts.opt_w > 0 ? static_cast<uint32_t>(opts.opt_w) : 1920u;
    const uint32_t opt_h = opts.opt_h > 0 ? static_cast<uint32_t>(opts.opt_h) : 1080u;

    std::cout << tr(language, StrId::CliBuildingRifeEngine) << "\n"
              << "  " << localizedMessage(language, StrId::CliOnnxLine, {{"path", onnx_str}}) << "\n"
              << "  " << localizedMessage(language, StrId::CliEngineLine, {{"path", engine_str}}) << "\n";
    const std::string width = std::to_string(opt_w);
    const std::string height = std::to_string(opt_h);
    std::cout << "  " << localizedMessage(language, StrId::CliProfileOptLine,
                                           {{"width", width}, {"height", height}}) << "\n";

    char log_buf[2048] = {};
    const int32_t res = bridge.buildRifeEngine(onnx_str.c_str(), engine_str.c_str(), opt_w, opt_h, log_buf, sizeof(log_buf));
    if (res != RTX_OK) {
        const std::string code = std::to_string(res);
        logError(logger, localizedMessage(language, StrId::CliBuildFailed,
                                          {{"code", code}, {"detail", log_buf}}));
        return 1;
    }
    std::cout << tr(language, StrId::CliBuildSucceeded) << "\n" << log_buf << "\n";
    return 0;
}
}  // namespace

#if defined(_WIN32)
namespace {

std::vector<std::string> utf8CommandLine(int* argc) {
    std::vector<std::string> arguments;
    const std::vector<std::wstring> wide = rtx::sys::parseCommandLineW(GetCommandLineW());
    arguments.reserve(wide.size());
    for (const auto& w : wide) {
        arguments.push_back(rtx::str::wideToUtf8(w));
    }
    *argc = static_cast<int>(arguments.size());
    return arguments;
}
}  // namespace
#endif

int rtxCliMain(int argc, char** argv) {
    rtx::initRuntimeEnvironment();
    // The CLI composition root owns the only logger of this process; every
    // service below borrows it.
    rtx::Logger logger = rtx::makeLogger();
    // ... and the language state. Every UI/CLI string below reads it, and worker
    // threads (progress, WebUI handlers) may share it, hence the atomic.
    rtx::LanguageState language = rtx::makeLanguageState();
    CliOptions opts{};
#if defined(_WIN32)
    int utf8_argc = 0;
    std::vector<std::string> utf8_arguments = utf8CommandLine(&utf8_argc);
    std::vector<char*> utf8_argv;
    utf8_argv.reserve(utf8_arguments.size());
    for (std::string& argument : utf8_arguments) {
        utf8_argv.push_back(argument.data());
    }
    if (utf8_argc > 0) {
        argc = utf8_argc;
        argv = utf8_argv.data();
    }
#endif
    std::string error;
    if (!parseOptions(language, argc, argv, error, opts)) {
        std::cerr << tr(language, StrId::CliErrorPrefix) << ": " << error << "\n";
        printHelp(language);
        return 2;
    }
    if (opts.quiet) {
        setLogLevel(logger, LogLevel::Error);
    } else if (opts.verbose) {
        setLogLevel(logger, LogLevel::Debug);
    } else {
        setLogLevel(logger, LogLevel::Info);
    }
    // --play --json keeps stderr logs: the JSON report owns stdout, and the WebUI player reads the
    // stderr tail to explain a failed playback process.
    if (opts.json && opts.mode != Mode::Play) {
        setConsoleLogEnabled(logger, false);
    }
    switch (opts.mode) {
        case Mode::Help:
            printHelp(language);
            return 0;
        case Mode::Version:
            std::cout << "CineRTX " << RTX_VERSION_STRING << "\n";
            return 0;
        case Mode::SchemaJson:
            std::cout << exportSchemaJson();
            return 0;
        case Mode::SessionStdio:
            return runSessionStdio(logger, language);
        case Mode::Probe:
            return runProbe(opts, language);
        case Mode::Container:
            return runHardwareMode(logger, opts, language);
        case Mode::BuildRifeEngine:
            return runBuildRifeEngine(logger, opts, language);
        case Mode::Play:
            if (opts.player_manual_gears && !opts.player_target_explicit) opts.player.target_fps = 0;
            // The recorded stream is the interpolated source stream: VSR, TrueHDR and auto gears would
            // only change what is displayed, so combining them with --play-output is refused, not ignored.
            if (!opts.play_output.empty() &&
                (opts.player.target_fps > 0 || opts.player.vsr_scale != PlayerVsrScale::Off ||
                 opts.player.truehdr)) {
                std::cerr << tr(language, StrId::CliErrorPrefix) << ": "
                          << localizedMessage(language, StrId::CliInvalidProfile,
                                              {{"detail", "--play-output requires --player-vsr-scale off "
                                                           "--player-truehdr off and manual gears"}})
                          << "\n";
                return 2;
            }
            return runPlaybackOnce(opts.play_path, opts.player, opts.play_seconds, opts.play_snapshot,
                                   opts.play_preview, opts.play_output, opts.json, logger);
        case Mode::WebUi:
#if defined(_WIN32)
            return rtx::web::runWebUiServer(opts.webui_port, opts.webui_state, logger, language);
#else
            std::cerr << tr(language, StrId::CliErrorPrefix) << ": --webui requires Windows\n";
            return 2;
#endif
        case Mode::None:
            break;
    }
    printHelp(language);
    return 2;
}
