// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors

#pragma once

#include <array>
#include <span>
#include <string_view>

namespace rtx::gui {

// Must stay in sync with the media filter in rtx_gui.cpp (makeMediaFilter).
inline constexpr std::array<std::wstring_view, 16> kMediaExtensions{
    L".mp4", L".mkv", L".mov", L".webm", L".avi", L".ts",  L".m2ts", L".flv",
    L".mxf", L".wmv", L".asf", L".mpg",  L".mpeg", L".vob", L".rmvb", L".ivf"};

// Registers exePath as an "Open with" candidate for the given extensions under
// <applicationsRoot>\<exe file name>. Writes only that per-user application key, so Windows keeps
// the user's default app: no per-extension default and no UserChoice are touched.
[[nodiscard]] bool registerOpenWithCandidates(std::wstring_view applicationsRoot, std::wstring_view exePath,
                                              std::span<const std::wstring_view> extensions);

}  // namespace rtx::gui
