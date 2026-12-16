// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors
//
// Phase 14 (P-6): value-semantic UI node list and deterministic two-phase layout.
// Text measurement is delegated to DirectWrite, loaded on demand through
// sys_dynload, so the static import table is untouched and no new control
// classes are introduced (AuditTypes budget).

#pragma once

#include <cstdint>
#include <span>
#include <string_view>

namespace rtx::ui {

enum class UiNodeKind : std::uint8_t {
    Label = 0,        // wrapped text row
    Toggle,           // check box sized row
    Slider,           // track sized row
    ScrollContainer,  // viewport claiming the following child_count nodes
    PipelineCard,     // pipeline stage card (P-13); arranged horizontally by its track
};

// @rtx-type-justification
// Category: Domain-Model
// Why-Std-Fails: A flat, indexable node list with per-node measured and arranged geometry has no standard-library equivalent; tuples would erase the named fields that the two layout passes address directly.
// Invariant: layoutColumn() fills x/y/width/height for every node; a ScrollContainer owns the child_count nodes that follow it in the same span and clips them to its viewport.

struct UiNode {
    UiNodeKind kind = UiNodeKind::Label;
    std::wstring_view text{};       // Label display text (borrowed, not owned)
    std::uint32_t child_count = 0;  // ScrollContainer: number of following nodes it owns
    float min_height = 0.0f;        // control minimum height at 96 DPI
    float scroll_offset = 0.0f;     // ScrollContainer: desired input, clamped output
    bool draggable = false;         // PipelineCard: the user may reorder this card

    // Arrange results in physical pixels at the layout DPI.
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
    float content_height = 0.0f;    // ScrollContainer: summed child heights
};

// Wrapped height in pixels of `text` at `max_width` for `dpi`, measured by
// DirectWrite.  Returns 0 when the text layer is unavailable.
[[nodiscard]] float measureTextHeight(std::wstring_view text, float max_width, std::uint32_t dpi) noexcept;

// Two-phase layout.  Phase 1 measures every node against available_width;
// phase 2 arranges the column, aggregates ScrollContainer content heights and
// clamps scroll offsets.  Children of a ScrollContainer are positioned inside
// its viewport; the outer flow advances by the container height only.
void layoutColumn(std::span<UiNode> nodes, float available_width, std::uint32_t dpi) noexcept;

// Draws `text` clipped to the [left, top, right, bottom) rectangle of `hdc` (an
// HDC passed as void*) through Direct2D and DirectWrite loaded on demand via
// sys_dynload.  `rgb` is 0xRRGGBB.  Returns false when the layer is unavailable.
[[nodiscard]] bool drawText(void* hdc, int left, int top, int right, int bottom,
                           std::wstring_view text, std::uint32_t dpi, std::uint32_t rgb) noexcept;

}  // namespace rtx::ui
