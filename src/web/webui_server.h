// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors
//
// D-3: embedded WebUI service (loopback HTTP/SSE) for `CineRTX.exe --webui`.

#pragma once

#include <filesystem>

#include "rtx/i18n.h"
#include "rtx/logger.h"

namespace rtx::web {

// Serves the embedded WebUI and JSON/SSE bridge on 127.0.0.1:<port> until the
// process is stopped. `state_path` is the JSON state document the server owns.
// `logger` is the process logger owned by the CLI composition root; the server
// borrows it for its whole lifetime. `language` is the composition root's
// language state, borrowed so profile ingestion can apply `ui.lang`.
[[nodiscard]] int runWebUiServer(int port, const std::filesystem::path& state_path,
                                 Logger& logger, LanguageState& language);

}  // namespace rtx::web
