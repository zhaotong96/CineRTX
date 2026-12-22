// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors

#pragma once

#include <filesystem>
#include <string>

#include "rtx/i18n.h"
#include "rtx/logger.h"
#include "rtx/param_schema.h"
#include "rtx/playback_enhance.h"
#include "rtx/raii_owners.h"

namespace rtx::cli {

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

void printHelp(const LanguageState& language);
bool parseOptions(LanguageState& language, int argc, char** argv, std::string& error,
                  CliOptions& opts);
int runProbe(const CliOptions& opts, const LanguageState& language);
int runHardwareMode(Logger& logger, const CliOptions& opts, const LanguageState& language);
int runSessionStdio(Logger& logger, LanguageState& language);
int runBuildRifeEngine(Logger& logger, const CliOptions& opts, const LanguageState& language);

#if defined(_WIN32)
// Transcode and WebUI entry points behind the single-instance arbitration:
// `instance_mutex` is the named-mutex guard when this process is the instance
// and empty when a running instance must be asked instead.
int runContainerMode(Logger& logger, const CliOptions& opts, LanguageState& language,
                     rtx::UniqueHandle& instance_mutex);
int runWebUiMode(Logger& logger, const CliOptions& opts, LanguageState& language,
                 rtx::UniqueHandle& instance_mutex);
#endif

}  // namespace rtx::cli
