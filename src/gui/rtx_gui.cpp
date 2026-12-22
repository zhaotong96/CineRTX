// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "rtx/job_queue.h"
#include "rtx/string_utils.h"
#include "rtx/i18n.h"
#include "rtx/instance.h"
#include "rtx/logger.h"
#include "rtx/param_schema.h"
#include "rtx/ngx_remaster.h"
#include "rtx/playback_session.h"
#include "rtx/runtime_env.h"
#include "rtx/ui_node.h"
#include "rtx/raii_owners.h"
#include "rtx/types.h"

#include "webui_server.h"

#include "preview_viewport.h"
#include "rtx_gui_internal.h"
#include "workstation_canvas.h"
#include "file_association.h"

#include "shim_probe.h"

#include <windows.h>
#include <format>
#include <windowsx.h>
#include <shobjidl.h>

#include "rtx/sys_dynload.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <iostream>
#include <cwchar>
#include <filesystem>
#include <functional>
#include <initializer_list>
#include <memory>
#include <mutex>
#include <optional>
#include <array>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

int rtxCliMain(int argc, char** argv);

namespace {
using namespace rtx::gui;

constexpr UINT WM_APP_PROGRESS      = WM_APP + 10;
constexpr UINT WM_APP_QUEUE_UPDATED = WM_APP + 13;
constexpr UINT WM_APP_OPEN_FILE     = WM_APP + 14;

constexpr UINT kTbmGetRangeMax = WM_USER + 2;
constexpr UINT kTbmSetPos      = WM_USER + 5;
constexpr DWORD kIccInitFlags  = 0x00004000u | 0x00000020u | 0x00000010u | 0x00000004u;

constexpr int kPreviewWidth = 960;
constexpr int kPreviewHeight = 540;
// F-1: per-user root for "Open with" candidates (HKCU\Software\Classes\Applications\<exe>).
constexpr std::wstring_view kOpenWithApplicationsRoot = L"Software\\Classes\\Applications";

LRESULT handleCreate(HWND hwnd) {
    rtx::gui::requireApp(hwnd).hbrBg = rtx::makeSolidBrush(rtx::gui::kClrPanel);
    rtx::gui::requireApp(hwnd).hbrCtrl = rtx::makeSolidBrush(rtx::gui::kClrCtrl);
    rtx::gui::requireApp(hwnd).hFont = makeUiFont(static_cast<int>(rtx::sys::getDpiForWindow(hwnd)));
    BOOL dark = TRUE;
    constexpr DWORD kDwmwaUseImmersiveDarkMode = 20;
    (void)rtx::sys::dwmSetWindowAttribute(hwnd, kDwmwaUseImmersiveDarkMode, &dark, sizeof(dark));
    rtx::gui::createWorkstationControls(hwnd, rtx::gui::requireApp(hwnd).hFont.get());
    auto viewport = rtx::gui::PreviewViewport::create(rtx::gui::requireApp(hwnd).logger, hwnd,
                                                      kPreviewWidth, kPreviewHeight,
                                                      rtx::gui::requireApp(hwnd).deferredRetirement);
    if (viewport.has_value()) {
        rtx::gui::requireApp(hwnd).previewViewport.emplace(std::move(viewport.value()));
    }
    rtx::sys::dragAcceptFiles(hwnd, TRUE);
    rtx::sys::registerHotKey(hwnd, 1, MOD_CONTROL, 'L');
    installTranscodeBorrow(rtx::gui::requireApp(hwnd));
    populateComboBoxes(hwnd);
    applyProfileToUi(hwnd, guiProfile(rtx::gui::requireApp(hwnd)));
    refreshUiLanguage(hwnd);
    rtx::sys::setWindowLongPtrW(hwnd, GWL_STYLE, rtx::sys::getWindowLongPtrW(hwnd, GWL_STYLE) | WS_CLIPCHILDREN);
    syncControlStates(hwnd);
    applyWorkspaceLayout(hwnd);
    commitViewportVsrScale(hwnd);
    rtx::gui::requireApp(hwnd).jobQueue.setPreviewMonitor(&rtx::gui::requireApp(hwnd).activePreviewMonitor);
    (void)rtx::gui::requireApp(hwnd).jobQueue.addEventCallback([hwnd](const rtx::JobQueueEvent& evt) {
        const auto& [kind, job_id, snapshot] = evt;
        if (kind == rtx::JobQueueEventKind::JobProgress) {
            const auto& [sjid, sjn, sji, sjeo, sjod, sjp, sjst, sjfi, sjfp, sjtp, sjfps, sjel, sjem, sjfr, sjfe, sjft] = snapshot;
            (void)sjid;(void)sjn;(void)sji;(void)sjeo;(void)sjod;(void)sjp;(void)sjst;(void)sjfi;(void)sjfp;(void)sjel;(void)sjem;(void)sjfr;(void)sjfe;(void)sjft;
            int permille = std::clamp(static_cast<int>(sjtp * 10.0), 0, 1000);
            rtx::sys::postMessageW(hwnd, WM_APP_PROGRESS, static_cast<WPARAM>(permille),
                         static_cast<LPARAM>(static_cast<int>(sjfps * 10.0)));
        } else {
            rtx::sys::postMessageW(hwnd, WM_APP_QUEUE_UPDATED, static_cast<WPARAM>(kind), static_cast<LPARAM>(job_id));
        }
    });
    rtx::sys::setTimer(hwnd, 2, 33, nullptr);  // 30 Hz 遥测 + 零回读直呈（66ms 假播已拔除）
    return 0;
}

LRESULT handleDpiChanged(HWND hwnd, WPARAM wParam, LPARAM lParam) {
    // Per-monitor DPI: Windows supplies the rect the window should adopt on the new monitor.
    // Rebuild the control font at the new DPI before the layout query, then reflow.
    const int new_dpi = static_cast<int>(HIWORD(static_cast<DWORD>(wParam)));
    const RECT* suggested = reinterpret_cast<const RECT*>(lParam);
    rtx::sys::setWindowPos(hwnd, nullptr, suggested->left, suggested->top,
                           suggested->right - suggested->left,
                           suggested->bottom - suggested->top,
                           SWP_NOZORDER | SWP_NOACTIVATE);
    refreshUiFont(hwnd, new_dpi);
    applyWorkspaceLayout(hwnd);
    commitViewportVsrScale(hwnd);
    return 0;
}

LRESULT handleDropFiles(HWND hwnd, WPARAM wParam) {
    HANDLE hDrop = reinterpret_cast<HANDLE>(wParam);
    std::vector<std::filesystem::path> paths;
    for (UINT i = 0, count = rtx::sys::dragQueryFileW(hDrop, 0xFFFFFFFF, nullptr, 0); i < count; ++i) {
        wchar_t path[MAX_PATH] = {};
        if (rtx::sys::dragQueryFileW(hDrop, i, path, MAX_PATH) > 0) {
            paths.emplace_back(path);
        }
    }
    rtx::sys::dragFinish(hDrop);
    // Doc 58 (Task 1): Immediate drop-to-queue in Encoder mode with a single activeSyncId target;
    // non-Encoder workspaces route directly to playback without polluting Encoder queue.
    auto& app = rtx::gui::requireApp(hwnd);
    guiProfile(app) = collectProfileFromUi(hwnd);
    std::vector<std::wstring> wide_paths;
    wide_paths.reserve(paths.size());
    for (const auto& p : paths) {
        wide_paths.emplace_back(p.wstring());
    }
    if (app.workspace == rtx::gui::WorkspaceMode::Encoder) {
        app.activeSyncId.reset();
        uint64_t firstNewId = 0;
        for (const auto& p : paths) {
            rtx::TranscodeProfile profile = guiProfile(app);
            profile.input = wideToUtf8(p.wstring());
            profile.output = rtx::deriveOutputPath(profile.input, profile.codec, {}, true);
            if (auto enq = app.jobQueue.enqueueJob({p}, profile, p.parent_path()); enq.has_value()) {
                if (firstNewId == 0) firstNewId = enq.value();
            }
        }
        // The inspector targets exactly one job: the first enqueued file.
        if (firstNewId != 0) {
            app.selectedJobId = firstNewId;
            app.activeSyncId = firstNewId;
        }
        refreshQueueListbox(hwnd);
    }
    if (!wide_paths.empty()) {
        rtx::sys::setDlgItemTextW(hwnd, IDC_EDT_INPUT, wide_paths.front().c_str());
        rtx::sys::setDlgItemTextW(hwnd, IDC_EDT_OUTPUT, L"");
        autoFillOutputPath(hwnd);
        addFilesToBin(hwnd, wide_paths);
        applyProbedMedia(hwnd, paths.front());
        if (rtx::gui::requireApp(hwnd).workspace != rtx::gui::WorkspaceMode::Encoder) {
            if (startPlaybackSession(hwnd, paths.front())) setBorderlessFullscreen(hwnd, true);  // Player/NLE: 零回读监看
        }
    }
    return 0;
}

LRESULT handleSplitDrag(HWND hwnd, WPARAM wParam, LPARAM lParam) {
    const UINT mouseMsg = static_cast<UINT>(wParam);
    if (mouseMsg == WM_LBUTTONDBLCLK) {
        setBorderlessFullscreen(hwnd, !rtx::gui::requireApp(hwnd).fullscreen);
        return 0;
    }
    if (rtx::gui::requireApp(hwnd).workspace != rtx::gui::WorkspaceMode::Encoder) {
        return 0;
    }
    const int x = GET_X_LPARAM(lParam);
    RECT rc;
    if (rtx::gui::requireApp(hwnd).previewViewport.has_value() && rtx::sys::getClientRect(rtx::gui::requireApp(hwnd).previewViewport->hwnd(), &rc) &&
        rc.right > 0) {
        const float ratio = std::clamp(static_cast<float>(x) / static_cast<float>(rc.right), 0.0f, 1.0f);
        if (mouseMsg != WM_LBUTTONUP) {
            rtx::gui::requireApp(hwnd).splitRatio.store(ratio, std::memory_order_relaxed);
        }
        rtx::gui::requireApp(hwnd).previewViewport->setSplitRatio(ratio);
    }
    return 0;
}

LRESULT handleNleExportDone(HWND hwnd, LPARAM lParam) {
    std::unique_ptr<std::wstring> status(reinterpret_cast<std::wstring*>(lParam));
    setGuiTranscoding(rtx::gui::requireApp(hwnd), false);
    syncControlStates(hwnd);
    if (status != nullptr) {
        rtx::sys::setDlgItemTextW(hwnd, IDC_LBL_STATUS, status->c_str());
    }
    return 0;
}

LRESULT handleCommand(HWND hwnd, WPARAM wParam) {
    int id = LOWORD(wParam);
    int code = HIWORD(wParam);
    if (code == BN_CLICKED) {
        for (const BrowseSpec& b : kBrowseSpecs) {
            const auto& [btn_id, ctrl, filter_id, pattern, save, probe] = b;
            (void)ctrl;
            (void)filter_id;
            (void)pattern;
            (void)save;
            (void)probe;
            if (id == btn_id) {
                onBrowse(hwnd, b);
                return 0;
            }
        }
        switch (id) {
            case IDC_BTN_START: onStartTranscode(hwnd); return 0;
            case IDC_BTN_STOP: onStopTranscode(hwnd); return 0;
            case IDC_BTN_QUEUE_ADD: onQueueAdd(hwnd); return 0;
            case IDC_BTN_QUEUE_REMOVE: onQueueRemove(hwnd); return 0;
            case IDC_BTN_QUEUE_CLEAR: onQueueClear(hwnd); return 0;
            case IDC_BTN_MARK_IN: onNleMarkIn(hwnd); return 0;
            case IDC_BTN_MARK_OUT: onNleMarkOut(hwnd); return 0;
            case IDC_BTN_RAZOR: onNleRazor(hwnd); return 0;
            case IDC_BTN_PLAYER_PLAY: togglePlayback(hwnd); return 0;
            case IDC_BTN_NLE_EXPORT:
                if (rtx::gui::requireApp(hwnd).workspace == rtx::gui::WorkspaceMode::Player) {
                    onPlayerOpenInEncoder(hwnd);
                } else {
                    onNleExport(hwnd);
                }
                return 0;
            case IDC_BTN_PLAYER_FULLSCREEN: setBorderlessFullscreen(hwnd, !rtx::gui::requireApp(hwnd).fullscreen); return 0;
            case IDC_BTN_PROBE: runHardwareProbe(hwnd); return 0;
            case IDC_BTN_LANG: onToggleLanguage(hwnd); return 0;
            case IDC_CHK_VSR: syncControlStates(hwnd); return 0;
            case IDC_TAB_WS_ENCODER: setWorkspace(hwnd, rtx::gui::WorkspaceMode::Encoder); return 0;
            case IDC_TAB_WS_PLAYER: setWorkspace(hwnd, rtx::gui::WorkspaceMode::Player); return 0;
            case IDC_TAB_WS_NLE: setWorkspace(hwnd, rtx::gui::WorkspaceMode::Nle); return 0;
            case IDC_BTN_PRESET_MASTER: applyGoldenPresetById(hwnd, "master"); return 0;
            case IDC_BTN_PRESET_RIFE: applyGoldenPresetById(hwnd, "rife"); return 0;
            case IDC_BTN_PRESET_ESPORTS: applyGoldenPresetById(hwnd, "esports"); return 0;
            case IDC_BTN_PRESET_COMPAT: applyGoldenPresetById(hwnd, "compat"); return 0;
            case IDC_BTN_PRESET_NATIVE: applyGoldenPresetById(hwnd, "native"); return 0;
            case IDC_BTN_STEP_BACK: stepPlayback(hwnd, -1); return 0;
            case IDC_BTN_STEP_FWD: stepPlayback(hwnd, +1); return 0;
            default: break;
        }
    } else if (code == CBN_SELCHANGE) {
        if (std::find(std::begin(kPlayerGearIds), std::end(kPlayerGearIds), id) != std::end(kPlayerGearIds)) {
            onPlayerGearChanged(hwnd, id);
        }
        if (id == IDC_CMB_CODEC || id == IDC_CMB_RC || id == IDC_CMB_FPS) {
            syncControlStates(hwnd);
        }
        syncActivePendingJobs(hwnd);
    } else if (code == EN_KILLFOCUS && id == IDC_EDT_P_PEAK) {
        onPlayerGearChanged(hwnd, IDC_EDT_P_PEAK);
    } else if (code == LBN_SELCHANGE && id == IDC_LST_QUEUE) {
        auto& app = rtx::gui::requireApp(hwnd);
        const LRESULT sel = rtx::sys::sendDlgItemMessageW(hwnd, IDC_LST_QUEUE, LB_GETCURSEL, 0, 0);
        const auto snaps = app.jobQueue.snapshot();
        if (sel >= 0 && static_cast<size_t>(sel) < snaps.size()) {
            const auto& [jid, jname, jin, jeo, jod, jprof, jst, jfi, jfp, jtp, jfps, jel, jem, jfr, jfe, jft] = snaps[static_cast<size_t>(sel)];
            (void)jname;(void)jin;(void)jeo;(void)jod;(void)jfi;(void)jfp;(void)jtp;(void)jfps;(void)jel;(void)jem;(void)jfr;(void)jfe;(void)jft;
            app.selectedJobId = jid;
            if (jst == rtx::JobStatus::Pending) {
                app.activeSyncId = jid;
            } else {
                app.activeSyncId.reset();
            }
            guiProfile(app) = jprof;
            applyProfileToUi(hwnd, jprof);
            syncControlStates(hwnd);
        }
        return 0;
    } else if (code == LBN_SELCHANGE && id == IDC_LST_BIN) {
        const LRESULT sel = rtx::sys::sendDlgItemMessageW(hwnd, IDC_LST_BIN, LB_GETCURSEL, 0, 0);
        if (sel >= 0 && sel < static_cast<LRESULT>(rtx::gui::requireApp(hwnd).project.clips.size())) {
            const auto& [cid, caid, cnm, cln, cst, cin, cout, cg] =
                rtx::gui::requireApp(hwnd).project.clips[static_cast<size_t>(sel)];
            (void)cnm;(void)cln;(void)cst;(void)cin;(void)cout;(void)cg;
            rtx::gui::requireApp(hwnd).project.selected_clip_id = cid;
            if (const auto* asset = rtx::gui::requireApp(hwnd).project.asset(caid)) {
                const auto& [aid, au, an, apath, adur, aw, ah, aoff] = *asset;
                (void)aid;(void)au;(void)an;(void)adur;(void)aw;(void)ah;(void)aoff;
                rtx::sys::setDlgItemTextW(hwnd, IDC_EDT_INPUT, utf8ToWide(apath).c_str());
                rtx::sys::setDlgItemTextW(hwnd, IDC_EDT_OUTPUT, L"");
                autoFillOutputPath(hwnd);
            }
            rtx::sys::invalidateRect(rtx::sys::getDlgItem(hwnd, IDC_NLE_TIMELINE), nullptr, FALSE);
        }
        return 0;
    }
    return 0;
}

std::optional<LRESULT> handleSysKeyDown(HWND hwnd, WPARAM wParam, LPARAM lParam) {
    const bool altDown = (lParam & (1 << 29)) != 0;
    if (wParam == '1' && altDown) { setWorkspace(hwnd, rtx::gui::WorkspaceMode::Encoder); return 0; }
    if (wParam == '2' && altDown) { setWorkspace(hwnd, rtx::gui::WorkspaceMode::Player); return 0; }
    if (wParam == '3' && altDown) { setWorkspace(hwnd, rtx::gui::WorkspaceMode::Nle); return 0; }
    if (wParam == VK_RETURN && altDown) { setBorderlessFullscreen(hwnd, !rtx::gui::requireApp(hwnd).fullscreen); return 0; }
    if (wParam == VK_F11) { setBorderlessFullscreen(hwnd, !rtx::gui::requireApp(hwnd).fullscreen); return 0; }
    return std::nullopt;
}

std::optional<LRESULT> handleKeyDown(HWND hwnd, WPARAM wParam) {
    const bool ctrlDown = (rtx::sys::getKeyState(VK_CONTROL) & 0x8000) != 0;
    const bool shiftDown = (rtx::sys::getKeyState(VK_SHIFT) & 0x8000) != 0;
    if (ctrlDown && wParam == 'Z') {
        if (shiftDown) {
            rtx::gui::onNleRedo(hwnd);
        } else {
            rtx::gui::onNleUndo(hwnd);
        }
        return 0;
    }
    if (ctrlDown && wParam == 'Y') {
        rtx::gui::onNleRedo(hwnd);
        return 0;
    }
    if (wParam == VK_DELETE && rtx::gui::requireApp(hwnd).workspace == rtx::gui::WorkspaceMode::Nle) {
        rtx::gui::onNleDeleteSelected(hwnd);
        return 0;
    }
    if (wParam == VK_F11) {
        setBorderlessFullscreen(hwnd, !rtx::gui::requireApp(hwnd).fullscreen);
        return 0;
    }
    if (wParam == VK_ESCAPE && rtx::gui::requireApp(hwnd).fullscreen) {
        setBorderlessFullscreen(hwnd, false);
        return 0;
    }
    if ((wParam == VK_LEFT || wParam == VK_RIGHT) &&
        rtx::gui::requireApp(hwnd).workspace == rtx::gui::WorkspaceMode::Player) {
        stepPlayback(hwnd, wParam == VK_LEFT ? -1 : 1);
        return 0;
    }
    if (wParam == VK_SPACE) {
        togglePlayback(hwnd);
        return 0;
    }
    return std::nullopt;
}

LRESULT handleAppProgress(HWND hwnd, WPARAM wParam, LPARAM lParam) {
    const int permille = static_cast<int>(wParam);
    const double fps = static_cast<double>(lParam) / 10.0;
    rtx::sys::sendMessageW(rtx::sys::getDlgItem(hwnd, IDC_PROGRESS), kPbmSetPos, permille, 0);
    const auto snapshots = rtx::gui::requireApp(hwnd).jobQueue.snapshot();
    size_t batch_index = 0;
    for (size_t i = 0; i < snapshots.size(); ++i) {
        if (rtx::encoderJobStatus(snapshots[i]) == rtx::JobStatus::Running) {
            batch_index = i;
            break;
        }
    }
    const std::string current = std::to_string(batch_index + 1);
    const std::string total = std::to_string(snapshots.size());
    const std::string percent = std::format("{:.1f}", static_cast<double>(permille) / 10.0);
    const std::string fps_text = std::format("{:.1f}", fps);
    const std::array batch_args{
        std::pair<std::string_view, std::string_view>{"current", current},
        std::pair<std::string_view, std::string_view>{"total", total},
        std::pair<std::string_view, std::string_view>{"percent", percent},
        std::pair<std::string_view, std::string_view>{"fps", fps_text},
    };
    const std::array progress_args{
        std::pair<std::string_view, std::string_view>{"percent", percent},
        std::pair<std::string_view, std::string_view>{"fps", fps_text},
    };
    const std::wstring status_buf = snapshots.size() > 1
        ? rtx::gui::formatI18nWide(rtx::gui::requireApp(hwnd).language,
                                   rtx::StrId::GuiTelemetryBatch, batch_args)
        : rtx::gui::formatI18nWide(rtx::gui::requireApp(hwnd).language,
                                   rtx::StrId::GuiTelemetryProgress, progress_args);
    rtx::sys::setDlgItemTextW(hwnd, IDC_LBL_TELEMETRY, status_buf.c_str());
    return 0;
}

LRESULT handleQueueUpdated(HWND hwnd) {
    const rtx::LanguageState& language = rtx::gui::requireApp(hwnd).language;
    refreshQueueListbox(hwnd);
    if (rtx::gui::requireApp(hwnd).jobQueue.isWorkerRunning()) {
        return 0;
    }
    setGuiTranscoding(rtx::gui::requireApp(hwnd), false);
    syncControlStates(hwnd);
    const auto snapshots = rtx::gui::requireApp(hwnd).jobQueue.snapshot();
    std::string lastFailedError;
    bool hasFailed = false;
    bool anyCancelled = false;
    for (const auto& j : snapshots) {
        const auto& [jid, jname, jin, jeo, jod, jprof, jst, jfi, jfp, jtp, jfps, jel, jem, jfr, jfe, jft] = j;
        (void)jid;(void)jname;(void)jin;(void)jeo;(void)jod;(void)jprof;(void)jfi;(void)jfp;(void)jtp;(void)jfps;(void)jel;(void)jfr;(void)jfe;(void)jft;
        if (jst == rtx::JobStatus::Failed) { hasFailed = true; lastFailedError = jem; }
        else if (jst == rtx::JobStatus::Cancelled) anyCancelled = true;
    }
    if (hasFailed) {
        rtx::sys::setDlgItemTextW(hwnd, IDC_LBL_STATUS, rtx::trW(language, rtx::StrId::StatusFailed));
        const std::string detail = lastFailedError.empty()
            ? rtx::tr(language, rtx::StrId::GuiUnknownError)
            : lastFailedError;
        const std::array args{
            std::pair<std::string_view, std::string_view>{"detail", detail},
        };
        const std::wstring message =
            rtx::gui::formatI18nWide(language, rtx::StrId::GuiTranscodeFailed, args);
        rtx::logError(rtx::gui::requireApp(hwnd).logger, "transcode failed: " + lastFailedError);
        rtx::sys::messageBoxW(hwnd, message.c_str(), rtx::trW(language, rtx::StrId::AppTitle),
                              MB_ICONERROR);
    } else if (anyCancelled) {
        rtx::sys::setDlgItemTextW(hwnd, IDC_LBL_STATUS, rtx::trW(language, rtx::StrId::StatusCancelled));
    } else {
        rtx::sys::sendMessageW(rtx::sys::getDlgItem(hwnd, IDC_PROGRESS), kPbmSetPos, 1000, 0);
        rtx::sys::setDlgItemTextW(hwnd, IDC_LBL_STATUS, rtx::trW(language, rtx::StrId::StatusDonePrefix));
    }
    return 0;
}

LRESULT handleOpenFile(HWND hwnd) {
    rtx::gui::WorkstationApp& app = rtx::gui::requireApp(hwnd);
    std::filesystem::path path;
    {
        std::lock_guard<std::mutex> lock(app.pendingOpenMutex);
        path = std::move(app.pendingOpenPath);
        app.pendingOpenPath.clear();
    }
    if (path.empty()) return 0;
    rtx::sys::setDlgItemTextW(hwnd, IDC_EDT_INPUT, path.c_str());
    rtx::sys::setDlgItemTextW(hwnd, IDC_EDT_OUTPUT, L"");
    return 0;
}

LRESULT handlePaint(HWND hwnd) {
    PAINTSTRUCT ps{};
    HDC hdc = rtx::sys::beginPaint(hwnd, &ps);
    RECT rc{};
    rtx::sys::getClientRect(hwnd, &rc);
    rtx::gui::paintWorkspaceChrome(hdc, rc, rtx::gui::requireApp(hwnd).workspace,
                                  rtx::gui::requireApp(hwnd).hFont.get(),
                                  rtx::gui::requireApp(hwnd).language);
    rtx::sys::endPaint(hwnd, &ps);
    return 0;
}

LRESULT handleTimer(HWND hwnd, WPARAM wParam) {
    if (wParam == 2) {
        pollPlaybackStatus(hwnd);
        presentPlaybackFrame(hwnd);
        presentTranscodePreview(hwnd);
        if (rtx::gui::requireApp(hwnd).playbackSession) {
            const rtx::TelemetrySnapshot snap = rtx::gui::requireApp(hwnd).playbackSession->telemetry();
            const int64_t playhead_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                rtx::Flicks(rtx::telemetryI64(snap, rtx::TelemetrySlot::PlayheadFlicks))).count();
            HWND track = rtx::sys::getDlgItem(hwnd, IDC_TRK_SCRUB);
            const LRESULT maxPos = rtx::sys::sendMessageW(track, kTbmGetRangeMax, 0, 0);
            if (maxPos > 0) {
                rtx::sys::sendMessageW(track, kTbmSetPos, TRUE,
                             static_cast<LPARAM>(std::clamp<int64_t>(playhead_ms, 0, maxPos)));
            }
            rtx::gui::requireApp(hwnd).project.playhead_flicks = rtx::telemetryI64(snap, rtx::TelemetrySlot::PlayheadFlicks);
            rtx::gui::updateNleTimecode(hwnd);
            rtx::gui::updatePlayerTimecode(hwnd);
            rtx::sys::invalidateRect(rtx::sys::getDlgItem(hwnd, IDC_NLE_TIMELINE), nullptr, FALSE);
        }
    }
    return 0;
}

LRESULT handleDestroy(HWND hwnd) {
    rtx::sys::unregisterHotKey(hwnd, 1);
    rtx::sys::killTimer(hwnd, 2);
    if (rtx::gui::requireApp(hwnd).exportThread.joinable()) {
        rtx::gui::requireApp(hwnd).exportThread.request_stop();
        rtx::gui::requireApp(hwnd).exportThread.join();
    }
    stopPlaybackSession(rtx::gui::requireApp(hwnd));
    // The viewport is reset below; let the posted drain finish while it is still alive.
    rtx::gui::requireApp(hwnd).waitForReaperIdle();
    rtx::gui::requireApp(hwnd).jobQueue.skipCurrentJob();
    rtx::gui::requireApp(hwnd).transcodeBorrow = nullptr;
    rtx::gui::requireApp(hwnd).previewViewport.reset();
    rtx::gui::requireApp(hwnd).hbrBg.reset();
    rtx::gui::requireApp(hwnd).hbrCtrl.reset();
    rtx::gui::requireApp(hwnd).hFont.reset();
    rtx::sys::postQuitMessage(0);
    return 0;
}

LRESULT CALLBACK windowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCCREATE) {
        const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        rtx::sys::setWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return TRUE;
    }
    if (msg == WM_NCDESTROY) {
        rtx::sys::setWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        return 0;
    }
    rtx::gui::WorkstationApp* app_ptr = rtx::gui::appFromHwnd(hwnd);
    if (!app_ptr) {
        return rtx::sys::defWindowProcW(hwnd, msg, wParam, lParam);
    }
    switch (msg) {
        case WM_CREATE:
            return handleCreate(hwnd);
        case WM_SIZE:
            if (wParam == SIZE_MINIMIZED) return 0;
            applyWorkspaceLayout(hwnd);
            if (!rtx::gui::requireApp(hwnd).inResizeDrag && (wParam == SIZE_MAXIMIZED || wParam == SIZE_RESTORED)) {
                commitViewportVsrScale(hwnd);
            }
            return 0;

        case WM_ENTERSIZEMOVE:
            rtx::gui::requireApp(hwnd).inResizeDrag = true;
            return 0;

        case WM_EXITSIZEMOVE:
            rtx::gui::requireApp(hwnd).inResizeDrag = false;
            commitViewportVsrScale(hwnd);  // dynamic VSR recompute on mouse release only
            return 0;

        case WM_DPICHANGED:
            return handleDpiChanged(hwnd, wParam, lParam);

        case WM_GETMINMAXINFO: {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
            const UINT dpi = rtx::sys::getDpiForWindow(hwnd);
            mmi->ptMinTrackSize = {MulDiv(1120, static_cast<int>(dpi), 96),
                                   MulDiv(760, static_cast<int>(dpi), 96)};
            return 0;
        }
        case WM_DROPFILES:
            return handleDropFiles(hwnd, wParam);
        case WM_APP_SPLIT_DRAG:
            return handleSplitDrag(hwnd, wParam, lParam);
        case rtx::gui::WM_APP_TIMELINE_SEEK: {
            updateNleTimecode(hwnd);
            rtx::sys::invalidateRect(rtx::sys::getDlgItem(hwnd, IDC_NLE_TIMELINE), nullptr, FALSE);
            return 0;
        }
        case rtx::gui::WM_APP_NLE_EXPORT_DONE:
            return handleNleExportDone(hwnd, lParam);
        case WM_HSCROLL: {
            if (reinterpret_cast<HWND>(lParam) == rtx::sys::getDlgItem(hwnd, IDC_TRK_SCRUB)) {
                seekPlaybackFromSlider(hwnd);
            }
            return 0;
        }
        case WM_APP_PREVIEW: {
            presentPlaybackFrame(hwnd);
            return 0;
        }
        case WM_DRAWITEM:
            if (rtx::gui::paintCommandButton(reinterpret_cast<const DRAWITEMSTRUCT*>(lParam), rtx::gui::requireApp(hwnd).hFont.get())) {
                return TRUE;
            }
            break;

        case WM_COMMAND:
            return handleCommand(hwnd, wParam);
        case WM_HOTKEY: {
            rtx::toggleLanguage(rtx::gui::requireApp(hwnd).language);
            refreshUiLanguage(hwnd);
            return 0;
        }
        case WM_SYSKEYDOWN:
            if (const std::optional<LRESULT> handled = handleSysKeyDown(hwnd, wParam, lParam)) {
                return *handled;
            }
            break;
        case WM_KEYDOWN:
            if (const std::optional<LRESULT> handled = handleKeyDown(hwnd, wParam)) {
                return *handled;
            }
            break;
        case WM_APP_PROGRESS:
            return handleAppProgress(hwnd, wParam, lParam);
        case WM_APP_QUEUE_UPDATED:
            return handleQueueUpdated(hwnd);
        case WM_APP_OPEN_FILE:
            return handleOpenFile(hwnd);
        case WM_PAINT:
            return handlePaint(hwnd);
        case WM_CTLCOLORSTATIC: {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            rtx::sys::setTextColor(hdc, rtx::gui::kClrText);
            rtx::sys::setBkColor(hdc, rtx::gui::kClrPanel);
            return reinterpret_cast<LRESULT>(rtx::gui::requireApp(hwnd).hbrBg.get());
        }
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX:
        case WM_CTLCOLORBTN: {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            rtx::sys::setTextColor(hdc, rtx::gui::kClrText);
            rtx::sys::setBkColor(hdc, rtx::gui::kClrCtrl);
            return reinterpret_cast<LRESULT>(rtx::gui::requireApp(hwnd).hbrCtrl.get());
        }
        case WM_TIMER:
            return handleTimer(hwnd, wParam);
        case WM_SETCURSOR:
            if (LOWORD(lParam) == HTERROR) {
                return TRUE;  // Wave 0-A: suppress DefWindowProc MessageBeep
            }
            break;
        case WM_SYSCHAR:
            return 0;  // Wave 0-A: absorb unmatched Alt+key chords
        case WM_DESTROY:
            return handleDestroy(hwnd);
    }
    return rtx::sys::defWindowProcW(hwnd, msg, wParam, lParam);
}
}  // namespace

namespace {
// Phase 13 (Wave 0-A / 77_ Step 2.2): Stateless /SUBSYSTEM:WINDOWS parent console binder.
// Preserves cmd.exe / pipe redirected FILE_TYPE_DISK / FILE_TYPE_PIPE handles via SetStdHandle
// and binds CONOUT$ only for unredirected console streams (zero AllocConsole flicker).
void bindParentConsoleIfNeeded() noexcept {
    HANDLE hStdOut = GetStdHandle(STD_OUTPUT_HANDLE);
    HANDLE hStdErr = GetStdHandle(STD_ERROR_HANDLE);
    const DWORD outType = (hStdOut != nullptr && hStdOut != INVALID_HANDLE_VALUE)
                              ? GetFileType(hStdOut)
                              : FILE_TYPE_UNKNOWN;
    const DWORD errType = (hStdErr != nullptr && hStdErr != INVALID_HANDLE_VALUE)
                              ? GetFileType(hStdErr)
                              : FILE_TYPE_UNKNOWN;
    const bool isOutRedirected = (outType == FILE_TYPE_DISK || outType == FILE_TYPE_PIPE);
    const bool isErrRedirected = (errType == FILE_TYPE_DISK || errType == FILE_TYPE_PIPE);

    if ((!isOutRedirected || !isErrRedirected) && AttachConsole(ATTACH_PARENT_PROCESS) != FALSE) {
        if (!isOutRedirected) {
            FILE* fpOut = nullptr;
            if (freopen_s(&fpOut, "CONOUT$", "w", stdout) == 0 && fpOut != nullptr) {
                (void)setvbuf(stdout, nullptr, _IONBF, 0);
                HANDLE hConOut = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE,
                                             FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                             OPEN_EXISTING, 0, nullptr);
                if (hConOut != INVALID_HANDLE_VALUE) {
                    SetStdHandle(STD_OUTPUT_HANDLE, hConOut);
                }
            }
        } else {
            SetStdHandle(STD_OUTPUT_HANDLE, hStdOut);
        }
        if (!isErrRedirected) {
            FILE* fpErr = nullptr;
            if (freopen_s(&fpErr, "CONOUT$", "w", stderr) == 0 && fpErr != nullptr) {
                (void)setvbuf(stderr, nullptr, _IONBF, 0);
                HANDLE hConErr = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE,
                                             FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                             OPEN_EXISTING, 0, nullptr);
                if (hConErr != INVALID_HANDLE_VALUE) {
                    SetStdHandle(STD_ERROR_HANDLE, hConErr);
                }
            }
        } else {
            SetStdHandle(STD_ERROR_HANDLE, hStdErr);
        }
        SetConsoleOutputCP(CP_UTF8);
        std::ios::sync_with_stdio(true);
        std::cout.clear();
        std::cerr.clear();
    }
}
}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, LPWSTR /*commandLine*/, int showCommand) {
    rtx::initRuntimeEnvironment();

    const std::vector<std::wstring> argv = rtx::sys::parseCommandLineW(GetCommandLineW());
    const std::span<const std::wstring> args(argv);
    std::wstring quickPlayFile;
    if (args.size() == 2 && !args[1].empty() && args[1][0] != L'-' &&
        std::filesystem::exists(args[1])) {
        quickPlayFile = args[1];
    } else if (args.size() > 1) {
        bindParentConsoleIfNeeded();
        std::vector<std::string> cliArgs;
        cliArgs.reserve(args.size());
        for (const auto& a : args) {
            cliArgs.push_back(wideToUtf8(a));
        }
        std::vector<char*> cliPtrs;
        cliPtrs.reserve(cliArgs.size() + 1);
        for (auto& arg_str : cliArgs) {
            cliPtrs.push_back(arg_str.data());
        }
        cliPtrs.push_back(nullptr);
        return rtxCliMain(static_cast<int>(cliArgs.size()), cliPtrs.data());
    }

    // One CineRTX instance per user (SPEC §3.6): the first launch owns the
    // named mutex and serves the control pipe; later launches hand over.
    rtx::UniqueHandle instance_mutex = rtx::instance::acquireMutex(rtx::instance::kMutexName);
    if (!instance_mutex) {
        bool activated = false;
        rtx::instance::Pipe pipe = rtx::instance::connectPipe(rtx::instance::kPipeName);
        if (pipe.first) {
            rtx::json::Json request{{"op", "activate"}};
            if (!quickPlayFile.empty()) {
                request = rtx::json::Json{
                    {"op", "open"},
                    {"path", rtx::str::pathToUtf8(std::filesystem::absolute(
                                 std::filesystem::path(quickPlayFile)))}};
            }
            (void)rtx::instance::sendLine(pipe.first, rtx::instance::encodeLine(request));
            if (const std::optional<std::string> line = rtx::instance::readLine(pipe)) {
                if (const auto reply = rtx::instance::decodeLine(*line)) {
                    activated = reply->value("window", false);
                }
            }
        }
        if (activated) return 0;
        bindParentConsoleIfNeeded();
        std::cerr << "CineRTX is already running without a window (CLI transcode or WebUI); "
                     "finish or close it first\n";
        return 1;
    }

    // Wave D-3 (80_ Task D-3): Load user32.dll / gdi32.dll ONLY after entering desktop GUI branch.
    if (!rtx::sys::ensureUser32Loaded()) {
        return 1;
    }
    (void)rtx::sys::ensureGdi32Loaded();
    // The GUI composition root: this app owns the logger every GUI component uses.
    auto app_owner = std::make_unique<rtx::gui::WorkstationApp>();
    // ISSUE-027 (P-3h): declare Per-Monitor DPI Aware V2 before the first window exists, so the client rect, the
    // composition swap chain and the presented frame all use physical pixels instead of DWM-scaled logical ones.
    const BOOL dpi_aware =
        rtx::sys::setProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    rtx::logInfo(app_owner->logger, std::format("gui: per-monitor DPI aware V2 {}, system dpi {}", dpi_aware ? "declared" : "unavailable",
                             rtx::sys::getDpiForSystem()));
    // F-1: list this exe under "Open with" for media files. Per-user and idempotent; never changes the default app.
    std::wstring exePath(32767, L'\0');
    exePath.resize(GetModuleFileNameW(nullptr, exePath.data(), static_cast<DWORD>(exePath.size())));
    const bool openWithOk =
        rtx::gui::registerOpenWithCandidates(kOpenWithApplicationsRoot, exePath, rtx::gui::kMediaExtensions);
    rtx::logInfo(app_owner->logger, std::format("gui: Open with registration {}", openWithOk ? "updated" : "failed"));
    const DWORD icce[2] = {sizeof(DWORD) * 2u, kIccInitFlags};
    (void)rtx::sys::initCommonControlsEx(icce);
    if (!rtx::gui::registerTimelineCanvasWindowClass(instance)) {
        return 1;
    }
    WNDCLASSEXW wc{
        .cbSize = sizeof(WNDCLASSEXW),
        .style = CS_HREDRAW | CS_VREDRAW,
        .lpfnWndProc = windowProc,
        .hInstance = instance,
        .hIcon = rtx::sys::loadIconW(nullptr, IDI_APPLICATION),
        .hCursor = rtx::sys::loadCursorW(nullptr, IDC_ARROW),
        .hbrBackground = nullptr,
        .lpszClassName = L"CineRtxNativeGui",
        .hIconSm = rtx::sys::loadIconW(nullptr, IDI_APPLICATION)
    };
    if (rtx::sys::registerClassExW(&wc) == 0) {
        return 1;
    }
    // Create hidden at a nominal size and correct it to the DPI of the monitor the window landed
    // on before the first show: getDpiForSystem would size for the primary monitor instead.
    HWND hwnd = rtx::sys::createWindowExW(
        WS_EX_ACCEPTFILES,
        wc.lpszClassName,
        rtx::trW(app_owner->language, rtx::StrId::AppTitle),
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT,
        1220, 860,
        nullptr, nullptr, instance, app_owner.get()
    );
    if (hwnd == nullptr) {
        return 1;
    }
    {
        const UINT dpi = rtx::sys::getDpiForWindow(hwnd);
        RECT wr{0, 0, MulDiv(1220, static_cast<int>(dpi), 96), MulDiv(860, static_cast<int>(dpi), 96)};
        rtx::sys::adjustWindowRectExForDpi(&wr, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);
        rtx::sys::setWindowPos(hwnd, nullptr, 0, 0, wr.right - wr.left, wr.bottom - wr.top,
                               SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    rtx::sys::showWindow(hwnd, showCommand == SW_HIDE ? SW_SHOWNORMAL : showCommand);
    rtx::sys::updateWindow(hwnd);

    // Control-pipe service for this instance: window activation, WebUI
    // handoff and transcode submission all run against the one GUI queue.
    std::atomic<HWND> instance_window{hwnd};
    std::mutex webui_mutex;
    std::function<void()> webui_stop;
    std::string webui_url;
    int webui_port = 0;
    std::filesystem::path webui_state;
    std::jthread instance_server([&](std::stop_token stop) {
        const bool serving = rtx::instance::serve(
            rtx::instance::kPipeName,
            [&](const rtx::json::Json& request, const rtx::instance::Emit& emit,
                std::stop_token request_stop) {
                rtx::instance::handleRequest(
                    request, emit, app_owner->jobQueue, app_owner->language,
                    [&instance_window, app = app_owner.get()](
                        const std::optional<std::filesystem::path>& open_path) {
                        HWND window = instance_window.load();
                        if (window == nullptr) return false;
                        if (open_path) {
                            {
                                std::lock_guard<std::mutex> lock(app->pendingOpenMutex);
                                app->pendingOpenPath = *open_path;
                            }
                            if (!rtx::sys::postMessageW(window, WM_APP_OPEN_FILE, 0, 0)) {
                                return false;
                            }
                        }
                        rtx::sys::showWindow(window, SW_RESTORE);
                        if (HMODULE user32 = GetModuleHandleW(L"user32.dll")) {
                            using Fn = BOOL(WINAPI*)(HWND);
                            const auto foreground = reinterpret_cast<Fn>(reinterpret_cast<void*>(
                                GetProcAddress(user32, "SetForegroundWindow")));
                            if (foreground != nullptr) foreground(window);
                        }
                        return true;
                    },
                    [&](int port, const std::filesystem::path& state,
                        std::string& error) -> std::optional<std::string> {
                        std::lock_guard<std::mutex> lock(webui_mutex);
                        if (!webui_stop) {
                            std::string url;
                            std::function<void()> stop = rtx::web::startWebUi(
                                port, state, app_owner->logger, app_owner->language,
                                app_owner->jobQueue, false, url);
                            if (!stop) return std::nullopt;
                            webui_stop = std::move(stop);
                            webui_url = std::move(url);
                            webui_port = port;
                            webui_state = state;
                            return webui_url;
                        }
                        return rtx::instance::reuseWebUi(webui_port, webui_state, webui_url, port,
                                                        state, error);
                    },
                    request_stop);
            },
            stop);
        if (!serving) {
            rtx::logError(app_owner->logger,
                          "instance: cannot create an owner-only control pipe; later launches "
                          "cannot reach this process");
        }
    });

    if (!quickPlayFile.empty()) {
            rtx::sys::setDlgItemTextW(hwnd, IDC_EDT_INPUT, quickPlayFile.c_str());
        rtx::sys::setDlgItemTextW(hwnd, IDC_EDT_OUTPUT, L"");
        autoFillOutputPath(hwnd);
        setWorkspace(hwnd, rtx::gui::WorkspaceMode::Player);
        setBorderlessFullscreen(hwnd, true);
        applyProbedMedia(hwnd, std::filesystem::path(quickPlayFile));
        if (!startPlaybackSession(hwnd, std::filesystem::path(quickPlayFile))) {
            app_owner->isPlaying = false;
            rtx::gui::setGuiPlaying(*app_owner, false);
            rtx::logError(app_owner->logger, "quick-play launch failed: " + wideToUtf8(quickPlayFile));
        } else {
            rtx::sys::invalidateRect(rtx::sys::getDlgItem(hwnd, IDC_BTN_PLAYER_PLAY), nullptr, FALSE);
            rtx::logInfo(app_owner->logger, "quick-play launch: " + wideToUtf8(quickPlayFile) + " playback started");
        }
    }
    MSG msg{};
    while (rtx::sys::getMessageW(&msg, nullptr, 0, 0) > 0) {
        rtx::sys::translateMessage(&msg);
        rtx::sys::dispatchMessageW(&msg);
    }
    rtx::instance::stopServer(instance_server, rtx::instance::kPipeName);
    if (webui_stop) webui_stop();
    return static_cast<int>(msg.wParam);
}
