// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors

#include "cli_internal.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <format>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "rtx/hw_transcode.h"
#include "rtx/i18n.h"
#include "rtx/instance.h"
#include "rtx/job_queue.h"
#include "rtx/logger.h"
#include "rtx/ngx_remaster.h"
#include "rtx/param_schema.h"
#include "rtx/playback_enhance.h"
#include "rtx/status.h"
#include "rtx/string_utils.h"
#include "shim/ngx_bridge_abi.h"
#include "shim_probe.h"
#if defined(_WIN32)
#include "webui_server.h"
#endif

namespace rtx::cli {

namespace {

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

}  // namespace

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

namespace {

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

}  // namespace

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

#if defined(_WIN32)
namespace {

// One reply of the instance transcode protocol, rendered like a locally run
// transcode. The terminal `done` reply yields the job's exit code.
std::optional<int> printTranscodeReply(const rtx::json::Json& reply, bool json, bool quiet,
                                      const LanguageState& language) {
    const std::string event = reply.value("event", std::string());
    if (event == "queued") {
        if (!quiet && !json) {
            std::cout << "job " << reply.value("jobId", std::string()) << " queued\n"
                      << std::flush;
        }
        return std::nullopt;
    }
    if (event == "waiting") {
        if (!quiet && !json) {
            std::cout << "GPU gate busy: waiting for the running job to finish...\n"
                      << std::flush;
        }
        return std::nullopt;
    }
    if (event == "progress") {
        if (quiet || json) return std::nullopt;
        const double pct = reply.value("pct", 0.0);
        const auto frames = reply.value("frames", std::uint64_t{0});
        const auto total = reply.value("total", std::uint64_t{0});
        const double fps = reply.value("fps", 0.0);
        const std::string percent = std::format("{:5.1f}", pct);
        const std::string fps_text = std::format("{:5.1f}", fps);
        if (total > 0) {
            std::cout << localizedMessage(language, StrId::CliProgressKnown,
                                          {{"percent", percent},
                                           {"encoded", std::to_string(frames)},
                                           {"total", std::to_string(total)},
                                           {"fps", fps_text}})
                      << std::flush;
        } else {
            std::cout << localizedMessage(language, StrId::CliProgressUnknown,
                                          {{"encoded", std::to_string(frames)},
                                           {"fps", fps_text}})
                      << std::flush;
        }
        return std::nullopt;
    }
    if (event != "done") return std::nullopt;
    const int exit_code = reply.value("exitCode", 1);
    if (json) {
        const auto report = reply.find("report");
        if (report != reply.end() && report->is_string()) {
            std::cout << report->get<std::string>() << "\n";
        }
    } else {
        if (!quiet) std::cout << "\n";
        if (exit_code != 0) {
            std::cerr << tr(language, StrId::CliErrorPrefix) << ": "
                      << reply.value("error", std::string("transcode failed")) << "\n";
        }
    }
    return exit_code;
}

rtx::json::Json transcodeRequest(const CliOptions& opts) {
    const auto profile = rtx::json::parseJson(rtx::profileToJson(opts.profile));
    return rtx::json::Json{{"op", "transcode"},
                          {"profile", profile.value_or(rtx::json::Json::object())}};
}

void stopInstanceServer(std::jthread& server, std::function<void()>& webui_stop) {
    rtx::instance::stopServer(server, rtx::instance::kPipeName);
    if (webui_stop) webui_stop();
}

int runRemoteTranscode(const CliOptions& opts, const LanguageState& language) {
    rtx::instance::Pipe pipe = rtx::instance::connectPipe(rtx::instance::kPipeName);
    if (!pipe.first) {
        std::cerr << "CineRTX instance is unreachable on the local control pipe\n";
        return 1;
    }
    if (!rtx::instance::sendLine(pipe.first, rtx::instance::encodeLine(transcodeRequest(opts)))) {
        return 1;
    }
    int exit_code = 1;
    for (;;) {
        const std::optional<std::string> line = rtx::instance::readLine(pipe);
        if (!line) break;
        const auto reply = rtx::instance::decodeLine(*line);
        if (!reply) continue;
        if (const std::optional<int> code =
                printTranscodeReply(*reply, opts.json, opts.quiet, language)) {
            exit_code = *code;
        }
    }
    return exit_code;
}

int runLocalTranscode(Logger& logger, const CliOptions& opts, LanguageState& language) {
    // The process queue is the GPU gate; CLI, WebUI and pipe-submitted jobs
    // all wait in it.
    rtx::EncoderJobQueue queue(logger);
    std::mutex webui_mutex;
    std::function<void()> webui_stop;
    std::string webui_url;
    int webui_port = 0;
    std::filesystem::path webui_state;
    const auto webui = [&](int port, const std::filesystem::path& state,
                           std::string& error) -> std::optional<std::string> {
        std::lock_guard<std::mutex> lock(webui_mutex);
        if (!webui_stop) {
            std::string url;
            std::function<void()> stop =
                rtx::web::startWebUi(port, state, logger, language, queue, false, url);
            if (!stop) return std::nullopt;
            webui_stop = std::move(stop);
            webui_url = std::move(url);
            webui_port = port;
            webui_state = state;
            return webui_url;
        }
        return rtx::instance::reuseWebUi(webui_port, webui_state, webui_url, port, state, error);
    };
    std::jthread server([&](std::stop_token stop) {
        if (!rtx::instance::serve(
                rtx::instance::kPipeName,
                [&](const rtx::json::Json& request, const rtx::instance::Emit& emit,
                    std::stop_token request_stop) {
                    rtx::instance::handleRequest(
                        request, emit, queue, language,
                        [](const std::optional<std::filesystem::path>&) { return false; },
                        webui, request_stop);
                },
                stop)) {
            rtx::logError(logger,
                          "instance: cannot create an owner-only control pipe; later launches "
                          "cannot reach this process");
        }
    });
    const rtx::instance::Emit emit = [&](const rtx::json::Json& reply) {
        (void)printTranscodeReply(reply, opts.json, opts.quiet, language);
        return true;
    };
    const int exit_code = rtx::instance::runQueuedTranscode(
        queue, language, transcodeRequest(opts), emit, std::stop_token{});
    queue.stopQueue(true);
    stopInstanceServer(server, webui_stop);
    return exit_code;
}

int requestWebUi(const CliOptions& opts) {
    rtx::instance::Pipe pipe = rtx::instance::connectPipe(rtx::instance::kPipeName);
    if (!pipe.first) {
        std::cerr << "CineRTX instance is unreachable on the local control pipe\n";
        return 1;
    }
    const rtx::json::Json request{{"op", "webui"},
                                  {"port", opts.webui_port},
                                  {"state", rtx::str::pathToUtf8(opts.webui_state)}};
    if (!rtx::instance::sendLine(pipe.first, rtx::instance::encodeLine(request))) return 1;
    const std::optional<std::string> line = rtx::instance::readLine(pipe);
    const auto reply = line ? rtx::instance::decodeLine(*line) : std::nullopt;
    if (!reply) return 1;
    if (reply->value("ok", false)) {
        std::cout << "CineRTX WebUI -> " << reply->value("url", std::string()) << "\n";
        return 0;
    }
    std::cerr << "FATAL: " << reply->value("error", std::string("WebUI request failed")) << "\n";
    return 1;
}

int runLocalWebUi(Logger& logger, const CliOptions& opts, LanguageState& language) {
    rtx::EncoderJobQueue queue(logger);
    const std::string url =
        std::format("http://127.0.0.1:{}/", std::clamp(opts.webui_port, 1, 65535));
    std::function<void()> no_webui;
    std::jthread server([&](std::stop_token stop) {
        if (!rtx::instance::serve(
                rtx::instance::kPipeName,
                [&](const rtx::json::Json& request, const rtx::instance::Emit& emit,
                    std::stop_token request_stop) {
                    rtx::instance::handleRequest(
                        request, emit, queue, language,
                        [](const std::optional<std::filesystem::path>&) { return false; },
                        [url, port = opts.webui_port, state = opts.webui_state](
                            int requested_port, const std::filesystem::path& requested_state,
                            std::string& error) -> std::optional<std::string> {
                            return rtx::instance::reuseWebUi(port, state, url, requested_port,
                                                            requested_state, error);
                        },
                        request_stop);
                },
                stop)) {
            rtx::logError(logger,
                          "instance: cannot create an owner-only control pipe; later launches "
                          "cannot reach this process");
        }
    });
    const int exit_code = rtx::web::runWebUiServer(opts.webui_port, opts.webui_state, logger,
                                                   language, queue, true);
    stopInstanceServer(server, no_webui);
    return exit_code;
}

}  // namespace

int runContainerMode(Logger& logger, const CliOptions& opts, LanguageState& language,
                     rtx::UniqueHandle& instance_mutex) {
    if (!instance_mutex) return runRemoteTranscode(opts, language);
    return runLocalTranscode(logger, opts, language);
}

int runWebUiMode(Logger& logger, const CliOptions& opts, LanguageState& language,
                 rtx::UniqueHandle& instance_mutex) {
    if (!instance_mutex) return requestWebUi(opts);
    return runLocalWebUi(logger, opts, language);
}
#endif  // _WIN32

}  // namespace rtx::cli
