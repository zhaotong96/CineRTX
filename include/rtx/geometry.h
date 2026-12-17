// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors

#pragma once

#include <cstdint>
#include <iterator>
#include <optional>
#include <string_view>
#include <tuple>
#include <utility>

#include "rtx/enum_reflection.h"

namespace rtx {

enum class GeometryTargetMode : int32_t {
    AutoDirect = 0,  // Mode A: Portrait 4K (2160x3840) if src W < H, else Landscape 4K (3840x2160)
    Pillarbox = 1,   // Mode B: 3840x2160 canvas, center effective video with studio black padding
};

// Wire names of GeometryTargetMode: one table drives both directions, and
// magic_enum checks at compile time that no enumerator is missing from it.
inline constexpr std::pair<GeometryTargetMode, const char*> kGeometryTargetModeWireNames[] = {
    {GeometryTargetMode::AutoDirect, "auto"},
    {GeometryTargetMode::Pillarbox, "pillarbox"},
};
static_assert(magic_enum::enum_count<GeometryTargetMode>() == std::size(kGeometryTargetModeWireNames),
              "GeometryTargetMode wire-name table must cover every enumerator");
// HwTranscodeOptions::geometry_mode carries these values across the ABI.
static_assert(static_cast<int32_t>(GeometryTargetMode::AutoDirect) == 0 &&
              static_cast<int32_t>(GeometryTargetMode::Pillarbox) == 1,
              "GeometryTargetMode integer values are part of the HwTranscodeOptions ABI");

// Unknown modes fall back to the AutoDirect wire name, matching the default.
[[nodiscard]] constexpr const char* geometryTargetModeName(GeometryTargetMode mode) noexcept {
    for (const auto& [value, wire] : kGeometryTargetModeWireNames) {
        if (value == mode) return wire;
    }
    return "auto";
}
[[nodiscard]] constexpr std::optional<GeometryTargetMode> geometryTargetModeFromName(
    std::string_view name) noexcept {
    for (const auto& [value, wire] : kGeometryTargetModeWireNames) {
        if (name == wire) return value;
    }
    return std::nullopt;
}

// Phase 12 (Wave 12.2-B2): tuple alias replaces passive GeometryResult bag.
// (canvas_width, canvas_height, scaled_width, scaled_height,
//  offset_x, offset_y, pillarbox_left, pillarbox_right, is_portrait)
using GeometryResult = std::tuple<int, int, int, int, int, int, int, int, bool>;

GeometryResult calculateSmartGeometry(int src_w, int src_h,
                                      GeometryTargetMode mode = GeometryTargetMode::AutoDirect,
                                      int user_target_w = 0, int user_target_h = 0);

}  // namespace rtx
