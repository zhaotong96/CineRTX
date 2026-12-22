// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors

#include "rtx/playback_enhance.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <format>
#include <string>
#include <utility>

#include "rtx/enum_reflection.h"
#include "rtx/i18n.h"

namespace rtx {
namespace {

// Wire names of the player gears: one table drives both directions, and
// magic_enum checks at compile time that no enumerator is missing from it.
constexpr std::pair<PlayerVsrScale, const char*> kPlayerVsrScaleWireNames[] = {
    {PlayerVsrScale::Off, "off"}, {PlayerVsrScale::X1_5, "1.5x"}, {PlayerVsrScale::X2, "2x"},
    {PlayerVsrScale::X3, "3x"},   {PlayerVsrScale::X4, "4x"},
};
static_assert(magic_enum::enum_count<PlayerVsrScale>() == std::size(kPlayerVsrScaleWireNames),
              "PlayerVsrScale wire-name table must cover every enumerator");

constexpr std::pair<PlayerInterp, const char*> kPlayerInterpWireNames[] = {
    {PlayerInterp::Off, "off"},
    {PlayerInterp::Nvofa, "nvofa"},
    {PlayerInterp::Rife, "rife"},
};
static_assert(magic_enum::enum_count<PlayerInterp>() == std::size(kPlayerInterpWireNames),
              "PlayerInterp wire-name table must cover every enumerator");

template <typename Enum, std::size_t N>
std::string joinedWireNames(const std::pair<Enum, const char*> (&table)[N]) {
    std::string joined;
    for (const auto& [value, wire] : table) {
        (void)value;
        if (!joined.empty()) joined += '|';
        joined += wire;
    }
    return joined;
}

}  // namespace

double playerVsrRatio(PlayerVsrScale scale) noexcept {
    switch (scale) {
        case PlayerVsrScale::X1_5: return 1.5;
        case PlayerVsrScale::X2: return 2.0;
        case PlayerVsrScale::X3: return 3.0;
        case PlayerVsrScale::X4: return 4.0;
        case PlayerVsrScale::Off: break;
    }
    return 1.0;
}

std::pair<int32_t, int32_t> playerOutputSize(int32_t width, int32_t height, PlayerVsrScale scale) noexcept {
    const double ratio = playerVsrRatio(scale);
    if (ratio <= 1.0) return {width, height};
    const auto even = [](double value) {
        return static_cast<int32_t>(std::lround(value / 2.0)) * 2;
    };
    return {even(width * ratio), even(height * ratio)};
}

std::optional<PlayerVsrScale> parsePlayerVsrScale(std::string_view token) noexcept {
    for (const auto& [scale, wire] : kPlayerVsrScaleWireNames) {
        if (token == wire) return scale;
    }
    return std::nullopt;
}

std::optional<PlayerInterp> parsePlayerInterp(std::string_view token) noexcept {
    for (const auto& [interp, wire] : kPlayerInterpWireNames) {
        if (token == wire) return interp;
    }
    return std::nullopt;
}

bool validPlayerInterpFactor(int32_t factor) noexcept {
    return factor >= kPlayerInterpFactorMin && factor <= kPlayerInterpFactorMax;
}

std::string_view playerVsrScaleToken(PlayerVsrScale scale) noexcept {
    for (const auto& [value, wire] : kPlayerVsrScaleWireNames) {
        if (value == scale) return wire;
    }
    return "off";
}

std::string_view playerInterpToken(PlayerInterp interp) noexcept {
    for (const auto& [value, wire] : kPlayerInterpWireNames) {
        if (value == interp) return wire;
    }
    return "off";
}

bool validPlayerTargetFps(int32_t fps) noexcept {
    return fps == 0 || (fps >= 1 && fps <= 240);
}

std::pair<PlayerVsrScale, int32_t> playerVsrRung(int32_t rung) noexcept {
    static constexpr std::array<std::pair<PlayerVsrScale, int32_t>, kPlayerVsrRungCount> kLadder{{
        {PlayerVsrScale::X4, 4},
        {PlayerVsrScale::X4, 2},
        {PlayerVsrScale::X3, 2},
        {PlayerVsrScale::X2, 2},
        {PlayerVsrScale::X1_5, 1},
        {PlayerVsrScale::Off, 1},
    }};
    return kLadder[static_cast<size_t>(std::clamp(rung, 0, kPlayerVsrRungCount - 1))];
}

int32_t playerStartVsrRung(int32_t source_height) noexcept {
    constexpr int32_t kOffRung = kPlayerVsrRungCount - 1;
    if (source_height <= 0 || source_height >= kPlayerVsrEnableHeight) return kOffRung;
    for (int32_t rung = 0; rung < kOffRung; ++rung) {
        if (source_height * playerVsrRatio(playerVsrRung(rung).first) <= kPlayerOutputHeightCap) return rung;
    }
    return kOffRung - 1;
}

PlayerEnhancement resolvePlayerGears(const PlayerEnhancement& requested, double source_fps,
                                     const PlayerAutoGear& gear) noexcept {
    if (requested.target_fps <= 0) return requested;
    const auto [vsr_rung, interp_drop, nvofa] = gear;
    PlayerEnhancement out = requested;
    const auto [scale, quality] = playerVsrRung(vsr_rung);
    out.vsr_scale = scale;
    out.vsr_quality = quality;
    out.interp = PlayerInterp::Off;
    // A source within 2% of the target counts as reaching it; interpolation would only add cost.
    if (source_fps <= 0.0 || source_fps >= 0.98 * requested.target_fps) return out;
    int32_t base_factor = 4;
    for (int32_t factor = 2; factor <= 4; ++factor) {
        if (source_fps * factor >= requested.target_fps) {
            base_factor = factor;
            break;
        }
    }
    out.interp = nvofa ? PlayerInterp::Nvofa : PlayerInterp::Rife;
    out.interp_factor = std::max(2, base_factor - interp_drop);
    return out;
}

double playerGoalFps(const PlayerEnhancement& resolved, double source_fps) noexcept {
    const double factor = resolved.interp == PlayerInterp::Off ? 1.0 : static_cast<double>(resolved.interp_factor);
    return std::min(static_cast<double>(resolved.target_fps), source_fps * factor);
}

PlayerAutoGear nextPlayerAutoGear(const PlayerEnhancement& requested, double source_fps, int32_t source_height,
                                  const PlayerAutoGear& gear, double measured_fps) noexcept {
    if (requested.target_fps <= 0) return gear;
    const double goal = playerGoalFps(resolvePlayerGears(requested, source_fps, gear), source_fps);
    if (measured_fps >= 0.95 * goal) return gear;
    const auto [vsr_rung, interp_drop, switched] = gear;
    const bool vsr_off = vsr_rung >= kPlayerVsrRungCount - 1;
    if (!switched && (vsr_rung != playerStartVsrRung(source_height) || vsr_off)) {
        return {playerStartVsrRung(source_height), interp_drop, true};
    }
    if (!vsr_off) return {vsr_rung + 1, interp_drop, switched};
    const PlayerAutoGear dropped{vsr_rung, interp_drop + 1, switched};
    return playerGoalFps(resolvePlayerGears(requested, source_fps, dropped), source_fps) < goal ? dropped : gear;
}

double playerPeakNits(std::optional<double> display_nits) noexcept {
    return display_nits.value_or(1000.0);
}

std::optional<double> playerPeakNitsFromDisplay(float max_full_frame_luminance, float max_luminance) noexcept {
    const float nits = max_full_frame_luminance > 0.0f ? max_full_frame_luminance : max_luminance;
    if (!(nits >= 400.0f)) return std::nullopt;  // also rejects NaN
    return std::clamp(static_cast<double>(nits), static_cast<double>(kPlayerPeakNitsMin),
                      static_cast<double>(kPlayerPeakNitsMax));
}

int32_t playerBridgePeakNits(const PlayerEnhancement& requested, std::optional<double> display_nits) noexcept {
    const double nits = requested.peak_nits.value_or(playerPeakNits(display_nits));
    return playerPeakNitsClamp(static_cast<int32_t>(std::lround(nits)));
}

std::string exportPlayerSchemaJson() {
    const PlayerEnhancement defaults{};
    return std::format(
        "{{\n"
        "    \"defaults\": {{\"interp\": \"{}\", \"interpFactor\": \"{}\", \"rifeEngine\": \"\"}},\n"
        "    \"params\": [\n"
        "      {{\"key\": \"interp\", \"cli\": \"--player-interp\", \"type\": \"enum\", \"labelId\": \"{}\", "
        "\"default\": \"{}\", \"options\": [\"off\", \"nvofa\", \"rife\"], "
        "\"optionLabelIds\": {{\"off\": \"{}\", \"nvofa\": \"{}\", \"rife\": \"{}\"}}}},\n"
        "      {{\"key\": \"interpFactor\", \"cli\": \"--player-interp-factor\", \"type\": \"enum\", \"labelId\": \"{}\", "
        "\"default\": \"{}\", \"options\": [\"2\", \"3\", \"4\"]}},\n"
        "      {{\"key\": \"rifeEngine\", \"cli\": \"--player-rife-engine\", \"type\": \"string\", \"labelId\": \"{}\", "
        "\"default\": \"\"}}\n"
        "    ]\n"
        "  }}",
        playerInterpToken(defaults.interp), defaults.interp_factor,
        strIdName(StrId::PlayerInterp), playerInterpToken(defaults.interp), strIdName(StrId::PlayerOptOff),
        strIdName(StrId::PlayerOptNvofa), strIdName(StrId::PlayerOptRife),
        strIdName(StrId::PlayerInterpFactor), defaults.interp_factor,
        strIdName(StrId::WuiParamRifeEngine));
}

std::string formatPlayerCliHelp(const LanguageState& language) {
    const auto line = [&language](std::string_view flag, StrId label) {
        return std::format("  {:<38}{}\n", flag, tr(language, label));
    };
    return line("--player-vsr-scale <" + joinedWireNames(kPlayerVsrScaleWireNames) + ">",
                StrId::PlayerVsrScale) +
           line("--player-vsr-quality <1-4>", StrId::ParamVsrQuality) +
           line("--player-truehdr <on|off>", StrId::ParamTrueHdr) +
           line("--player-interp <" + joinedWireNames(kPlayerInterpWireNames) + ">", StrId::PlayerInterp) +
           line("--player-interp-factor <2|3|4>", StrId::PlayerInterpFactor) +
           line(std::format("--player-peak-nits <{}-{}>", kPlayerPeakNitsMin, kPlayerPeakNitsMax), StrId::ParamPeakNits) +
           line("--player-target-fps <0-240>", StrId::WuiParamFps) +
           line("--player-rife-engine <path>", StrId::WuiParamRifeEngine);
}

}  // namespace rtx
