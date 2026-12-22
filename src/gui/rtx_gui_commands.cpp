// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors

#include "rtx_gui_internal.h"

#include "rtx/sys_dynload.h"

namespace rtx::gui {

namespace {

constexpr UINT kTbmSetRangeMax = WM_USER + 8;

}  // namespace

void applyProbedMedia(HWND hwnd, const std::filesystem::path& path) {
    auto& app = rtx::gui::requireApp(hwnd);
    if (!path.empty()) {
        if (auto demux = rtx::makeFfmpegDemuxer()) {
            if (auto probed = demux->open(path); probed.has_value()) {
                app.playbackInfo = probed.value();
            }
        }
    }
    const auto [media_w, media_h, media_dur, media_ok] = rtx::gui::probeMediaFile(path);
    if (media_ok) {
        app.srcWidth = media_w;
        app.srcHeight = media_h;
        app.mediaDurationFlicks = media_dur;
        const int64_t duration_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            rtx::Flicks(media_dur)).count();
        rtx::sys::sendMessageW(rtx::sys::getDlgItem(hwnd, IDC_TRK_SCRUB), kTbmSetRangeMax, TRUE,
                     static_cast<LPARAM>(duration_ms));
        rtx::logInfo(app.logger, "media probed: " + wideToUtf8(path.wstring()) + " " +
                     std::to_string(media_w) + "x" + std::to_string(media_h) + " " +
                     std::to_string(duration_ms) + " ms");
    }
    commitViewportVsrScale(hwnd);
}

// Doc 58 (Task 1): Sync current UI profile onto the single Pending job tracked in activeSyncId.
void syncActivePendingJobs(HWND hwnd) {
    auto& app = rtx::gui::requireApp(hwnd);
    if (guiIsTranscoding(app) || !app.activeSyncId.has_value()) return;
    const rtx::TranscodeProfile uiProf = collectProfileFromUi(hwnd);
    guiProfile(app) = uiProf;
    bool updated = false;
    for (const auto& job : app.jobQueue.snapshot()) {
        const auto& [jid, jname, jin, jeo, jod, jprof, jst, jfi, jfp, jtp, jfps, jel, jem, jfr, jfe, jft] = job;
        (void)jname;(void)jeo;(void)jod;(void)jprof;(void)jfi;(void)jfp;(void)jtp;(void)jfps;(void)jel;(void)jem;(void)jfr;(void)jfe;(void)jft;
        if (jst == rtx::JobStatus::Pending && app.activeSyncId == jid) {
            rtx::TranscodeProfile synced = uiProf;
            if (!jin.empty()) {
                synced.input = wideToUtf8(jin.front().wstring());
            }
            // E-2 (ISSUE-034): only auto-generated names are re-derived on UI
            // edits; a path the user chose in the Output File field survives.
            synced.output = rtx::deriveOutputPath(synced.input, synced.codec, synced.output,
                                                  synced.auto_output);
            if (app.jobQueue.updatePendingJob(jid, synced).has_value()) {
                updated = true;
            }
        }
    }
    if (updated) refreshQueueListbox(hwnd);
}

void onStartTranscode(HWND hwnd) {
    auto& app = rtx::gui::requireApp(hwnd);
    if (guiIsTranscoding(app)) return;

    wchar_t inPath[1024]{};
    wchar_t outPath[1024]{};
    rtx::sys::getDlgItemTextW(hwnd, IDC_EDT_INPUT, inPath, static_cast<int>(std::size(inPath)));
    rtx::sys::getDlgItemTextW(hwnd, IDC_EDT_OUTPUT, outPath, static_cast<int>(std::size(outPath)));
    if (inPath[0] != L'\0' && outPath[0] == L'\0') {
        autoFillOutputPath(hwnd);
        rtx::sys::getDlgItemTextW(hwnd, IDC_EDT_OUTPUT, outPath, static_cast<int>(std::size(outPath)));
    }
    guiProfile(app) = collectProfileFromUi(hwnd);
    // P-13: the pipeline card order is validated by the executable plan before
    // any job is submitted; the same check runs again at engine start.
    if (const std::string_view reason = rtx::gui::validateProfilePipeline(app.profile);
        !reason.empty()) {
        rtx::sys::setDlgItemTextW(hwnd, IDC_LBL_STATUS,
                                 rtx::trW(app.language, rtx::gui::pipelineRejectStrId(reason)));
        return;
    }

    // Doc 58 (Task 1): Sync activeSyncIds Pending snapshots and auto-enqueue unqueued IDC_EDT_INPUT path.
    syncActivePendingJobs(hwnd);
    bool hasPending = false;
    bool inputAlreadyQueued = false;
    const std::string uiInputUtf8 = (inPath[0] != L'\0') ? wideToUtf8(inPath) : std::string{};
    for (const auto& job : app.jobQueue.snapshot()) {
        const auto& [jid, jname, jin, jeo, jod, jprof, jst, jfi, jfp, jtp, jfps, jel, jem, jfr, jfe, jft] = job;
        (void)jid;(void)jname;(void)jeo;(void)jod;(void)jprof;(void)jfi;(void)jfp;(void)jtp;(void)jfps;(void)jel;(void)jem;(void)jfr;(void)jfe;(void)jft;
        if (jst == rtx::JobStatus::Pending) {
            hasPending = true;
            if (!uiInputUtf8.empty() && !jin.empty() && wideToUtf8(jin.front().wstring()) == uiInputUtf8) {
                inputAlreadyQueued = true;
            }
        }
    }
    if (!hasPending || (!uiInputUtf8.empty() && !inputAlreadyQueued && !app.activeSyncId.has_value())) {
        if (inPath[0] == L'\0') {
            rtx::sys::messageBoxW(hwnd, rtx::trW(app.language, rtx::StrId::StatusDropFileOnly),
                        rtx::trW(app.language, rtx::StrId::AppTitle), MB_ICONWARNING);
            return;
        }
        const std::filesystem::path input_file(inPath);
        if (!std::filesystem::exists(input_file)) {
            const std::string input_path = wideToUtf8(inPath);
            const std::array args{
                std::pair<std::string_view, std::string_view>{"path", input_path},
            };
            const std::wstring msg =
                rtx::gui::formatI18nWide(app.language, rtx::StrId::GuiInputFileNotFound, args);
            rtx::logError(app.logger, "onStartTranscode: input file missing: " + wideToUtf8(inPath));
            rtx::sys::messageBoxW(hwnd, msg.c_str(), rtx::trW(app.language, rtx::StrId::AppTitle),
                                  MB_ICONERROR);
            return;
        }
        rtx::TranscodeProfile profile = guiProfile(app);
        profile.input = wideToUtf8(input_file.wstring());
        if (outPath[0] != L'\0') {
            profile.output = wideToUtf8(outPath);
        }
        if (profile.output.empty()) {
            profile.output = rtx::deriveOutputPath(profile.input, profile.codec, {}, true);
            rtx::sys::setDlgItemTextW(hwnd, IDC_EDT_OUTPUT, utf8ToWide(profile.output).c_str());
        }
        auto enq = app.jobQueue.enqueueJob({input_file}, profile, input_file.parent_path());
        if (!enq.has_value()) {
            rtx::logError(app.logger, "onStartTranscode: enqueueJob failed: " + enq.error().message);
            const std::array args{
                std::pair<std::string_view, std::string_view>{"detail", enq.error().message},
            };
            const std::wstring message =
                rtx::gui::formatI18nWide(app.language, rtx::StrId::GuiJobEnqueueFailed, args);
            rtx::sys::messageBoxW(hwnd, message.c_str(), rtx::trW(app.language, rtx::StrId::AppTitle),
                                  MB_ICONERROR);
            return;
        }
        app.selectedJobId = enq.value();
        app.activeSyncId = enq.value();
        hasPending = true;
    }
    // Doc 58 (Task 2.3): Pre-flight RIFE contract validation (zero silent fallback to 60-nvofa).
    std::wstring rifeBanner;
    for (const auto& job : app.jobQueue.snapshot()) {
        const auto& [jid, jname, jin, jeo, jod, jprof, jst, jfi, jfp, jtp, jfps, jel, jem, jfr, jfe, jft] = job;
        (void)jid;(void)jname;(void)jin;(void)jeo;(void)jod;(void)jfi;(void)jfp;(void)jtp;(void)jfps;(void)jel;(void)jem;(void)jfr;(void)jfe;(void)jft;
        if (jst == rtx::JobStatus::Pending && (jprof.fps_mode == "60-rife" || jprof.fps_mode == "120-rife")) {
            rtx::TranscodeProfile check = jprof;
            auto v = rtx::validateAndNormalizeProfile(check, false);
            const rtx::HwTranscodeOptions opts = rtx::profileToHwOptions(check);
            const int expectedFps = (jprof.fps_mode == "120-rife") ? 120 : 60;
            if (!v.has_value() || opts.target_fps.num != expectedFps || opts.rife_engine_path.empty()) {
                const std::wstring errMsg =
                    rtx::trW(app.language, rtx::StrId::GuiRifeConfigValidationFailed);
                rtx::logError(app.logger, "onStartTranscode: RIFE contract validation failed");
                rtx::sys::messageBoxW(hwnd, errMsg.c_str(), rtx::trW(app.language, rtx::StrId::AppTitle),
                                      MB_ICONERROR);
                return;
            }
            const std::string fps_text = std::to_string(expectedFps);
            const std::array args{
                std::pair<std::string_view, std::string_view>{"fps", fps_text},
            };
            rifeBanner = rtx::gui::formatI18nWide(app.language, rtx::StrId::GuiRifeBanner, args);
        }
    }
    refreshQueueListbox(hwnd);

    app.cancelRequested.store(false, std::memory_order_relaxed);
    setGuiTranscoding(app, true);
    syncControlStates(hwnd);
    rtx::sys::sendMessageW(rtx::sys::getDlgItem(hwnd, IDC_PROGRESS), kPbmSetPos, 0, 0);
    rtx::sys::setDlgItemTextW(hwnd, IDC_LBL_STATUS,
                    rifeBanner.empty() ? rtx::trW(app.language, rtx::StrId::StatusWorking)
                                      : rifeBanner.c_str());
    app.jobQueue.startWorker();
}

void onStopTranscode(HWND hwnd) {
    if (!guiIsTranscoding(rtx::gui::requireApp(hwnd))) return;
    rtx::gui::requireApp(hwnd).cancelRequested.store(true, std::memory_order_release);
    rtx::gui::requireApp(hwnd).jobQueue.skipCurrentJob();
    rtx::sys::setDlgItemTextW(hwnd, IDC_LBL_STATUS,
                              rtx::trW(rtx::gui::requireApp(hwnd).language, rtx::StrId::StatusStopping));
}

void onQueueAdd(HWND hwnd) {
    const std::wstring filter = makeMediaFilter(rtx::gui::requireApp(hwnd).language);
    const auto inputs = runComFileDialog(hwnd, filter.c_str(), false, true);
    if (inputs.empty()) {
        return;
    }
    guiProfile(rtx::gui::requireApp(hwnd)) = collectProfileFromUi(hwnd);
    rtx::TranscodeProfile profile = guiProfile(rtx::gui::requireApp(hwnd));
    if (const std::string_view reason = rtx::gui::validateProfilePipeline(profile);
        !reason.empty()) {
        rtx::sys::setDlgItemTextW(
            hwnd, IDC_LBL_STATUS,
            rtx::trW(rtx::gui::requireApp(hwnd).language, rtx::gui::pipelineRejectStrId(reason)));
        return;
    }
    profile.input = wideToUtf8(inputs.front().wstring());
    if (profile.output.empty()) {
        profile.output = rtx::deriveOutputPath(profile.input, profile.codec, {}, true);
    }
    auto& app = rtx::gui::requireApp(hwnd);
    if (auto enq = app.jobQueue.enqueueJob(inputs, profile, inputs.front().parent_path()); enq.has_value()) {
        app.selectedJobId = enq.value();
        app.activeSyncId = enq.value();
    }
    refreshQueueListbox(hwnd);
    applyProbedMedia(hwnd, inputs.front());
}

void onPlayerOpenInEncoder(HWND hwnd) {
    auto& app = rtx::gui::requireApp(hwnd);
    std::filesystem::path path = app.playbackPath;
    if (path.empty()) {
        wchar_t inPath[1024]{};
        rtx::sys::getDlgItemTextW(hwnd, IDC_EDT_INPUT, inPath, static_cast<int>(std::size(inPath)));
        path = inPath;
    }
    if (path.empty()) {
        return;
    }
    stopPlaybackSession(app);
    app.isPlaying = false;
    rtx::gui::setGuiPlaying(app, false);
    rtx::sys::setDlgItemTextW(hwnd, IDC_EDT_INPUT, path.c_str());
    rtx::sys::setDlgItemTextW(hwnd, IDC_EDT_OUTPUT, L"");
    autoFillOutputPath(hwnd);
    applyProbedMedia(hwnd, path);
    setWorkspace(hwnd, rtx::gui::WorkspaceMode::Encoder);
}

void onNleExport(HWND hwnd) {
    if (!rtx::gui::requireApp(hwnd).project.clips.empty()) {
        rtx::gui::onNleExportSequence(hwnd);
    }
}

void onToggleLanguage(HWND hwnd) {
    rtx::toggleLanguage(rtx::gui::requireApp(hwnd).language);
    refreshUiLanguage(hwnd);
    refreshQueueListbox(hwnd);
}

void onQueueRemove(HWND hwnd) {
    const LRESULT sel = rtx::sys::sendDlgItemMessageW(hwnd, IDC_LST_QUEUE, LB_GETCURSEL, 0, 0);
    if (sel < 0) return;
    const auto snapshots = rtx::gui::requireApp(hwnd).jobQueue.snapshot();
    if (static_cast<size_t>(sel) < snapshots.size()) {
        (void)rtx::gui::requireApp(hwnd).jobQueue.removeJob(rtx::encoderJobId(snapshots[static_cast<size_t>(sel)]));
        refreshQueueListbox(hwnd);
    }
}

void onQueueClear(HWND hwnd) {
    rtx::gui::requireApp(hwnd).jobQueue.clearCompleted();
    refreshQueueListbox(hwnd);
}

void refreshQueueListbox(HWND hwnd) {
    auto& app = rtx::gui::requireApp(hwnd);
    rtx::sys::sendDlgItemMessageW(hwnd, IDC_LST_QUEUE, LB_RESETCONTENT, 0, 0);
    int selectIdx = -1;
    int rowIdx = 0;
    for (const auto& job : app.jobQueue.snapshot()) {
        const auto& [jid, jname, jinputs, jeo, jod, jprof, jst, jfi, jfp, jtp, jfps, jel, jem, jfr, jfe, jft] = job;
        (void)jname;(void)jeo;(void)jod;(void)jfi;(void)jfp;(void)jfps;(void)jel;(void)jem;(void)jfr;(void)jfe;(void)jft;
        std::wstring label;
        if (jst == rtx::JobStatus::Running) {
            const std::string percent = std::to_string(static_cast<int>(jtp));
            const std::array args{
                std::pair<std::string_view, std::string_view>{"percent", percent},
            };
            label = rtx::gui::formatI18nWide(app.language, rtx::StrId::GuiQueueRunning, args);
        } else {
            const rtx::StrId status_id = jst == rtx::JobStatus::Completed ? rtx::StrId::GuiQueueDone
                                         : jst == rtx::JobStatus::Failed ? rtx::StrId::GuiQueueFailed
                                         : jst == rtx::JobStatus::Cancelled ? rtx::StrId::GuiQueueCancelled
                                                                           : rtx::StrId::GuiQueuePending;
            label = rtx::trW(app.language, status_id);
        }
        std::wstring label2 = label + (jinputs.empty() ? L"" : jinputs.front().wstring()) +
                             L" [" + utf8ToWide(jprof.codec) + L"/" +
                             utf8ToWide(jprof.rate_control) + L"/QP" +
                             std::to_wstring(jprof.qp) + L"/" +
                             utf8ToWide(jprof.fps_mode) + L"]";
        rtx::sys::sendDlgItemMessageW(hwnd, IDC_LST_QUEUE, LB_ADDSTRING, 0,
                            reinterpret_cast<LPARAM>(label2.c_str()));
        if (jid == app.selectedJobId) selectIdx = rowIdx;
        ++rowIdx;
    }
    if (selectIdx >= 0) {
        rtx::sys::sendDlgItemMessageW(hwnd, IDC_LST_QUEUE, LB_SETCURSEL, static_cast<WPARAM>(selectIdx), 0);
    }
}

}  // namespace rtx::gui
