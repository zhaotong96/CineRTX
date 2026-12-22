// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors
//
// P-3 playback enhancement gears shared by Win32, CLI and WebUI (SPEC 3.3).

#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string_view>
#include <utility>

#include "rtx/i18n.h"
#include "rtx/types.h"

namespace rtx {

enum class PlayerVsrScale : uint8_t { Off = 0, X1_5 = 1, X2 = 2, X3 = 3, X4 = 4 };
enum class PlayerInterp : uint8_t { Off = 0, Nvofa = 1, Rife = 2 };

// @rtx-type-justification
// Category: Domain-Model
// Why-Std-Fails: 三个前端共享的播放增强挡位参数包需要具名字段与默认值，std::tuple 无法表达字段语义，会让超分、TrueHDR 与插帧的含义在 CLI、WebUI 与 Win32 之间漂移。
// Invariant: 字段取值只来自 parsePlayerVsrScale、parsePlayerInterp、validPlayerInterpFactor 与 validPlayerTargetFps 允许的集合；target_fps 为 0 时挡位为手动，否则由 resolvePlayerGears 按目标帧率解析超分与插帧。peak_nits 为空表示用户未输入，由显示器检测值（失败为 1000）提供默认。
struct PlayerEnhancement {
    PlayerVsrScale vsr_scale = PlayerVsrScale::Off;
    int32_t vsr_quality = 4;  // NVIDIA VSR quality level, 1..4
    bool truehdr = true;
    PlayerInterp interp = PlayerInterp::Off;
    int32_t interp_factor = 2;  // 2..4
    std::optional<double> peak_nits = std::nullopt;  // empty: no user input, follow display detection
    int32_t target_fps = 60;  // 0 = N/A (manual gears); otherwise the output rate auto gears aim for
    std::filesystem::path rife_engine;  // empty selects the default engine resolution
};

[[nodiscard]] double playerVsrRatio(PlayerVsrScale scale) noexcept;

// Output size of a VSR gear: source size times the ratio, rounded to even luma dimensions.
[[nodiscard]] std::pair<int32_t, int32_t> playerOutputSize(int32_t width, int32_t height,
                                                           PlayerVsrScale scale) noexcept;

[[nodiscard]] std::optional<PlayerVsrScale> parsePlayerVsrScale(std::string_view token) noexcept;
[[nodiscard]] std::optional<PlayerInterp> parsePlayerInterp(std::string_view token) noexcept;
inline constexpr int32_t kPlayerInterpFactorMin = 2;
inline constexpr int32_t kPlayerInterpFactorMax = 4;
[[nodiscard]] bool validPlayerInterpFactor(int32_t factor) noexcept;
[[nodiscard]] std::string_view playerVsrScaleToken(PlayerVsrScale scale) noexcept;
[[nodiscard]] std::string_view playerInterpToken(PlayerInterp interp) noexcept;
[[nodiscard]] bool validPlayerTargetFps(int32_t fps) noexcept;  // 0 (N/A) or 1..240

// Player gear combo order and target-rate options (0 = N/A); the Win32 player lists exactly these.
inline constexpr std::array<PlayerVsrScale, 5> kPlayerVsrScaleOrder{
    PlayerVsrScale::Off, PlayerVsrScale::X1_5, PlayerVsrScale::X2, PlayerVsrScale::X3, PlayerVsrScale::X4};
inline constexpr std::array<PlayerInterp, 3> kPlayerInterpOrder{
    PlayerInterp::Off, PlayerInterp::Nvofa, PlayerInterp::Rife};
inline constexpr std::array<int32_t, 5> kPlayerTargetFpsOptions{0, 24, 30, 60, 120};

// Auto VSR ladder, best quality first; the last rung is Off. Rungs beyond the ladder clamp to it.
inline constexpr int32_t kPlayerVsrRungCount = 6;
// Returns {scale, quality} of the rung.
[[nodiscard]] std::pair<PlayerVsrScale, int32_t> playerVsrRung(int32_t rung) noexcept;
// Output height an auto VSR rung may not exceed; the 4K output target.
inline constexpr int32_t kPlayerOutputHeightCap = 2160;
// Sources at or above this height (90% of the cap) get no super-resolution.
inline constexpr int32_t kPlayerVsrEnableHeight = 1944;
// Start rung for a source height: the first rung whose output height stays within kPlayerOutputHeightCap; when no
// rung fits below kPlayerVsrEnableHeight, rung 4 (1.5x q1) is used and the output overshoots the cap.
// Height alone decides, so landscape and portrait sources follow the same rule.
[[nodiscard]] int32_t playerStartVsrRung(int32_t source_height) noexcept;

// Auto gear state: {VSR rung, interpolation drop, RIFE switched to NVOFA}.
using PlayerAutoGear = std::tuple<int32_t, int32_t, bool>;
[[nodiscard]] inline PlayerAutoGear playerStartAutoGear(int32_t source_height) noexcept {
    return {playerStartVsrRung(source_height), 0, false};
}
// Auto gears (target_fps > 0): the VSR rung sets super-resolution; interpolation starts on RIFE and is NVOFA once the
// governor switched (third element), at the smallest factor in {2,3,4} whose output reaches target_fps (or off when
// the source already reaches it), lowered by the drop down to factor 2. Manual gears (target_fps 0) pass through.
[[nodiscard]] PlayerEnhancement resolvePlayerGears(const PlayerEnhancement& requested, double source_fps,
                                                   const PlayerAutoGear& gear) noexcept;
// Output rate the resolved gears aim for: min(target_fps, source_fps * interpolation factor).
[[nodiscard]] double playerGoalFps(const PlayerEnhancement& resolved, double source_fps) noexcept;
// Governor: when the measured output rate is below 95% of the goal, takes the first available action:
// (a) once: restore the start VSR rung and switch RIFE to NVOFA, when VSR left the start rung or started off;
// (b) step VSR down one rung; (c) once VSR is off, drop the interpolation factor, only if that lowers the goal.
// Stops (returns `gear`) when no action applies.
[[nodiscard]] PlayerAutoGear nextPlayerAutoGear(const PlayerEnhancement& requested, double source_fps,
                                               int32_t source_height, const PlayerAutoGear& gear,
                                               double measured_fps) noexcept;

// Peak luminance the gears run at: the display's when detected, else the default (1000 nits).
[[nodiscard]] double playerPeakNits(std::optional<double> display_nits) noexcept;
// DXGI output luminance (nits) as a usable peak: MaxFullFrameLuminance, else MaxLuminance. Nothing below the gear
// minimum (400 nits: an SDR or unreported display); clamped to the gear maximum (4000 nits).
[[nodiscard]] std::optional<double> playerPeakNitsFromDisplay(float max_full_frame_luminance,
                                                              float max_luminance) noexcept;
// Peak luminance the playback bridge runs at: the user-entered value when present, else the display-detected
// value (1000 when detection fails); clamped into the shared player range.
[[nodiscard]] int32_t playerBridgePeakNits(const PlayerEnhancement& requested,
                                          std::optional<double> display_nits) noexcept;
// Clamp an explicit peak-luminance value into the shared player range.
[[nodiscard]] constexpr int32_t playerPeakNitsClamp(int32_t nits) noexcept {
    return nits < kPlayerPeakNitsMin ? kPlayerPeakNitsMin
                                    : (nits > kPlayerPeakNitsMax ? kPlayerPeakNitsMax : nits);
}

// `player` object of --schema-json: defaults, labels (i18n StrId names) and option tokens for the gears.
[[nodiscard]] std::string exportPlayerSchemaJson();
// CLI help lines for the player gear flags, with localised labels.
[[nodiscard]] std::string formatPlayerCliHelp(const LanguageState& language);

}  // namespace rtx
