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
#include "cli_internal.h"
#include "playback_cli.h"
#include "shim_probe.h"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "rtx/instance.h"
#include "rtx/sys_dynload.h"

extern "C" {
// Wake NVIDIA discrete GPU high performance profile on Optimus laptops
__declspec(dllexport) DWORD NvOptimusEnablement = 0x00000001;
}
#endif

namespace {
using namespace rtx;
using namespace rtx::cli;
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
#if defined(_WIN32)
    // One CineRTX instance per user: a transcode or WebUI launch either owns
    // the instance (guard held for the rest of the process) or asks the
    // running instance over the local control pipe (SPEC §3.6).
    rtx::UniqueHandle instance_mutex;
    if (opts.mode == Mode::Container || opts.mode == Mode::WebUi) {
        instance_mutex = rtx::instance::acquireMutex(rtx::instance::kMutexName);
    }
#endif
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
#if defined(_WIN32)
            return runContainerMode(logger, opts, language, instance_mutex);
#else
            return runHardwareMode(logger, opts, language);
#endif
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
            return runWebUiMode(logger, opts, language, instance_mutex);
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
