// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors

#include "workstation_canvas.h"
#include "workstation_canvas_internal.h"

#include "preview_viewport.h"
#include "rtx/geometry.h"
#include "rtx/playback_enhance.h"
#include "rtx/sys_dynload.h"

namespace rtx::gui {

namespace {

constexpr UINT kTbmGetPos     = WM_USER;

}  // namespace

void stopPlaybackSession(WorkstationApp& app) noexcept {
    app.playbackBorrow = nullptr;
    // Teardown joins the playback workers, drains the viewport GPU queue and retires the bridge;
    // all of it runs on the persistent reaper so the GUI thread only posts the request.
    auto session = std::move(app.playbackSession);
    auto pipeline = std::move(app.playbackPipeline);
    auto drain = app.previewViewport ? app.previewViewport->takeDrain() : nullptr;
    app.enqueueReaperJob([session = std::move(session), pipeline = std::move(pipeline), drain = std::move(drain),
                          pool = &app.deferredRetirement]() mutable {
        session.reset();  // joins the playback workers first
        if (drain) drain();  // viewport GPU queue drain, off the GUI thread
        rtx::gui::drainDeferredRetirement(*pool);
        pipeline.reset();  // bridge and preview ring are safe to release after the drain
    });
    app.playbackLastSlot = 0xFFFFFFFFu;
}

rtx::PlayerEnhancement collectPlayerEnhancement(HWND hwnd) {
    rtx::PlayerEnhancement gears;
    auto sel = [&](int id) {
        return static_cast<int>(rtx::sys::sendMessageW(rtx::sys::getDlgItem(hwnd, id), CB_GETCURSEL, 0, 0));
    };
    constexpr int kVsrScaleCount = static_cast<int>(rtx::kPlayerVsrScaleOrder.size());
    constexpr int kInterpCount = static_cast<int>(rtx::kPlayerInterpOrder.size());
    constexpr int kTargetCount = static_cast<int>(rtx::kPlayerTargetFpsOptions.size());
    gears.vsr_scale = rtx::kPlayerVsrScaleOrder[std::clamp(sel(IDC_CMB_P_VSR), 0, kVsrScaleCount - 1)];
    gears.vsr_quality = std::clamp(sel(IDC_CMB_P_VSR_Q), 0, 3) + 1;
    gears.truehdr = sel(IDC_CMB_P_TRUEHDR) == 1;
    gears.interp = rtx::kPlayerInterpOrder[std::clamp(sel(IDC_CMB_P_INTERP), 0, kInterpCount - 1)];
    gears.interp_factor =
        std::clamp(sel(IDC_CMB_P_FACTOR), 0, rtx::kPlayerInterpFactorMax - rtx::kPlayerInterpFactorMin) +
        rtx::kPlayerInterpFactorMin;
    gears.target_fps = rtx::kPlayerTargetFpsOptions[std::clamp(sel(IDC_CMB_P_TARGET), 0, kTargetCount - 1)];

    wchar_t peak[32]{};
    rtx::sys::getDlgItemTextW(hwnd, IDC_EDT_P_PEAK, peak, static_cast<int>(std::size(peak)));
    // An untouched field is no user input: the bridge then runs at the display-detected default (P18-29).
    if (rtx::sys::sendMessageW(rtx::sys::getDlgItem(hwnd, IDC_EDT_P_PEAK), EM_GETMODIFY, 0, 0) != 0) {
        const int32_t nits = rtx::playerPeakNitsClamp(_wtoi(peak));
        gears.peak_nits = static_cast<double>(nits);
        rtx::sys::setDlgItemTextW(hwnd, IDC_EDT_P_PEAK, std::to_wstring(nits).c_str());
        rtx::sys::sendMessageW(rtx::sys::getDlgItem(hwnd, IDC_EDT_P_PEAK), EM_SETMODIFY, TRUE, 0);
    }
    return gears;
}

void showPlayerNote(HWND hwnd, const std::string& note) {
    if (!note.empty()) rtx::sys::setDlgItemTextW(hwnd, IDC_LBL_STATUS, utf8ToWide(note).c_str());
}

// Auto gears are engine-resolved: the gear combos are read-only and mirror the applied gears, or show no
// selection while no pipeline runs. Manual gears hand them back to the user; a cleared selection is repaired.
void syncPlayerGearCombos(HWND hwnd) {
    WorkstationApp& app = requireApp(hwnd);
    const int target = static_cast<int>(
        rtx::sys::sendMessageW(rtx::sys::getDlgItem(hwnd, IDC_CMB_P_TARGET), CB_GETCURSEL, 0, 0));
    const bool editable = playerGearsEditable(target);
    constexpr int kGearCombos[] = {IDC_CMB_P_VSR, IDC_CMB_P_VSR_Q, IDC_CMB_P_INTERP, IDC_CMB_P_FACTOR};
    std::array<int, 4> applied{-1, -1, -1, -1};
    if (!editable && app.playbackPipeline) {
        applied = playerGearComboIndices(app.playbackPipeline->applied());
    }
    for (std::size_t i = 0; i < std::size(kGearCombos); ++i) {
        const HWND combo = rtx::sys::getDlgItem(hwnd, kGearCombos[i]);
        rtx::sys::enableWindow(combo, editable);
        const int current = static_cast<int>(rtx::sys::sendMessageW(combo, CB_GETCURSEL, 0, 0));
        int wanted = current;
        if (!editable) {
            wanted = applied[i];
        } else if (current < 0) {
            wanted = 0;
        }
        if (wanted != current) {
            rtx::sys::sendMessageW(combo, CB_SETCURSEL, static_cast<WPARAM>(wanted), 0);
        }
    }
}

// A manual gear pins the target to N/A so the explicit choice wins over auto gears.
void onPlayerGearChanged(HWND hwnd, int changed_id) {
    WorkstationApp& app = requireApp(hwnd);
    if (changed_id == IDC_CMB_P_VSR || changed_id == IDC_CMB_P_VSR_Q || changed_id == IDC_CMB_P_INTERP ||
        changed_id == IDC_CMB_P_FACTOR) {
        rtx::sys::sendMessageW(rtx::sys::getDlgItem(hwnd, IDC_CMB_P_TARGET), CB_SETCURSEL, 0, 0);
    }
    syncPlayerGearCombos(hwnd);
    if (!app.playbackPipeline) return;  // gears apply to the next Play
    const rtx::PlayerEnhancement gears = collectPlayerEnhancement(hwnd);
    app.playbackPipeline->request(gears);
    if (app.playbackSession) {
        const std::uint32_t factor = rtx::PlaybackPipeline::interpolationFactor(gears, app.playbackInfo);
        app.lastAppliedInterpFactor = factor;
        app.playbackSession->setFrameInterpolation(factor, app.playbackPipeline->interpolator());
    }
}

bool startPlaybackSession(HWND hwnd, const std::filesystem::path& path) {
    stopPlaybackSession(requireApp(hwnd));
    // NGX admits one live TrueHDR feature per process: the previous pipeline's bridge must be gone
    // before the new one is built. The teardown runs on the reaper; starting waits for it to finish.
    requireApp(hwnd).waitForReaperIdle();
    if (!requireApp(hwnd).previewViewport.has_value()) {
        return false;
    }
    auto demuxer = rtx::makeFfmpegDemuxer();
    if (!demuxer) {
        rtx::logError(requireApp(hwnd).logger, "playback: demuxer unavailable");
        return false;
    }
    auto info = demuxer->open(path);
    if (!info.has_value()) {
        rtx::logError(requireApp(hwnd).logger, "playback: demuxer open failed: " + info.error().toString());
        return false;
    }
    const rtx::PlayerEnhancement gears = collectPlayerEnhancement(hwnd);
    auto pipeline_result = rtx::PlaybackPipeline::create(
        requireApp(hwnd).logger,
        info.value(), [hwnd] { rtx::sys::postMessageW(hwnd, WM_APP_PREVIEW, 0, 0); }, gears, /*headless=*/false,
        rtx::sys::monitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST));
    if (!pipeline_result.has_value()) {
        const std::string reason = pipeline_result.error().toString();
        rtx::logError(requireApp(hwnd).logger, "playback: zero-readback pipeline unavailable: " + reason);
        showPlayerNote(hwnd, "playback unavailable: " + reason);
        return false;
    }
    auto pipeline = std::move(pipeline_result.value());
    // Until the user edits it, the peak field shows the default the bridge runs at (owner decision P18-29).
    HWND peak_edit = rtx::sys::getDlgItem(hwnd, IDC_EDT_P_PEAK);
    if (rtx::sys::sendMessageW(peak_edit, EM_GETMODIFY, 0, 0) == 0) {
        const int32_t shown = rtx::playerBridgePeakNits(rtx::PlayerEnhancement{}, pipeline->displayPeakNits());
        rtx::sys::setDlgItemTextW(hwnd, IDC_EDT_P_PEAK, std::to_wstring(shown).c_str());
        rtx::sys::sendMessageW(peak_edit, EM_SETMODIFY, 0, 0);
    }
    rtx::PlaybackOptions options = rtx::defaultPlaybackOptions();
    if (info.value().frame_rate.valid() && info.value().frame_rate.num > 0) {
        auto& [o_fps, o_spd, o_ah, o_dev, o_aud, o_null, o_gain] = options;
        (void)o_spd; (void)o_ah; (void)o_dev; (void)o_aud; (void)o_null; (void)o_gain;
        o_fps = info.value().frame_rate;
    }
    auto session = rtx::MediaPlaybackSession::create(
        requireApp(hwnd).logger, std::move(demuxer), info.value(), pipeline->sink(), options);
    if (!session.has_value()) {
        rtx::logError(requireApp(hwnd).logger, "playback: session create failed: " + session.error().toString());
        return false;
    }
    pipeline->setHold([player = session.value().get()](bool on) { player->hold(on); });
    pipeline->setSessionId(session.value()->sessionId());
    uint32_t initial_factor = 1u;
    if (const uint32_t factor = rtx::PlaybackPipeline::interpolationFactor(gears, info.value()); factor > 1u) {
        initial_factor = factor;
        session.value()->setFrameInterpolation(factor, pipeline->interpolator());
    }
    requireApp(hwnd).playbackBorrow = pipeline->borrow();
    requireApp(hwnd).playbackInfo = info.value();
    requireApp(hwnd).playbackPath = path;
    requireApp(hwnd).playbackPipeline = std::move(pipeline);
    requireApp(hwnd).playbackSession = std::move(session.value());
    ++requireApp(hwnd).pipelineRebuilds;  // real GPU pipeline rebuild
    requireApp(hwnd).playbackLastSlot = 0xFFFFFFFFu;
    requireApp(hwnd).playbackShownNote.clear();
    requireApp(hwnd).lastAppliedInterpFactor = initial_factor;
    (void)requireApp(hwnd).playbackSession->play();
    requireApp(hwnd).isPlaying = true;
    setGuiPlaying(requireApp(hwnd), true);
    rtx::logInfo(requireApp(hwnd).logger, "playback started: " + wideToUtf8(path.wstring()) + " pq=" +
                 ([](const rtx::ColorDescription& c) { const auto [p, t, m, r] = c; (void)p; (void)m; (void)r; return t == rtx::TransferFunction::SMPTE2084 ? "1" : "0"; }(info.value().color)));
    return true;
}

void togglePlayback(HWND hwnd) {
    if (!requireApp(hwnd).playbackSession) {
        wchar_t inPath[1024]{};
        rtx::sys::getDlgItemTextW(hwnd, IDC_EDT_INPUT, inPath, static_cast<int>(std::size(inPath)));
        if (inPath[0] != L'\0') {
            const std::filesystem::path input_path(inPath);
            if (std::filesystem::exists(input_path) && startPlaybackSession(hwnd, input_path)) {
                rtx::sys::invalidateRect(rtx::sys::getDlgItem(hwnd, IDC_BTN_PLAYER_PLAY), nullptr, FALSE);
            }
        }
        return;
    }
    if (requireApp(hwnd).isPlaying) {
        requireApp(hwnd).playbackSession->pause();
    } else {
        (void)requireApp(hwnd).playbackSession->play();
    }
    requireApp(hwnd).isPlaying = !requireApp(hwnd).isPlaying;
    setGuiPlaying(requireApp(hwnd), requireApp(hwnd).isPlaying);
    rtx::sys::invalidateRect(rtx::sys::getDlgItem(hwnd, IDC_BTN_PLAYER_PLAY), nullptr, FALSE);
    rtx::logInfo(requireApp(hwnd).logger, std::string("playback -> ") + (requireApp(hwnd).isPlaying ? "playing" : "paused"));
}

// Surfaces build notes on the status label. A session error stops playback; the next Play starts a fresh session.
// At EOF the Play button returns to Play while the last frame stays on screen.
void pollPlaybackStatus(HWND hwnd) {
    WorkstationApp& app = requireApp(hwnd);
    if (!app.playbackSession || !app.playbackPipeline) {
        syncPlayerGearCombos(hwnd);
        return;
    }
    if (const rtx::Error error = app.playbackSession->lastError(); error.code != rtx::ErrorCode::Ok) {
        stopPlaybackSession(app);
        app.isPlaying = false;
        setGuiPlaying(app, false);
        showPlayerNote(hwnd, "playback stopped: " + error.toString());
        rtx::sys::invalidateRect(rtx::sys::getDlgItem(hwnd, IDC_BTN_PLAYER_PLAY), nullptr, FALSE);
        return;
    }
    const bool ui_playing = playbackUiPlaying(app.isPlaying, app.playbackSession->state());
    if (ui_playing != app.isPlaying) {
        app.isPlaying = ui_playing;
        setGuiPlaying(app, ui_playing);
        rtx::sys::invalidateRect(rtx::sys::getDlgItem(hwnd, IDC_BTN_PLAYER_PLAY), nullptr, FALSE);
    }
    // Auto gears (a target frame rate is selected) resolve VSR and interpolation from the source, so the combos
    // show what the engine applied. CB_SETCURSEL raises no CBN_SELCHANGE: the manual-gear switch stays user-driven.
    if (rtx::sys::sendMessageW(rtx::sys::getDlgItem(hwnd, IDC_CMB_P_TARGET), CB_GETCURSEL, 0, 0) > 0) {
        constexpr int kGearCombos[] = {IDC_CMB_P_VSR, IDC_CMB_P_VSR_Q, IDC_CMB_P_INTERP, IDC_CMB_P_FACTOR};
        const std::array<int, 4> indices = playerGearComboIndices(app.playbackPipeline->applied());
        for (std::size_t i = 0; i < std::size(kGearCombos); ++i) {
            const HWND combo = rtx::sys::getDlgItem(hwnd, kGearCombos[i]);
            if (rtx::sys::sendMessageW(combo, CB_GETCURSEL, 0, 0) != indices[i]) {
                rtx::sys::sendMessageW(combo, CB_SETCURSEL, static_cast<WPARAM>(indices[i]), 0);
            }
        }
        // The auto governor can step the interpolation factor down on its own; keep the
        // session's synthesis planning in step with the applied factor (one source of truth).
        if (const std::uint32_t applied_factor = app.playbackPipeline->applied().interp_factor;
            applied_factor != app.lastAppliedInterpFactor) {
            app.lastAppliedInterpFactor = applied_factor;
            app.playbackSession->setFrameInterpolation(applied_factor, app.playbackPipeline->interpolator());
        }
    }
    std::string note = app.playbackPipeline->note();
    if (note != app.playbackShownNote) {
        app.playbackShownNote = std::move(note);
        showPlayerNote(hwnd, app.playbackShownNote);
    }
}

void stepPlayback(HWND hwnd, int direction) {
    if (requireApp(hwnd).playbackSession) {
        requireApp(hwnd).playbackSession->requestStep(direction);
        requireApp(hwnd).playbackLastSlot = 0xFFFFFFFFu;
        presentPlaybackFrame(hwnd);
    }
}

void seekPlaybackFromSlider(HWND hwnd) {
    if (!requireApp(hwnd).playbackSession) {
        return;
    }
    const LRESULT pos = rtx::sys::sendMessageW(rtx::sys::getDlgItem(hwnd, IDC_TRK_SCRUB), kTbmGetPos, 0, 0);
    const rtx::Flicks target_flicks = std::chrono::duration_cast<rtx::Flicks>(
        std::chrono::milliseconds(std::max<int64_t>(0, static_cast<int64_t>(pos))));
    // Post and return: the GUI thread must not wait for a rebuild. pollPlaybackStatus observes completion.
    requireApp(hwnd).playbackSession->requestSeek(target_flicks.count());
    // Slot indices recycle, so the seek frame can land on the slot shown last; reset to force the borrow.
    requireApp(hwnd).playbackLastSlot = 0xFFFFFFFFu;
    presentPlaybackFrame(hwnd);
}

void installTranscodeBorrow(WorkstationApp& app) {
    app.transcodeBorrow = [monitor = &app.activePreviewMonitor](std::uint32_t& slot, rtx::PreviewSlotBorrow& borrow) {
        const std::uint32_t latest = rtx::NgxRemasterBridge::latestPreviewSlot(*monitor);
        if (latest == slot || latest > 2) {
            return false;
        }
        void* device = nullptr;
        void* resource = nullptr;
        std::uint32_t pitch = 0;
        rtx::PreviewSlotFlags flags{};
        std::shared_ptr<void> keepalive;
        // One locked operation resolves the active bridge, borrows the slot, reads its flags and pins
        // device/resource: the bridge cannot be retired halfway through (ISSUE-030 residual 1, audit A-02).
        if (!rtx::NgxRemasterBridge::borrowAndRetainActivePreview(*monitor, latest, &device, &resource,
                                                                  &pitch, &flags, &keepalive) ||
            resource == nullptr) {
            return false;
        }
        borrow = {device, resource, pitch, flags, std::move(keepalive)};
        slot = latest;
        return true;
    };
}

void updatePlayerTimecode(HWND hwnd) {
    const auto& app = requireApp(hwnd);
    const int64_t playhead_flicks = app.playbackSession ? app.playbackSession->playheadFlicks() : 0;
    const auto to_ms = [](int64_t flicks) {
        return std::chrono::duration_cast<std::chrono::milliseconds>(rtx::Flicks(flicks)).count();
    };
    const auto format_clock = [](int64_t ms) {
        return std::format(L"{:02}:{:02}:{:02}.{:03}", ms / 3600000, (ms / 60000) % 60, (ms / 1000) % 60, ms % 1000);
    };
    const std::wstring text = format_clock(to_ms(playhead_flicks)) + L" / " + format_clock(to_ms(app.mediaDurationFlicks));
    rtx::sys::setDlgItemTextW(hwnd, IDC_LBL_PLAYER_TIME, text.c_str());
}

void presentPlaybackFrame(HWND hwnd) {
    auto& app = requireApp(hwnd);
    if (!app.previewViewport.has_value() || !app.playbackBorrow) {
        return;
    }
    std::uint32_t slot = app.playbackLastSlot;
    rtx::PreviewSlotBorrow borrowed;
    rtx::PlaybackFrameInfo frame;
    if (!app.playbackBorrow(slot, borrowed, frame)) {
        return;
    }
    auto& [device, resource, pitch, flags, keepalive] = borrowed;
    if (resource == nullptr || flags == nullptr) {
        return;
    }
    const auto [frame_width, frame_height, frame_pq, frame_nits] = frame;
    app.previewViewport->presentShared(device, resource, pitch, frame_width, frame_height, 0u, 0u, frame_pq, frame_nits,
                                       PreviewSlotTicket{flags, slot});
    if (!app.previewViewport->lastPresentSkipped()) {
        app.playbackLastSlot = slot;
    }
}

void presentTranscodePreview(HWND hwnd) {
    auto& app = requireApp(hwnd);
    if (!app.previewViewport.has_value() || !app.transcodeBorrow) {
        return;
    }
    std::uint32_t slot = app.transcodeLastSlot;
    rtx::PreviewSlotBorrow borrowed;
    if (!app.transcodeBorrow(slot, borrowed)) {
        return;
    }
    auto& [device, resource, pitch, flags, keepalive] = borrowed;
    if (resource == nullptr || flags == nullptr) {
        return;
    }
    // Phase 14 (P-1): the preview ring is a fixed square envelope; the pack kernel aspect-fits the
    // remastered OUTPUT frame into it, so the active rectangle follows the output canvas geometry
    // (the same calculateSmartGeometry the transcode session uses), never the source aspect.
    int canvas_w = 3840;
    int canvas_h = 2160;
    {
        const auto prof = guiProfile(app);
        const auto geom_mode = rtx::geometryTargetModeFromName(prof.geometry)
                                   .value_or(rtx::GeometryTargetMode::AutoDirect);
        const auto [cw, ch, sw, sh, ox, oy, pl, pr, portrait] = rtx::calculateSmartGeometry(
            app.playbackInfo.width, app.playbackInfo.height, geom_mode,
            prof.target_width, prof.target_height);
        (void)sw; (void)sh; (void)ox; (void)oy; (void)pl; (void)pr; (void)portrait;
        canvas_w = cw;
        canvas_h = ch;
    }
    std::uint32_t src_x = 0u, src_y = 0u, src_w = RTX_PREVIEW_ENVELOPE, src_h = RTX_PREVIEW_ENVELOPE;
    rtx_preview_fit_rect(static_cast<std::uint32_t>(canvas_w), static_cast<std::uint32_t>(canvas_h),
                         &src_x, &src_y, &src_w, &src_h);
    const auto [color_flags, left_max_nits, right_max_nits] =
        computeTranscodePreviewColorParams(app.playbackInfo, guiProfile(app));
    app.previewViewport->presentShared(device, resource, pitch, src_w, src_h, src_x, src_y,
                                       color_flags, left_max_nits, right_max_nits,
                                       PreviewSlotTicket{flags, slot});
    if (!app.previewViewport->lastPresentSkipped()) {
        app.transcodeLastSlot = slot;
    }
}

}  // namespace rtx::gui
