// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors

#include "workstation_canvas.h"
#include "workstation_canvas_internal.h"

#include "rtx/sys_dynload.h"

namespace rtx::gui {

void refreshBinListbox(HWND hwnd) {
    rtx::sys::sendDlgItemMessageW(hwnd, IDC_LST_BIN, LB_RESETCONTENT, 0, 0);
    const rtx::NleProject& project = requireApp(hwnd).project;
    for (const rtx::TimelineClip& clip : project.clips) {
        const auto& [cid, caid, cname, clane, cstart, cinf, coutf, cgain] = clip;
        (void)cid;(void)caid;(void)clane;(void)cstart;(void)cinf;(void)coutf;(void)cgain;
        const std::wstring wname = utf8ToWide(cname);
        rtx::sys::sendDlgItemMessageW(hwnd, IDC_LST_BIN, LB_ADDSTRING, 0,
                            reinterpret_cast<LPARAM>(wname.c_str()));
    }
}

void addFilesToBin(HWND hwnd, const std::vector<std::wstring>& paths) {
    rtx::NleProject& project = requireApp(hwnd).project;
    int64_t end_flicks = project.timelineDurationFlicks();
    for (const std::wstring& path : paths) {
        const auto [media_w, media_h, media_dur, media_ok] = probeMediaFile(path);
        const int64_t dur = media_ok ? media_dur : kDefaultTimelineSpan.count();
        const std::string name = wideToUtf8(std::filesystem::path(path).filename().wstring());
        auto asset_id = rtx::nleRegisterAsset(project, rtx::makeNleAsset(
            0, "asset-" + std::to_string(project.next_id), name, wideToUtf8(path), dur, media_w, media_h, false));
        if (!asset_id.has_value()) continue;
        auto v_clip_id = rtx::nleAddClip(project, requireApp(hwnd).history, rtx::makeTimelineClip(
            0, *asset_id, name, 1, end_flicks, 0, dur, 1.0f));
        // S-1.4：同步向 A1 主音轨插入对应音频段，严禁 A1 留空。
        (void)rtx::nleAddClip(project, requireApp(hwnd).history, rtx::makeTimelineClip(
            0, *asset_id, name + " [A1]", 2, end_flicks, 0, dur, 1.0f));
        if (v_clip_id.has_value()) {
            project.selected_clip_id = *v_clip_id;
            end_flicks += dur;
        }
    }
    refreshBinListbox(hwnd);
    rtx::sys::invalidateRect(rtx::sys::getDlgItem(hwnd, IDC_NLE_TIMELINE), nullptr, FALSE);
    rtx::logInfo(requireApp(hwnd).logger, "media bin now holds " + std::to_string(project.clips.size()) + " clip(s)");
}

void updateNleTimecode(HWND hwnd) {
    const WorkstationApp& app = requireApp(hwnd);
    const rtx::NleProject& project = app.project;
    rtx::sys::setDlgItemTextW(hwnd, IDC_LBL_TIMECODE,
                    formatFlicksTimecode(app.language, project.playhead_flicks,
                                         effectiveTimelineSpan(app, project)).c_str());
}

void onNleMarkIn(HWND hwnd) {
    rtx::NleProject& project = requireApp(hwnd).project;
    project.mark_in_flicks = project.playhead_flicks;
    if (project.mark_out_flicks >= 0 && project.mark_out_flicks <= project.mark_in_flicks) {
        project.mark_out_flicks = -1;
    }
    rtx::sys::invalidateRect(rtx::sys::getDlgItem(hwnd, IDC_NLE_TIMELINE), nullptr, FALSE);
    rtx::logInfo(requireApp(hwnd).logger, "NLE mark IN at " + std::to_string(project.mark_in_flicks) + " flicks");
}

void onNleMarkOut(HWND hwnd) {
    rtx::NleProject& project = requireApp(hwnd).project;
    project.mark_out_flicks = project.playhead_flicks;
    if (project.mark_in_flicks >= 0 && project.mark_out_flicks <= project.mark_in_flicks) {
        project.mark_in_flicks = -1;
    }
    rtx::sys::invalidateRect(rtx::sys::getDlgItem(hwnd, IDC_NLE_TIMELINE), nullptr, FALSE);
    rtx::logInfo(requireApp(hwnd).logger, "NLE mark OUT at " + std::to_string(project.mark_out_flicks) + " flicks");
}

void onNleRazor(HWND hwnd) {
    rtx::NleProject& project = requireApp(hwnd).project;
    if (project.selected_clip_id == 0) {
        return;
    }
    if (auto split = rtx::nleSplitClip(project, requireApp(hwnd).history, project.selected_clip_id,
                                       project.playhead_flicks);
        split.has_value()) {
        refreshBinListbox(hwnd);
        rtx::sys::invalidateRect(rtx::sys::getDlgItem(hwnd, IDC_NLE_TIMELINE), nullptr, FALSE);
        rtx::logInfo(requireApp(hwnd).logger, "NLE razor cut at " + std::to_string(project.playhead_flicks) + " flicks");
    }
}

void onNleDeleteSelected(HWND hwnd) {
    rtx::NleProject& project = requireApp(hwnd).project;
    if (project.selected_clip_id == 0) {
        return;
    }
    if (rtx::nleDeleteClip(project, requireApp(hwnd).history, project.selected_clip_id).has_value()) {
        refreshBinListbox(hwnd);
        rtx::sys::invalidateRect(rtx::sys::getDlgItem(hwnd, IDC_NLE_TIMELINE), nullptr, FALSE);
    }
}

void onNleUndo(HWND hwnd) {
    if (rtx::nleUndo(requireApp(hwnd).project, requireApp(hwnd).history).has_value()) {
        refreshBinListbox(hwnd);
        rtx::sys::invalidateRect(rtx::sys::getDlgItem(hwnd, IDC_NLE_TIMELINE), nullptr, FALSE);
    }
}

void onNleRedo(HWND hwnd) {
    if (rtx::nleRedo(requireApp(hwnd).project, requireApp(hwnd).history).has_value()) {
        refreshBinListbox(hwnd);
        rtx::sys::invalidateRect(rtx::sys::getDlgItem(hwnd, IDC_NLE_TIMELINE), nullptr, FALSE);
    }
}

void onNleExportSequence(HWND hwnd) {
    if (guiIsTranscoding(requireApp(hwnd))) {
        return;
    }
    if (requireApp(hwnd).exportThread.joinable()) {
        requireApp(hwnd).exportThread.request_stop();
        requireApp(hwnd).exportThread.join();
    }
    const rtx::NleProject snapshot = requireApp(hwnd).project;
    rtx::TranscodeProfile profile = collectProfileFromUi(hwnd);
    setGuiTranscoding(requireApp(hwnd), true);
    syncControlStates(hwnd);
    WorkstationApp* export_app = appFromControl(hwnd);
    export_app->exportThread = std::jthread([hwnd, export_app, snapshot, profile = std::move(profile)](std::stop_token stop) mutable {
        auto msg = std::make_unique<std::wstring>();
        auto compiled = rtx::compileRenderGraph(snapshot);
        if (!compiled.has_value()) {
            const std::string detail = compiled.error().message;
            const std::array args{std::pair<std::string_view, std::string_view>{"detail", detail}};
            *msg = formatI18nWide((*export_app).language, rtx::StrId::GuiNleExportFailed, args);
        } else if (stop.stop_requested()) {
            *msg = rtx::trW((*export_app).language, rtx::StrId::GuiNleExportCancelled);
        } else {
            if (profile.input.empty()) {
                const auto& [first_src, s_in, s_out, t_in, t_out, hc, fk] = compiled->front();
                (void)s_in; (void)s_out; (void)t_in; (void)t_out; (void)hc; (void)fk;
                profile.input = first_src;
            }
            (void)rtx::validateAndNormalizeProfile(profile, false);
            profile.output = rtx::deriveOutputPath(profile.input, profile.codec, profile.output,
                                                   profile.auto_output);
            rtx::HwTranscodeOptions opts = rtx::profileToHwOptions(profile);
            opts.cancel = &(*export_app).cancelRequested;
            opts.split_ratio = &(*export_app).splitRatio;
            auto exported = rtx::runNvidiaRemasterRenderGraph((*export_app).logger, opts, *compiled, stop);
            if (!exported.has_value()) {
                const std::string detail = exported.error().message;
                const std::array args{std::pair<std::string_view, std::string_view>{"detail", detail}};
                *msg = formatI18nWide((*export_app).language, rtx::StrId::GuiNleExportFailed, args);
            } else {
                const std::string video_tracks = std::to_string(compiled->size());
                const std::string frames = std::to_string(exported->frames_encoded);
                const std::array args{
                    std::pair<std::string_view, std::string_view>{"video_tracks", video_tracks},
                    std::pair<std::string_view, std::string_view>{"audio_tracks", "0"},
                    std::pair<std::string_view, std::string_view>{"frames", frames},
                };
                *msg = formatI18nWide((*export_app).language, rtx::StrId::GuiNleExportComplete, args);
            }
        }
        if (!stop.stop_requested() && rtx::sys::isWindow(hwnd)) {
            if (!rtx::sys::postMessageW(hwnd, WM_APP_NLE_EXPORT_DONE, 0,
                              reinterpret_cast<LPARAM>(msg.get()))) {
                setGuiTranscoding(*export_app, false);
            } else {
                (void)msg.release();
            }
        } else {
            setGuiTranscoding(*export_app, false);
        }
    });
}

}  // namespace rtx::gui
