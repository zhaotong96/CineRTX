// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors

#ifndef RTX_GUI_WORKSTATION_CANVAS_INTERNAL_H
#define RTX_GUI_WORKSTATION_CANVAS_INTERNAL_H

#include "workstation_canvas.h"

namespace rtx::gui {

inline constexpr wchar_t kTimelineCanvasClass[] = L"RTXTimelineCanvasWnd";
// P-13: pipeline card canvas.  Dragging swaps only the candidate track held in
// the app; no GPU resource is touched until (and unless) the drop is applied.
inline constexpr wchar_t kPipelineCanvasClass[] = L"RTXPipelineCanvasWnd";

// Timeline span shared by the timeline canvas geometry and the NLE timecode.
[[nodiscard]] int64_t effectiveTimelineSpan(const WorkstationApp& app,
                                            const rtx::NleProject& project) noexcept;

void syncPlayerGearCombos(HWND hwnd);

}  // namespace rtx::gui

#endif  // RTX_GUI_WORKSTATION_CANVAS_INTERNAL_H
