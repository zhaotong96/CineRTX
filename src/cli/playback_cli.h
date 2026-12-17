// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors

#pragma once

#include <filesystem>

#include "rtx/logger.h"
#include "rtx/playback_enhance.h"

namespace rtx {

// Plays one media file through the enhanced playback pipeline for `seconds`, then pauses and reports the frame
// counters and the gears actually applied. A non-empty snapshot path receives the latest preview as a BMP. A
// non-empty preview path is rewritten about four times a second while playing, so a poller can follow the output.
// A non-empty output path records the presented stream as a fragmented MP4 that a browser can play while it grows.
[[nodiscard]] int runPlaybackOnce(const std::filesystem::path& media, const PlayerEnhancement& gears, int seconds,
                                  const std::filesystem::path& snapshot, const std::filesystem::path& preview,
                                  const std::filesystem::path& output, bool json, Logger& logger);

}  // namespace rtx
