// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors
//
// D-3: embedded WebUI service (loopback HTTP/SSE) for `CineRTX.exe --webui`.

#pragma once

#include <filesystem>
#include <functional>
#include <string>

#include "rtx/i18n.h"
#include "rtx/job_queue.h"
#include "rtx/logger.h"

namespace rtx::web {

// Serves the embedded WebUI and JSON/SSE bridge on 127.0.0.1:<port> until the
// process is stopped. `state_path` is the JSON state document the server owns.
// `logger` is the process logger owned by the composition root; the server
// borrows it for its whole lifetime. `language` is the composition root's
// language state, borrowed so profile ingestion can apply `ui.lang`. `queue` is
// the instance's single job queue, borrowed: the service submits and mirrors
// jobs but never creates or stops it. `restore_pending` re-enqueues the state
// document's pending jobs and must only be set when the caller owns `queue`.
[[nodiscard]] int runWebUiServer(int port, const std::filesystem::path& state_path,
                                 Logger& logger, LanguageState& language,
                                 EncoderJobQueue& queue, bool restore_pending);

// Starts the same service on its own thread for a running instance. Returns a
// stop function (empty when startup failed); `url_out` receives the bound URL.
// The stop function joins the service thread and must run before the queue and
// logger are destroyed.
[[nodiscard]] std::function<void()> startWebUi(int port,
                                               const std::filesystem::path& state_path,
                                               Logger& logger, LanguageState& language,
                                               EncoderJobQueue& queue, bool restore_pending,
                                               std::string& url_out);

}  // namespace rtx::web
