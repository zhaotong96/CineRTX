// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors

#include "cli_internal.h"

#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>

#include "rtx/geometry.h"
#include "rtx/i18n.h"
#include "rtx/param_schema.h"
#include "rtx/playback_enhance.h"
#include "rtx/string_utils.h"
#include "shim_probe.h"

namespace rtx::cli {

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
namespace {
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
        gears.peak_nits = static_cast<double>(number);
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
}  // namespace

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

}  // namespace rtx::cli
