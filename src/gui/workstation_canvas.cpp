// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors

#include "workstation_canvas.h"

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#include <d3d12.h>
#include <windowsx.h>
#include "rtx/sys_dynload.h"

#include "rtx/flicks.h"
#include "rtx/i18n.h"
#include "rtx/string_utils.h"
#include "rtx/io.h"
#include "rtx/geometry.h"
#include "rtx/logger.h"
#include "rtx/ngx_remaster.h"
#include "rtx/playback_enhance.h"
#include "rtx/playback_session.h"
#include "preview_viewport.h"
#include "rtx/ui_node.h"

#include "shim_probe.h"

#include <algorithm>
#include <cwchar>
#include <utility>

namespace rtx::gui {
namespace {

constexpr int kTrackCount = static_cast<int>(rtx::kNleTrackCount);
constexpr wchar_t kTrackLabels[kTrackCount][4] = {L"V2", L"V1", L"A1", L"S1"};
constexpr wchar_t kTimelineCanvasClass[] = L"RTXTimelineCanvasWnd";
constexpr wchar_t kProgressClassW[] = L"msctls_progress32";
constexpr wchar_t kTrackbarClassW[] = L"msctls_trackbar32";
constexpr UINT kPbmSetRange32 = WM_USER + 6;
constexpr UINT kTbmGetPos     = WM_USER;
constexpr UINT kTbmSetPos     = WM_USER + 5;
constexpr UINT kTbmSetRange   = WM_USER + 6;
constexpr DWORD kTbsHorz      = 0x0000u;

[[nodiscard]] int64_t effectiveTimelineSpan(const WorkstationApp& app,
                                            const rtx::NleProject& project) noexcept {
    return std::max<int64_t>({project.timelineDurationFlicks(),
                              app.mediaDurationFlicks,
                              kDefaultTimelineSpan.count()});
}
void fillRect(HDC hdc, const RECT& rc, COLORREF color) {
    rtx::sys::setDCBrushColor(hdc, color);
    rtx::sys::fillRect(hdc, &rc, static_cast<HBRUSH>(rtx::sys::getStockObject(DC_BRUSH)));
}
void frameRect(HDC hdc, const RECT& rc, COLORREF color) {
    rtx::sys::setDCBrushColor(hdc, color);
    rtx::sys::frameRect(hdc, &rc, static_cast<HBRUSH>(rtx::sys::getStockObject(DC_BRUSH)));
}
void drawTextDim(HDC hdc, const RECT& rc, const wchar_t* text, COLORREF color, HFONT font,
                 UINT flags = DT_LEFT | DT_VCENTER | DT_SINGLELINE) {
    HFONT old = (font != nullptr) ? (HFONT)rtx::sys::selectObject(hdc, font) : nullptr;
    rtx::sys::setTextColor(hdc, color);
    rtx::sys::setBkMode(hdc, TRANSPARENT);
    rtx::sys::drawTextW(hdc, text, -1, const_cast<LPRECT>(&rc), flags);
    if (old != nullptr) {
        rtx::sys::selectObject(hdc, old);
    }
}
void drawBrandMark(HDC hdc, int x, int y, int w, int h) {
    POINT pts[4] = {
        {x, y},
        {x + w, y},
        {x + w - (h / 3), y + h},
        {x, y + h},
    };
    HBRUSH old = static_cast<HBRUSH>(rtx::sys::selectObject(hdc, rtx::sys::getStockObject(DC_BRUSH)));
    rtx::sys::setDCBrushColor(hdc, kClrNvGreen);
    rtx::sys::setPolyFillMode(hdc, WINDING);
    rtx::sys::polygon(hdc, pts, 4);
    rtx::sys::selectObject(hdc, old);
}
int timelineRulerHeight(int dpi) { return MulDiv(24, dpi, 96); }
int timelineLaneHeight(int dpi) { return MulDiv(44, dpi, 96); }

RECT laneRect(const RECT& area, int track, int dpi) {
    const int ruler = timelineRulerHeight(dpi);
    const int lane = timelineLaneHeight(dpi);
    RECT rc{area.left, area.top + ruler + track * lane, area.right,
            area.top + ruler + (track + 1) * lane};
    return rc;
}
int64_t timelineXToFlicks(const WorkstationApp& app, const RECT& area,
                          const rtx::NleProject& project, int x, int dpi) {
    const int64_t span = effectiveTimelineSpan(app, project);
    const int offset = MulDiv(56, dpi, 96);
    const int width = area.right - area.left - offset;
    if (width <= 0 || span <= 0) {
        return 0;
    }
    const double ratio = std::clamp(
        static_cast<double>(x - area.left - offset) / static_cast<double>(width), 0.0, 1.0);
    return static_cast<int64_t>(ratio * static_cast<double>(span));
}
int timelineFlicksToX(const WorkstationApp& app, const RECT& area,
                      const rtx::NleProject& project, int64_t flicks, int dpi) {
    const int64_t span = effectiveTimelineSpan(app, project);
    const int offset = MulDiv(56, dpi, 96);
    const int width = area.right - area.left - offset;
    if (width <= 0 || span <= 0) {
        return area.left + offset;
    }
    const double ratio = std::clamp(
        static_cast<double>(flicks) / static_cast<double>(span), 0.0, 1.0);
    return area.left + offset + static_cast<int>(ratio * static_cast<double>(width));
}
LRESULT CALLBACK timelineCanvasProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCCREATE) {
        const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        rtx::sys::setWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return TRUE;
    }
    if (msg == WM_NCDESTROY) {
        rtx::sys::setWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        return 0;
    }
    WorkstationApp* app_ptr = appFromControl(hwnd);
    if (!app_ptr) {
        return rtx::sys::defWindowProcW(hwnd, msg, wParam, lParam);
    }
    WorkstationApp& app = *app_ptr;
    switch (msg) {
        case WM_SETFONT:
            app.timelineFont = reinterpret_cast<HFONT>(wParam);
            rtx::sys::invalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_GETFONT:
            return reinterpret_cast<LRESULT>(app.timelineFont);
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            RECT rc{};
            rtx::sys::getClientRect(hwnd, &rc);
            PAINTSTRUCT ps{};
            HDC hdc = rtx::sys::beginPaint(hwnd, &ps);
            paintTimelineCanvas(hwnd, rc, app.project, app.timelineFont);
            (void)hdc;
            rtx::sys::endPaint(hwnd, &ps);
            return 0;
        }
        case WM_LBUTTONDOWN: {
            app.timelineDragging = true;
            rtx::sys::setCapture(hwnd);
            RECT rc{};
            rtx::sys::getClientRect(hwnd, &rc);
            const int dpi = rtx::sys::getDpiForWindow(hwnd);
            const int click_x = GET_X_LPARAM(lParam);
            const int click_y = GET_Y_LPARAM(lParam);
            const int64_t click_flicks = timelineXToFlicks(app, rc, app.project, click_x, dpi);
            app.project.playhead_flicks = click_flicks;

            // S-1.4：根据鼠标 (lane, x) 命中选中对应时间轴片段。
            int hit_lane = -1;
            for (int lane = 0; lane < kTrackCount; ++lane) {
                const RECT lr = laneRect(rc, lane, dpi);
                if (click_y >= lr.top && click_y < lr.bottom) {
                    hit_lane = lane;
                    break;
                }
            }
            if (hit_lane >= 0) {
                for (const rtx::TimelineClip& clip : app.project.clips) {
                    const auto& [cid, caid, cname, clane, cstart, cinf, coutf, cgain] = clip;
                    (void)caid;(void)cname;(void)cinf;(void)coutf;(void)cgain;
                    const int64_t clip_end = cstart + rtx::nleClipDuration(clip);
                    if (clane == hit_lane && click_flicks >= cstart && click_flicks <= clip_end) {
                        app.project.selected_clip_id = cid;
                        break;
                    }
                }
            }
            rtx::sys::sendMessageW(rtx::sys::getParent(hwnd), WM_APP_TIMELINE_SEEK, 0, 0);
            rtx::sys::invalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_MOUSEMOVE:
            if (app.timelineDragging) {
                RECT rc{};
                rtx::sys::getClientRect(hwnd, &rc);
                const int dpi = rtx::sys::getDpiForWindow(hwnd);
                app.project.playhead_flicks =
                    timelineXToFlicks(app, rc, app.project, GET_X_LPARAM(lParam), dpi);
                rtx::sys::sendMessageW(rtx::sys::getParent(hwnd), WM_APP_TIMELINE_SEEK, 0, 0);
                rtx::sys::invalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_LBUTTONUP:
            app.timelineDragging = false;
            rtx::sys::releaseCapture();
            return 0;
        default:
            return rtx::sys::defWindowProcW(hwnd, msg, wParam, lParam);
    }
}

// P-13: pipeline card canvas.  Dragging swaps only the candidate track held in
// the app; no GPU resource is touched until (and unless) the drop is applied.
constexpr wchar_t kPipelineCanvasClass[] = L"RTXPipelineCanvasWnd";


RECT pipelineCardRect(const RECT& area, int index, int dpi) {
    const int gap = MulDiv(8, dpi, 96);
    const int inset = MulDiv(8, dpi, 96);
    const int title = MulDiv(22, dpi, 96);
    const int total = static_cast<int>(rtx::kPipelineCardCount);
    const int width = (area.right - area.left - 2 * inset - gap * (total - 1)) / total;
    const int left = area.left + inset + index * (width + gap);
    return RECT{left, area.top + title, left + width, area.bottom - inset};
}

int pipelineCardHit(const RECT& area, int dpi, int x, int y) {
    for (int i = 0; i < static_cast<int>(rtx::kPipelineCardCount); ++i) {
        const RECT card = pipelineCardRect(area, i, dpi);
        if (hitTestRect(static_cast<float>(card.left), static_cast<float>(card.top),
                        static_cast<float>(card.right - card.left),
                        static_cast<float>(card.bottom - card.top),
                        static_cast<float>(x), static_cast<float>(y))) {
            return i;
        }
    }
    return -1;
}

void drawTextView(HDC hdc, const RECT& rc, std::wstring_view text, COLORREF color, HFONT font,
                  UINT flags) {
    if (text.empty()) return;
    HFONT old = (font != nullptr) ? static_cast<HFONT>(rtx::sys::selectObject(hdc, font)) : nullptr;
    rtx::sys::setTextColor(hdc, color);
    rtx::sys::setBkMode(hdc, TRANSPARENT);
    RECT area = rc;
    rtx::sys::drawTextW(hdc, text.data(), static_cast<int>(text.size()), &area, flags);
    if (old != nullptr) rtx::sys::selectObject(hdc, old);
}

LRESULT CALLBACK pipelineCanvasProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCCREATE) {
        const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        rtx::sys::setWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return TRUE;
    }
    if (msg == WM_NCDESTROY) {
        rtx::sys::setWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        return 0;
    }
    WorkstationApp* app_ptr = appFromControl(hwnd);
    if (!app_ptr) {
        return rtx::sys::defWindowProcW(hwnd, msg, wParam, lParam);
    }
    WorkstationApp& app = *app_ptr;
    switch (msg) {
        case WM_SETFONT:
            app.pipelineFont = reinterpret_cast<HFONT>(wParam);
            rtx::sys::invalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_GETFONT:
            return reinterpret_cast<LRESULT>(app.pipelineFont);
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            RECT rc{};
            rtx::sys::getClientRect(hwnd, &rc);
            PAINTSTRUCT ps{};
            rtx::sys::beginPaint(hwnd, &ps);
            paintPipelineCards(hwnd, rc, app, app.pipelineFont);
            rtx::sys::endPaint(hwnd, &ps);
            return 0;
        }
        case WM_LBUTTONDOWN: {
            if (guiIsTranscoding(app)) return 0;
            RECT rc{};
            rtx::sys::getClientRect(hwnd, &rc);
            const int dpi = rtx::sys::getDpiForWindow(hwnd);
            const int index = pipelineCardHit(rc, dpi, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            const auto track = pipelineTrackStages(app.profile);
            if (index >= 0 && (track[index] == rtx::PipelineStage::Vsr ||
                               track[index] == rtx::PipelineStage::Fruc)) {
                app.pipelineDragIndex = index;
                app.pipelineDragOrder = track;
                rtx::sys::setCapture(hwnd);
                rtx::sys::invalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_MOUSEMOVE:
            if (app.pipelineDragIndex >= 0) {
                RECT rc{};
                rtx::sys::getClientRect(hwnd, &rc);
                const int dpi = rtx::sys::getDpiForWindow(hwnd);
                const int over = pipelineCardHit(rc, dpi, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
                if (over >= 0 && over != app.pipelineDragIndex) {
                    std::swap(app.pipelineDragOrder[app.pipelineDragIndex],
                              app.pipelineDragOrder[over]);
                    app.pipelineDragIndex = over;
                    rtx::sys::invalidateRect(hwnd, nullptr, FALSE);  // labels only
                }
            }
            return 0;
        case WM_LBUTTONUP:
            if (app.pipelineDragIndex >= 0) {
                const auto [applied, reason] = applyPipelineCardDrop(app.profile, app.pipelineDragOrder);
                rtx::sys::setDlgItemTextW(
                    rtx::sys::getParent(hwnd), IDC_LBL_STATUS,
                    applied ? L"" : rtx::trW(app.language, pipelineRejectStrId(reason)));
                app.pipelineDragIndex = -1;
                rtx::sys::releaseCapture();
                rtx::sys::invalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_CAPTURECHANGED:
            if (app.pipelineDragIndex >= 0) {
                app.pipelineDragIndex = -1;
                rtx::sys::invalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        default:
            return rtx::sys::defWindowProcW(hwnd, msg, wParam, lParam);
    }
}
}  // namespace

const wchar_t* chromeText(const rtx::LanguageState& language, ChromeText id) noexcept {
    switch (id) {
        case ChromeText::WsEncoder: return rtx::trW(language, rtx::StrId::GuiWorkspaceEncoder);
        case ChromeText::WsPlayer: return rtx::trW(language, rtx::StrId::GuiWorkspacePlayer);
        case ChromeText::WsNle: return rtx::trW(language, rtx::StrId::GuiWorkspaceNle);
        case ChromeText::PresetMaster: return rtx::trW(language, rtx::StrId::GuiPresetMaster);
        case ChromeText::PresetRife: return rtx::trW(language, rtx::StrId::GuiPresetRife);
        case ChromeText::PresetEsports: return rtx::trW(language, rtx::StrId::GuiPresetEsports);
        case ChromeText::PresetCompat: return rtx::trW(language, rtx::StrId::GuiPresetCompat);
        case ChromeText::PresetNative: return rtx::trW(language, rtx::StrId::GuiPresetNative);
        case ChromeText::QueueAdd: return rtx::trW(language, rtx::StrId::GuiQueueAdd);
        case ChromeText::QueueRemove: return rtx::trW(language, rtx::StrId::GuiQueueRemove);
        case ChromeText::QueueClear: return rtx::trW(language, rtx::StrId::GuiQueueClear);
        case ChromeText::MarkIn: return rtx::trW(language, rtx::StrId::GuiMarkIn);
        case ChromeText::MarkOut: return rtx::trW(language, rtx::StrId::GuiMarkOut);
        case ChromeText::Razor: return rtx::trW(language, rtx::StrId::GuiRazor);
        case ChromeText::StepBack: return rtx::trW(language, rtx::StrId::GuiStepBack);
        case ChromeText::StepFwd: return rtx::trW(language, rtx::StrId::GuiStepForward);
        case ChromeText::SendEncoder: return rtx::trW(language, rtx::StrId::GuiSendEncoder);
        case ChromeText::Probe: return rtx::trW(language, rtx::StrId::GuiProbe);
        case ChromeText::LangButton: return rtx::trW(language, rtx::StrId::GuiLanguageToggle);
        case ChromeText::Play: return rtx::trW(language, rtx::StrId::GuiPlay);
        case ChromeText::Pause: return rtx::trW(language, rtx::StrId::GuiPause);
        case ChromeText::FullscreenHint: return rtx::trW(language, rtx::StrId::GuiFullscreenHint);
        case ChromeText::Subtitle: return rtx::trW(language, rtx::StrId::GuiSubtitle);
        default: return L"";
    }
}
void setGuiPlaying(WorkstationApp& app, bool playing) noexcept {
    app.playing.store(playing, std::memory_order_release);
}
bool guiIsPlaying(const WorkstationApp& app) noexcept {
    return app.playing.load(std::memory_order_acquire);
}
const wchar_t* playbackCaption(const WorkstationApp& app) noexcept {
    return chromeText(app.language, guiIsPlaying(app) ? ChromeText::Pause : ChromeText::Play);
}
bool applyGoldenPreset(std::string_view preset_id, rtx::TranscodeProfile& profile) {
    // {id, codec, preset, resolution, vsr_enabled (-1=keep), vsr_quality, fps_mode, peak_nits (0=keep)}
    using PresetRow = std::tuple<const char*, const char*, int, const char*, int, int, const char*, int>;
    static constexpr PresetRow kPresets[] = {
        {"master",  "av1",  5, "4k",     1,  4, "60-nvofa",  1000},
        {"rife",    "av1",  6, "4k",    -1,  4, "60-rife",      0},
        {"esports", "av1",  4, "4k",    -1,  4, "120-nvofa",    0},
        {"compat",  "hevc", 5, "2k",    -1,  3, "60-nvofa",     0},
        {"native",  "av1",  6, "native", 0,  4, "original",     0},
    };
    for (const auto& [id, codec, level, res, vsr_on, vsr_q, fps, nits] : kPresets) {
        if (preset_id == id) {
            profile.codec = codec;
            profile.preset = level;
            profile.resolution = res;
            if (vsr_on >= 0) profile.vsr_enabled = (vsr_on != 0);
            profile.vsr_quality = vsr_q;
            profile.fps_mode = fps;
            if (nits > 0) profile.peak_nits = nits;
            return true;
        }
    }
    return false;
}
void paintWorkspaceChrome(HDC hdc, const RECT& client, WorkspaceMode mode, HFONT font,
                          const rtx::LanguageState& language) {
    fillRect(hdc, client, kClrBg);

    const int dpi = rtx::sys::getDpiForWindow(rtx::sys::windowFromDC(hdc));
    RECT topbar{client.left, client.top, client.right, client.top + MulDiv(52, dpi, 96)};
    fillRect(hdc, topbar, kClrPanel);

    const int markH = MulDiv(28, dpi, 96);
    const int markY = topbar.top + (topbar.bottom - topbar.top - markH) / 2;
    drawBrandMark(hdc, topbar.left + MulDiv(12, dpi, 96), markY, MulDiv(56, dpi, 96), markH);

    const int titleX = topbar.left + MulDiv(80, dpi, 96);
    HFONT old = (font != nullptr) ? (HFONT)rtx::sys::selectObject(hdc, font) : nullptr;
    rtx::sys::setBkMode(hdc, TRANSPARENT);
    rtx::sys::setTextColor(hdc, kClrText);
    rtx::sys::textOutW(hdc, titleX, topbar.top + MulDiv(6, dpi, 96), L"CineRTX", 7);
    RECT subRc{titleX, topbar.top + MulDiv(26, dpi, 96), topbar.right, topbar.bottom};
    rtx::sys::setTextColor(hdc, kClrTextDim);
    rtx::sys::drawTextW(hdc, chromeText(language, ChromeText::Subtitle), -1, &subRc,
                        DT_LEFT | DT_SINGLELINE);
    if (old != nullptr) {
        rtx::sys::selectObject(hdc, old);
    }
    RECT baseline{client.left, topbar.bottom, client.right, topbar.bottom + 2};
    fillRect(hdc, baseline, kClrNvGreenDim);
    (void)mode;

    RECT body{client.left, baseline.bottom, client.right, client.bottom};
    if (body.bottom > body.top) {
        RECT rightPanel{body.right - MulDiv(380, dpi, 96), body.top, body.right, body.bottom};
        fillRect(hdc, rightPanel, kClrPanel);
        RECT seam{rightPanel.left - 1, body.top, rightPanel.left, body.bottom};
        fillRect(hdc, seam, kClrLine);
    }
}
void paintOwnerDrawButton(const DRAWITEMSTRUCT& dis, const wchar_t* caption, ButtonSkin skin,
                          HFONT font) {
    const RECT rc = dis.rcItem;
    const bool active = (dis.itemState & ODS_SELECTED) != 0;
    switch (skin) {
        case ButtonSkin::Tab:
        case ButtonSkin::TabActive: {
            const bool isActive = (skin == ButtonSkin::TabActive) || active;
            fillRect(dis.hDC, rc, isActive ? kClrPanel2 : kClrPanel);
            const int dpi = rtx::sys::getDpiForWindow(dis.hwndItem);
            RECT text{rc.left, rc.top, rc.right, rc.bottom - MulDiv(3, dpi, 96)};
            drawTextDim(dis.hDC, text, caption, isActive ? kClrNvGreen : kClrTextDim, font,
                        DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            if (isActive) {
                RECT underline{rc.left + MulDiv(8, dpi, 96), rc.bottom - MulDiv(3, dpi, 96),
                               rc.right - MulDiv(8, dpi, 96), rc.bottom};
                fillRect(dis.hDC, underline, kClrNvGreen);
            }
            frameRect(dis.hDC, rc, kClrLine);
            break;
        }
        case ButtonSkin::GreenSolid: {
            fillRect(dis.hDC, rc, active ? kClrNvGreenHover : kClrNvGreen);
            drawTextDim(dis.hDC, rc, caption, kClrOnAccent, font,
                        DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            break;
        }
        case ButtonSkin::Subtle: {
            fillRect(dis.hDC, rc, active ? kClrCtrl : kClrPanel2);
            drawTextDim(dis.hDC, rc, caption, kClrText, font,
                        DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            frameRect(dis.hDC, rc, kClrLineStrong);
            break;
        }
        case ButtonSkin::PresetBar: {
            fillRect(dis.hDC, rc, active ? kClrCtrl : kClrPanel2);
            const int dpi = rtx::sys::getDpiForWindow(dis.hwndItem);
            RECT bar{rc.left, rc.top, rc.left + MulDiv(3, dpi, 96), rc.bottom};
            fillRect(dis.hDC, bar, active ? kClrNvGreenHover : kClrNvGreen);
            RECT text{rc.left + MulDiv(10, dpi, 96), rc.top, rc.right, rc.bottom};
            drawTextDim(dis.hDC, text, caption, active ? kClrNvGreen : kClrText, font,
                        DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            frameRect(dis.hDC, rc, kClrLine);
            break;
        }
    }
}
void paintTimelineCanvas(HWND hwnd, const RECT& client, const rtx::NleProject& project, HFONT font) {
    const WorkstationApp& app = requireApp(hwnd);
    HDC window_dc = rtx::sys::getDC(hwnd);
    HDC mem = rtx::sys::createCompatibleDC(window_dc);
    HBITMAP dib = rtx::sys::createCompatibleBitmap(window_dc, client.right - client.left,
                                         client.bottom - client.top);
    HBITMAP old_bmp = (HBITMAP)rtx::sys::selectObject(mem, dib);
    const int dpi = rtx::sys::getDpiForWindow(hwnd);

    fillRect(mem, client, kClrPanel);

    RECT ruler{client.left, client.top, client.right, client.top + timelineRulerHeight(dpi)};
    fillRect(mem, ruler, kClrPanel2);
    RECT trackHeader{client.left, client.top, client.left + MulDiv(56, dpi, 96), client.bottom};
    fillRect(mem, trackHeader, kClrPanel2);

    const int lanes_top = ruler.bottom;
    for (int track = 0; track < kTrackCount; ++track) {
        RECT lane = laneRect(client, track, dpi);
        if (lane.top > client.bottom) {
            break;
        }
        fillRect(mem, lane, (track % 2 == 0) ? kClrPanel : kClrPanel2);
        RECT seam{client.left, lane.bottom - 1, client.right, lane.bottom};
        fillRect(mem, seam, kClrLine);
        RECT label{trackHeader.left, lane.top, trackHeader.right, lane.bottom};
        drawTextDim(mem, label, kTrackLabels[track],
                    track == 1 ? kClrNvGreen : kClrTextDim, font,
                    DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }

    if (project.mark_in_flicks >= 0 && project.mark_out_flicks > project.mark_in_flicks) {
        const int x0 = timelineFlicksToX(app, client, project, project.mark_in_flicks, dpi);
        const int x1 = timelineFlicksToX(app, client, project, project.mark_out_flicks, dpi);
        RECT io{x0, lanes_top, x1, client.bottom};
        fillRect(mem, io, kClrNvGreenDim);
    }
    for (const rtx::TimelineClip& clip : project.clips) {
        const auto& [cid, caid, cname, clane, cstart, cinf, coutf, cgain] = clip;
        (void)caid;(void)cinf;(void)coutf;(void)cgain;
        if (clane < 0 || clane >= kTrackCount) continue;
        RECT lane = laneRect(client, clane, dpi);
        const int x0 = timelineFlicksToX(app, client, project, cstart, dpi);
        const int x1 = timelineFlicksToX(app, client, project, cstart + rtx::nleClipDuration(clip), dpi);
        RECT clip_rc{x0, lane.top + MulDiv(6, dpi, 96), std::max(x1, x0 + 2),
                     lane.bottom - MulDiv(6, dpi, 96)};
        const bool selected = (cid == project.selected_clip_id);
        fillRect(mem, clip_rc, selected ? kClrNvGreenDim : kClrCtrl);
        frameRect(mem, clip_rc, selected ? kClrNvGreen : kClrLineStrong);
        RECT text{clip_rc.left + MulDiv(6, dpi, 96), clip_rc.top, clip_rc.right, clip_rc.bottom};
        const std::wstring wname = utf8ToWide(cname);
        // Phase 14 (P-6): component text draws through the on-demand D2D/DWrite layer.
        const std::uint32_t text_rgb =
            ((kClrText & 0xFFu) << 16) | (kClrText & 0xFF00u) | ((kClrText >> 16) & 0xFFu);
        if (!rtx::ui::drawText(mem, text.left, text.top, text.right, text.bottom, wname,
                              static_cast<std::uint32_t>(dpi), text_rgb)) {
            rtx::logError(requireApp(hwnd).logger, "ui: Direct2D text layer unavailable; timeline clip name not drawn");
        }
    }
    const int64_t span = effectiveTimelineSpan(app, project);
    const int64_t tick_step = std::chrono::duration_cast<rtx::Flicks>(std::chrono::seconds(5)).count();
    if (span > 0 && tick_step > 0) {
        for (int64_t t = 0; t <= span; t += tick_step) {
            const int x = timelineFlicksToX(app, client, project, t, dpi);
            RECT tick{x, ruler.bottom - MulDiv(6, dpi, 96), x + 1, ruler.bottom};
            fillRect(mem, tick, kClrLineStrong);
        }
    }
    const int phx = timelineFlicksToX(app, client, project, project.playhead_flicks, dpi);
    RECT playhead{phx - 1, client.top, phx + 1, client.bottom};
    fillRect(mem, playhead, kClrNvGreen);

    rtx::UniqueBitmap dib_owner{dib};
    rtx::sys::bitBlt(window_dc, client.left, client.top, client.right - client.left,
           client.bottom - client.top, mem, 0, 0, SRCCOPY);
    rtx::sys::selectObject(mem, old_bmp);
    dib_owner.reset();
    rtx::sys::deleteDC(mem);
    rtx::sys::releaseDC(hwnd, window_dc);
}
bool registerTimelineCanvasWindowClass(HINSTANCE instance) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = timelineCanvasProc;
    wc.hInstance = instance;
    wc.hCursor = rtx::sys::loadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kTimelineCanvasClass;
    if (rtx::sys::registerClassExW(&wc) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }
    return true;
}
bool registerPipelineCanvasWindowClass(HINSTANCE instance) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = pipelineCanvasProc;
    wc.hInstance = instance;
    wc.hCursor = rtx::sys::loadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kPipelineCanvasClass;
    if (rtx::sys::registerClassExW(&wc) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }
    return true;
}
void paintPipelineCards(HWND hwnd, const RECT& client, const WorkstationApp& app, HFONT font) {
    HDC hdc = rtx::sys::getDC(hwnd);
    if (hdc == nullptr) return;
    fillRect(hdc, client, kClrPanel);
    const int dpi = rtx::sys::getDpiForWindow(hwnd);
    const int inset = MulDiv(8, dpi, 96);
    RECT titleRc{client.left + inset, client.top, client.right, client.top + MulDiv(20, dpi, 96)};
    drawTextView(hdc, titleRc, rtx::trWView(app.language, rtx::StrId::ParamPipelineOrder),
                 kClrTextDim, font,
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    const bool dragging = app.pipelineDragIndex >= 0;
    const auto track = dragging ? app.pipelineDragOrder : pipelineTrackStages(app.profile);
    const auto nodes = pipelineCardNodes(app.language, track);
    const rtx::PipelinePlan plan = rtx::evaluatePipelinePlan(
        rtx::profileToHwOptions(app.profile), 0, 0, app.profile.target_width,
        app.profile.target_height);
    const auto& stages = std::get<0>(plan);
    const std::size_t stage_count = std::get<1>(plan);
    const std::wstring vram =
        std::format(L"{} MiB", std::get<2>(plan) / (1024ull * 1024ull));
    const std::wstring geometry = app.profile.target_width > 0
        ? std::format(L"{}x{}", app.profile.target_width, app.profile.target_height)
        : std::wstring(L"native");
    const int fps_index = fpsModeIndexFromString(app.profile.fps_mode);
    const std::wstring fps = (fps_index == 0) ? std::wstring(L"src fps")
        : (fps_index == 2 || fps_index == 4) ? std::wstring(L"120 fps")
                                            : std::wstring(L"60 fps");

    for (int i = 0; i < static_cast<int>(nodes.size()); ++i) {
        if (nodes[i].kind != rtx::ui::UiNodeKind::PipelineCard) continue;
        const RECT card = pipelineCardRect(client, i, dpi);
        const bool hot = dragging && i == app.pipelineDragIndex;
        fillRect(hdc, card, hot ? kClrCtrl : kClrPanel2);
        frameRect(hdc, card, nodes[i].draggable ? kClrNvGreenDim : kClrLine);
        const bool in_plan = std::find(stages.begin(), stages.begin() + stage_count, track[i]) !=
                             stages.begin() + stage_count;
        const COLORREF title_color = in_plan ? kClrText : kClrTextDim;
        RECT titleCard{card.left + MulDiv(3, dpi, 96), card.top + MulDiv(4, dpi, 96),
                       card.right - MulDiv(3, dpi, 96), card.top + MulDiv(24, dpi, 96)};
        drawTextView(hdc, titleCard, nodes[i].text, title_color, font,
                     DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        std::wstring_view detail{};
        switch (track[i]) {
            case rtx::PipelineStage::Vsr: detail = geometry; break;
            case rtx::PipelineStage::Fruc: detail = fps; break;
            case rtx::PipelineStage::TrueHdr: detail = L"HDR10"; break;
            case rtx::PipelineStage::Lut3D: detail = L"3D LUT"; break;
            case rtx::PipelineStage::Decode:
            case rtx::PipelineStage::Encode: break;
        }
        RECT detailRc{titleCard.left, titleCard.bottom, titleCard.right,
                      titleCard.bottom + MulDiv(16, dpi, 96)};
        drawTextView(hdc, detailRc, detail, kClrTextDim, font,
                     DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        RECT vramRc{titleCard.left, detailRc.bottom, titleCard.right,
                    detailRc.bottom + MulDiv(16, dpi, 96)};
        drawTextView(hdc, vramRc, vram, kClrTextDim, font,
                     DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }
    rtx::sys::releaseDC(hwnd, hdc);
}
const rtx::TranscodeProfile& guiProfile(const WorkstationApp& app) noexcept {
    return app.profile;
}
rtx::TranscodeProfile& guiProfile(WorkstationApp& app) noexcept {
    return app.profile;
}
void setGuiTranscoding(WorkstationApp& app, bool busy) noexcept {
    app.transcoding.store(busy, std::memory_order_release);
}
bool guiIsTranscoding(const WorkstationApp& app) noexcept {
    return app.transcoding.load(std::memory_order_acquire);
}
void setActiveWorkspace(WorkstationApp& app, WorkspaceMode mode) noexcept {
    app.workspace = mode;
}

void runHardwareProbe(HWND hwnd) {
    const rtx::cli::ShimProbeResult probe = rtx::cli::probeShim();
    const auto& [loaded, path, err_str, abi_ver, result, diag] = probe;
    (void)path; (void)err_str; (void)abi_ver; (void)diag;
    const std::string human = rtx::cli::formatProbeHuman(requireApp(hwnd).language, probe);
    const std::wstring title = rtx::trW(requireApp(hwnd).language, rtx::StrId::GuiProbeDialogTitle);
    const std::wstring message = utf8ToWide(human);
    rtx::logInfo(requireApp(hwnd).logger, "hardware probe: result=" + std::to_string(result) + " loaded=" +
                 std::string(loaded ? "true" : "false"));
    rtx::sys::messageBoxW(hwnd, message.c_str(), title.c_str(), MB_ICONINFORMATION);
}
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
void refreshUiLanguage(HWND hwnd) {
    using rtx::StrId;
    const rtx::LanguageState& language = requireApp(hwnd).language;
    rtx::sys::setWindowTextW(hwnd, rtx::trW(language, StrId::AppTitle));
    static constexpr std::pair<int, StrId> kLabels[] = {
        {IDC_LBL_INPUT, StrId::ParamInput},         {IDC_LBL_OUTPUT, StrId::ParamOutput},
        {IDC_LBL_CODEC, StrId::ParamCodec},         {IDC_LBL_PRESET, StrId::ParamPreset},
        {IDC_LBL_RC, StrId::ParamRateControl},      {IDC_LBL_BITRATE, StrId::ParamBitrate},
        {IDC_LBL_QP, StrId::ParamCq},               {IDC_LBL_RES, StrId::ParamResolution},
        {IDC_LBL_GEOM, StrId::ParamAspect},         {IDC_CHK_VSR, StrId::ParamVsr},
        {IDC_LBL_VSR_QUAL, StrId::ParamVsrQuality}, {IDC_LBL_PEAK_NITS, StrId::ParamPeakNits},
        {IDC_LBL_FPS, StrId::WuiParamFps},          {IDC_LBL_RIFE, StrId::WuiParamRifeEngine},
        {IDC_LBL_GPU, StrId::WuiParamGpu},          {IDC_LBL_FRAMES, StrId::WuiParamFrames},
        {IDC_CHK_AUDIO, StrId::ParamAudioCopy},     {IDC_CHK_HDR10PLUS, StrId::WuiParamHdr10plus},
        {IDC_LBL_LUT, StrId::WuiParamLut},          {IDC_BTN_BROWSE_IN, StrId::BtnBrowse},
        {IDC_BTN_BROWSE_OUT, StrId::BtnBrowse},     {IDC_BTN_BROWSE_LUT, StrId::BtnBrowse},
        {IDC_BTN_BROWSE_RIFE, StrId::BtnBrowse},
        {IDC_LBL_P_VSR, StrId::PlayerVsrScale},     {IDC_LBL_P_VSR_Q, StrId::ParamVsrQuality},
        {IDC_LBL_P_TRUEHDR, StrId::ParamTrueHdr},   {IDC_LBL_P_INTERP, StrId::PlayerInterp},
        {IDC_LBL_P_FACTOR, StrId::PlayerInterpFactor}, {IDC_LBL_P_PEAK, StrId::ParamPeakNits},
        {IDC_LBL_P_TARGET, StrId::WuiParamFps},
    };
    for (const auto& [id, str_id] : kLabels) {
        rtx::sys::setDlgItemTextW(hwnd, id, rtx::trW(language, str_id));
    }
    const StrId status_id = guiIsTranscoding(requireApp(hwnd)) ? StrId::StatusWorking : StrId::StatusReady;
    rtx::sys::setDlgItemTextW(hwnd, IDC_LBL_STATUS, rtx::trW(language, status_id));
    rtx::sys::setDlgItemTextW(hwnd, IDC_LBL_TELEMETRY,
                    (std::wstring(rtx::trW(language, StrId::LangToggleHint)) + L"  |  " +
                     chromeText(language, ChromeText::FullscreenHint))
                        .c_str());
    populateComboBoxes(hwnd);
    auto invalidateIds = [hwnd](const int* ids, size_t n) {
        for (size_t i = 0; i < n; ++i) rtx::sys::invalidateRect(rtx::sys::getDlgItem(hwnd, ids[i]), nullptr, FALSE);
    };
    static constexpr int kTopIds[] = {
        IDC_TAB_WS_ENCODER, IDC_TAB_WS_PLAYER, IDC_TAB_WS_NLE, IDC_BTN_PROBE, IDC_BTN_LANG};
    invalidateIds(kTopIds, std::size(kTopIds));
    invalidateIds(kEncoderIds, std::size(kEncoderIds));
    invalidateIds(kPlayerIds, std::size(kPlayerIds));
    invalidateIds(kPlayerGearIds, std::size(kPlayerGearIds));
    invalidateIds(kNleIds, std::size(kNleIds));
    updateNleTimecode(hwnd);
    rtx::logInfo(requireApp(hwnd).logger, std::string("ui language -> ") + rtx::languageTag(rtx::currentLanguage(language)));
    rtx::sys::invalidateRect(hwnd, nullptr, TRUE);
}
rtx::TranscodeProfile collectProfileFromUi(HWND hwnd) {
    rtx::TranscodeProfile profile = guiProfile(requireApp(hwnd));
    wchar_t buf[MAX_PATH] = {};
    auto text = [&](int id) {
        rtx::sys::getDlgItemTextW(hwnd, id, buf, MAX_PATH);
        return std::wstring(buf);
    };
    auto sel = [&](int id) { return static_cast<int>(rtx::sys::sendMessageW(rtx::sys::getDlgItem(hwnd, id), CB_GETCURSEL, 0, 0)); };
    auto checked = [&](int id) { return static_cast<int>(rtx::sys::sendMessageW(rtx::sys::getDlgItem(hwnd, id), BM_GETCHECK, 0, 0)) == BST_CHECKED; };

    profile.input = wideToUtf8(text(IDC_EDT_INPUT));
    profile.output = wideToUtf8(text(IDC_EDT_OUTPUT));

    constexpr const char* kCodecs[] = {"av1", "hevc"};
    const int codecIdx = std::clamp(sel(IDC_CMB_CODEC), 0, 1);
    profile.codec = kCodecs[codecIdx];

    profile.preset = std::clamp(sel(IDC_CMB_PRESET), 0, 6) + 1;

    constexpr const char* kRcModes[] = {"cq", "vbr", "cbr", "qp"};
    const int rcIdx = std::clamp(sel(IDC_CMB_RC), 0, 3);
    profile.rate_control = kRcModes[rcIdx];

    profile.bitrate_kbps = _wtoi(text(IDC_EDT_BITRATE).c_str());
    profile.qp = _wtoi(text(IDC_EDT_QP).c_str());
    profile.resolution = (sel(IDC_CMB_RES) == 1) ? "2k"
                         : (sel(IDC_CMB_RES) == 2) ? "fhd"
                         : (sel(IDC_CMB_RES) == 3) ? "native" : "4k";
    profile.geometry = std::string(rtx::geometryTargetModeName(
        sel(IDC_CMB_GEOM) == 1 ? rtx::GeometryTargetMode::Pillarbox
                               : rtx::GeometryTargetMode::AutoDirect));
    profile.vsr_enabled = checked(IDC_CHK_VSR);
    profile.vsr_quality = std::clamp(sel(IDC_CMB_VSR_QUAL), 0, 3) + 1;
    profile.peak_nits = _wtoi(text(IDC_EDT_PEAK_NITS).c_str());
    profile.fps_mode = std::string(fpsModeStringFromIndex(sel(IDC_CMB_FPS)));
    profile.rife_engine = wideToUtf8(text(IDC_EDT_RIFE_ENGINE));
    profile.copy_audio = checked(IDC_CHK_AUDIO);
    profile.hdr10plus = checked(IDC_CHK_HDR10PLUS);
    profile.lut = wideToUtf8(text(IDC_EDT_LUT));
    profile.gpu = _wtoi(text(IDC_EDT_GPU).c_str());
    profile.frames = _wtoi(text(IDC_EDT_FRAMES).c_str());
    return profile;
}
void applyProfileToUi(HWND hwnd, const rtx::TranscodeProfile& profile) {
    auto setEdit = [&](int id, const std::wstring& value) {
        rtx::sys::setDlgItemTextW(hwnd, id, value.c_str());
    };
    auto setSel = [&](int id, int index) {
        static_cast<int>(rtx::sys::sendMessageW(rtx::sys::getDlgItem(hwnd, id), CB_SETCURSEL, static_cast<WPARAM>(index), 0));
    };
    setEdit(IDC_EDT_INPUT, utf8ToWide(profile.input));
    setEdit(IDC_EDT_OUTPUT, utf8ToWide(profile.output));

    int codecSel = 0;
    if (profile.codec == "hevc") codecSel = 1;
    setSel(IDC_CMB_CODEC, codecSel);

    setSel(IDC_CMB_PRESET, std::clamp(profile.preset - 1, 0, 6));

    int rcSel = 0; // default "cq"
    if (profile.rate_control == "vbr") rcSel = 1;
    else if (profile.rate_control == "cbr") rcSel = 2;
    else if (profile.rate_control == "qp") rcSel = 3;
    setSel(IDC_CMB_RC, rcSel);

    setEdit(IDC_EDT_BITRATE, std::to_wstring(profile.bitrate_kbps));
    setEdit(IDC_EDT_QP, std::to_wstring(profile.qp));
    setSel(IDC_CMB_RES, profile.resolution == "2k" ? 1
                        : profile.resolution == "fhd" ? 2
                        : profile.resolution == "native" ? 3 : 0);
    const auto geometry_mode =
        rtx::geometryTargetModeFromName(profile.geometry).value_or(rtx::GeometryTargetMode::AutoDirect);
    setSel(IDC_CMB_GEOM, geometry_mode == rtx::GeometryTargetMode::Pillarbox ? 1 : 0);
    static_cast<void>(rtx::sys::sendMessageW(rtx::sys::getDlgItem(hwnd, IDC_CHK_VSR), BM_SETCHECK, static_cast<WPARAM>(profile.vsr_enabled ? BST_CHECKED : BST_UNCHECKED), 0));
    setSel(IDC_CMB_VSR_QUAL, std::clamp(profile.vsr_quality - 1, 0, 3));
    setEdit(IDC_EDT_PEAK_NITS, std::to_wstring(profile.peak_nits));
    const int targetFpsIdx = fpsModeIndexFromString(profile.fps_mode);
    setSel(IDC_CMB_FPS, targetFpsIdx);
    const int verifiedFpsIdx = static_cast<int>(rtx::sys::sendMessageW(rtx::sys::getDlgItem(hwnd, IDC_CMB_FPS), CB_GETCURSEL, 0, 0));
    if (verifiedFpsIdx >= 0) {
        guiProfile(requireApp(hwnd)).fps_mode = std::string(fpsModeStringFromIndex(verifiedFpsIdx));
    }
    setEdit(IDC_EDT_RIFE_ENGINE, utf8ToWide(profile.rife_engine));
    static_cast<void>(rtx::sys::sendMessageW(rtx::sys::getDlgItem(hwnd, IDC_CHK_AUDIO), BM_SETCHECK, static_cast<WPARAM>(profile.copy_audio ? BST_CHECKED : BST_UNCHECKED), 0));
    static_cast<void>(rtx::sys::sendMessageW(rtx::sys::getDlgItem(hwnd, IDC_CHK_HDR10PLUS), BM_SETCHECK, static_cast<WPARAM>(profile.hdr10plus ? BST_CHECKED : BST_UNCHECKED), 0));
    setEdit(IDC_EDT_LUT, utf8ToWide(profile.lut));
    setEdit(IDC_EDT_GPU, std::to_wstring(profile.gpu));
    setEdit(IDC_EDT_FRAMES, std::to_wstring(profile.frames));
    // The pipeline card canvas mirrors the profile, so an external profile change must repaint it.
    rtx::sys::invalidateRect(rtx::sys::getDlgItem(hwnd, IDC_PIPELINE_CANVAS), nullptr, FALSE);
}
void autoFillOutputPath(HWND hwnd) {
    wchar_t inPath[MAX_PATH] = {};
    rtx::sys::getDlgItemTextW(hwnd, IDC_EDT_INPUT, inPath, MAX_PATH);
    if (inPath[0] == L'\0') return;
    wchar_t outPath[MAX_PATH] = {};
    rtx::sys::getDlgItemTextW(hwnd, IDC_EDT_OUTPUT, outPath, MAX_PATH);
    rtx::TranscodeProfile& profile = guiProfile(requireApp(hwnd));
    profile.input = wideToUtf8(inPath);
    profile.output = wideToUtf8(outPath);
    profile.output = rtx::deriveOutputPath(profile.input, profile.codec, profile.output,
                                           profile.auto_output);
    rtx::sys::setDlgItemTextW(hwnd, IDC_EDT_OUTPUT, utf8ToWide(profile.output).c_str());
}
void syncPlayerGearCombos(HWND hwnd);

void populateComboBoxes(HWND hwnd) {
    constexpr UINT kCbSetMinVisible = 0x1701u;  // CB_SETMINVISIBLE (Win32 standard ABI)
    auto refillText = [&](int id, const std::vector<const wchar_t*>& labels, int defaultSel) {
        HWND h = rtx::sys::getDlgItem(hwnd, id);
        int sel = static_cast<int>(rtx::sys::sendMessageW(h, CB_GETCURSEL, 0, 0));
        if (sel < 0) sel = defaultSel;
        static_cast<void>(rtx::sys::sendMessageW(h, CB_RESETCONTENT, 0, 0));
        for (const wchar_t* label : labels) {
            static_cast<int>(rtx::sys::sendMessageW(h, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label)));
        }
        rtx::sys::sendMessageW(h, kCbSetMinVisible, 10, 0);
        static_cast<int>(rtx::sys::sendMessageW(h, CB_SETCURSEL, static_cast<WPARAM>(sel), 0));
    };
    auto refill = [&](int id, std::initializer_list<rtx::StrId> options, int defaultSel) {
        std::vector<const wchar_t*> labels;
        for (rtx::StrId option : options) labels.push_back(rtx::trW(requireApp(hwnd).language, option));
        refillText(id, labels, defaultSel);
    };
    refill(IDC_CMB_CODEC,
           {rtx::StrId::OptCodecAv1, rtx::StrId::OptCodecHevc}, 0);
    refill(IDC_CMB_PRESET,
           {rtx::StrId::OptPresetP1, rtx::StrId::OptPresetP2, rtx::StrId::OptPresetP3,
            rtx::StrId::OptPresetP4, rtx::StrId::OptPresetP5, rtx::StrId::OptPresetP6,
            rtx::StrId::OptPresetP7}, 4);
    refill(IDC_CMB_RC,
           {rtx::StrId::OptRcCq, rtx::StrId::OptRcVbr, rtx::StrId::OptRcCbr,
            rtx::StrId::OptRcQp}, 0);
    refill(IDC_CMB_RES,
           {rtx::StrId::OptRes4k, rtx::StrId::OptRes2k, rtx::StrId::OptResFhd,
            rtx::StrId::OptResNative}, 0);
    refill(IDC_CMB_GEOM, {rtx::StrId::OptGeomAuto, rtx::StrId::OptGeomPillar}, 0);
    refill(IDC_CMB_VSR_QUAL,
           {rtx::StrId::OptVsrQ1, rtx::StrId::OptVsrQ2, rtx::StrId::OptVsrQ3,
            rtx::StrId::OptVsrQ4}, 3);
    refillText(IDC_CMB_P_VSR,
               {rtx::trW(requireApp(hwnd).language, rtx::StrId::PlayerOptOff), L"1.5x", L"2x",
                L"3x", L"4x"}, 0);
    refill(IDC_CMB_P_VSR_Q,
           {rtx::StrId::OptVsrQ1, rtx::StrId::OptVsrQ2, rtx::StrId::OptVsrQ3,
            rtx::StrId::OptVsrQ4}, 3);
    refill(IDC_CMB_P_TRUEHDR, {rtx::StrId::PlayerOptOff, rtx::StrId::PlayerOptOn},
           rtx::PlayerEnhancement{}.truehdr ? 1 : 0);
    refill(IDC_CMB_P_INTERP,
           {rtx::StrId::PlayerOptOff, rtx::StrId::PlayerOptNvofa, rtx::StrId::PlayerOptRife}, 0);
    refillText(IDC_CMB_P_FACTOR, {L"2", L"3", L"4"}, 0);
    refillText(IDC_CMB_P_TARGET, {L"N/A", L"24", L"30", L"60", L"120"}, 3);
    syncPlayerGearCombos(hwnd);
    const int fpsDefault = fpsModeIndexFromString(guiProfile(requireApp(hwnd)).fps_mode);
    refill(IDC_CMB_FPS,
           {rtx::StrId::OptFpsOriginal, rtx::StrId::OptFps60Nvofa, rtx::StrId::OptFps120Nvofa,
            rtx::StrId::OptFps60Rife, rtx::StrId::OptFps120Rife}, fpsDefault);
    const int verifiedFps = static_cast<int>(rtx::sys::sendMessageW(rtx::sys::getDlgItem(hwnd, IDC_CMB_FPS), CB_GETCURSEL, 0, 0));
    if (verifiedFps >= 0) {
        guiProfile(requireApp(hwnd)).fps_mode = std::string(fpsModeStringFromIndex(verifiedFps));
    }
}
void syncControlStates(HWND hwnd) {
    const int rcSel = static_cast<int>(rtx::sys::sendMessageW(rtx::sys::getDlgItem(hwnd, IDC_CMB_RC), CB_GETCURSEL, 0, 0));
    const bool usesQualityTarget = (rcSel == 0 || rcSel == 3);
    const bool usesBitrateTarget = (rcSel == 1 || rcSel == 2);
    rtx::sys::enableWindow(rtx::sys::getDlgItem(hwnd, IDC_EDT_BITRATE), usesBitrateTarget && !guiIsTranscoding(requireApp(hwnd)));
    rtx::sys::enableWindow(rtx::sys::getDlgItem(hwnd, IDC_EDT_QP), usesQualityTarget && !guiIsTranscoding(requireApp(hwnd)));

    const int fpsSel = static_cast<int>(rtx::sys::sendMessageW(rtx::sys::getDlgItem(hwnd, IDC_CMB_FPS), CB_GETCURSEL, 0, 0));
    const bool rifeMode = (fpsSel == 3 || fpsSel == 4);
    rtx::sys::enableWindow(rtx::sys::getDlgItem(hwnd, IDC_EDT_RIFE_ENGINE), rifeMode && !guiIsTranscoding(requireApp(hwnd)));
    rtx::sys::enableWindow(rtx::sys::getDlgItem(hwnd, IDC_BTN_BROWSE_RIFE), rifeMode && !guiIsTranscoding(requireApp(hwnd)));

    const bool vsrChecked = (static_cast<int>(rtx::sys::sendMessageW(rtx::sys::getDlgItem(hwnd, IDC_CHK_VSR), BM_GETCHECK, 0, 0)) == BST_CHECKED);
    rtx::sys::enableWindow(rtx::sys::getDlgItem(hwnd, IDC_CMB_VSR_QUAL), vsrChecked && !guiIsTranscoding(requireApp(hwnd)));

    rtx::sys::enableWindow(rtx::sys::getDlgItem(hwnd, IDC_EDT_PEAK_NITS), !guiIsTranscoding(requireApp(hwnd)));
    rtx::sys::enableWindow(rtx::sys::getDlgItem(hwnd, IDC_CHK_HDR10PLUS), !guiIsTranscoding(requireApp(hwnd)));
    rtx::sys::enableWindow(rtx::sys::getDlgItem(hwnd, IDC_EDT_LUT), !guiIsTranscoding(requireApp(hwnd)));
    rtx::sys::enableWindow(rtx::sys::getDlgItem(hwnd, IDC_BTN_BROWSE_LUT), !guiIsTranscoding(requireApp(hwnd)));
    rtx::sys::enableWindow(rtx::sys::getDlgItem(hwnd, IDC_CMB_FPS), !guiIsTranscoding(requireApp(hwnd)));
    rtx::sys::enableWindow(rtx::sys::getDlgItem(hwnd, IDC_BTN_START), !guiIsTranscoding(requireApp(hwnd)));
    rtx::sys::enableWindow(rtx::sys::getDlgItem(hwnd, IDC_BTN_STOP), guiIsTranscoding(requireApp(hwnd)));
}
void applyGoldenPresetById(HWND hwnd, const std::string& preset_id) {
    WorkstationApp& app = requireApp(hwnd);
    if (!applyGoldenPreset(preset_id, guiProfile(app))) {
        return;
    }
    applyProfileToUi(hwnd, guiProfile(app));
    syncControlStates(hwnd);
    const rtx::TranscodeProfile& profile = guiProfile(app);
    rtx::logInfo(requireApp(hwnd).logger, "golden preset applied: " + preset_id + " (codec=" + profile.codec +
                 " preset=" + std::to_string(profile.preset) + " res=" + profile.resolution +
                 " fps=" + profile.fps_mode + ")");
}
bool paintCommandButton(const DRAWITEMSTRUCT* dis, HFONT font) {
    using rtx::trW;
    const WorkstationApp& app = requireApp(dis->hwndItem);
    const int id = static_cast<int>(dis->CtlID);
    const wchar_t* caption = nullptr;
    ButtonSkin skin = ButtonSkin::Subtle;
    switch (id) {
        case IDC_TAB_WS_ENCODER: caption = chromeText(app.language, ChromeText::WsEncoder);
            skin = (app.workspace == WorkspaceMode::Encoder) ? ButtonSkin::TabActive : ButtonSkin::Tab; break;
        case IDC_TAB_WS_PLAYER: caption = chromeText(app.language, ChromeText::WsPlayer);
            skin = (app.workspace == WorkspaceMode::Player) ? ButtonSkin::TabActive : ButtonSkin::Tab; break;
        case IDC_TAB_WS_NLE: caption = chromeText(app.language, ChromeText::WsNle);
            skin = (app.workspace == WorkspaceMode::Nle) ? ButtonSkin::TabActive : ButtonSkin::Tab; break;
        case IDC_BTN_START: caption = trW(app.language, rtx::StrId::ButtonStart); skin = ButtonSkin::GreenSolid; break;
        case IDC_BTN_STOP: caption = trW(app.language, rtx::StrId::ButtonStop); break;
        case IDC_BTN_PROBE: caption = chromeText(app.language, ChromeText::Probe); break;
        case IDC_BTN_LANG: caption = chromeText(app.language, ChromeText::LangButton); break;
        case IDC_BTN_BROWSE_IN:
        case IDC_BTN_BROWSE_OUT:
        case IDC_BTN_BROWSE_LUT:
        case IDC_BTN_BROWSE_RIFE: caption = trW(app.language, rtx::StrId::BtnBrowse); break;
        case IDC_BTN_PRESET_MASTER: caption = chromeText(app.language, ChromeText::PresetMaster); skin = ButtonSkin::PresetBar; break;
        case IDC_BTN_PRESET_RIFE: caption = chromeText(app.language, ChromeText::PresetRife); skin = ButtonSkin::PresetBar; break;
        case IDC_BTN_PRESET_ESPORTS: caption = chromeText(app.language, ChromeText::PresetEsports); skin = ButtonSkin::PresetBar; break;
        case IDC_BTN_PRESET_COMPAT: caption = chromeText(app.language, ChromeText::PresetCompat); skin = ButtonSkin::PresetBar; break;
        case IDC_BTN_PRESET_NATIVE: caption = chromeText(app.language, ChromeText::PresetNative); skin = ButtonSkin::PresetBar; break;
        case IDC_BTN_QUEUE_ADD: caption = chromeText(app.language, ChromeText::QueueAdd); break;
        case IDC_BTN_QUEUE_REMOVE: caption = chromeText(app.language, ChromeText::QueueRemove); break;
        case IDC_BTN_QUEUE_CLEAR: caption = chromeText(app.language, ChromeText::QueueClear); break;
        case IDC_BTN_MARK_IN: caption = chromeText(app.language, ChromeText::MarkIn); break;
        case IDC_BTN_MARK_OUT: caption = chromeText(app.language, ChromeText::MarkOut); break;
        case IDC_BTN_RAZOR: caption = chromeText(app.language, ChromeText::Razor); break;
        case IDC_BTN_STEP_BACK: caption = chromeText(app.language, ChromeText::StepBack); break;
        case IDC_BTN_STEP_FWD: caption = chromeText(app.language, ChromeText::StepFwd); break;
        case IDC_BTN_PLAYER_PLAY: caption = playbackCaption(app); skin = ButtonSkin::GreenSolid; break;
        case IDC_BTN_NLE_EXPORT:
            caption = app.workspace == WorkspaceMode::Player
                      ? trW(app.language, rtx::StrId::PlayerOpenInEncoder)
                      : chromeText(app.language, ChromeText::SendEncoder);
            skin = ButtonSkin::GreenSolid;
            break;
        case IDC_BTN_PLAYER_FULLSCREEN: caption = L"⛶"; break;
        default: return false;
    }
    paintOwnerDrawButton(*dis, caption, skin, font);
    return true;
}
void createWorkstationControls(HWND hwnd, HFONT font) {
    auto createCtrl = [&](const wchar_t* cls, const wchar_t* txt, DWORD style, int id) -> HWND {
        HWND h = rtx::sys::createWindowExW(0, cls, txt, WS_CHILD | WS_VISIBLE | style, 0, 0, 0, 0,
                                 hwnd, (HMENU)(intptr_t)id, GetModuleHandleW(nullptr), nullptr);
        rtx::sys::sendMessageW(h, WM_SETFONT, (WPARAM)font, TRUE);
        rtx::sys::setWindowTheme(h, L"DarkMode_Explorer", nullptr);
        return h;
    };
    using CtrlSpec = std::tuple<const wchar_t*, int, const wchar_t*, DWORD>;
    constexpr DWORD kEditText = WS_BORDER | ES_AUTOHSCROLL;
    constexpr DWORD kEditNum = WS_BORDER | ES_NUMBER;
    constexpr DWORD kCombo = CBS_DROPDOWNLIST | WS_VSCROLL;
    static constexpr CtrlSpec kControls[] = {
        {L"STATIC", IDC_LBL_INPUT, L"", 0},                 {L"EDIT", IDC_EDT_INPUT, L"", kEditText},
        {L"BUTTON", IDC_BTN_BROWSE_IN, L"...", BS_OWNERDRAW},
        {L"STATIC", IDC_LBL_OUTPUT, L"", 0},                {L"EDIT", IDC_EDT_OUTPUT, L"", kEditText},
        {L"BUTTON", IDC_BTN_BROWSE_OUT, L"...", BS_OWNERDRAW},
        {L"STATIC", IDC_LBL_CODEC, L"", 0},                 {L"COMBOBOX", IDC_CMB_CODEC, L"", kCombo},
        {L"STATIC", IDC_LBL_PRESET, L"", 0},                {L"COMBOBOX", IDC_CMB_PRESET, L"", kCombo},
        {L"STATIC", IDC_LBL_RC, L"", 0},                    {L"COMBOBOX", IDC_CMB_RC, L"", kCombo},
        {L"STATIC", IDC_LBL_BITRATE, L"", 0},               {L"EDIT", IDC_EDT_BITRATE, L"0", kEditNum},
        {L"STATIC", IDC_LBL_QP, L"", 0},                    {L"EDIT", IDC_EDT_QP, L"22", kEditNum},
        {L"STATIC", IDC_LBL_RES, L"", 0},                   {L"COMBOBOX", IDC_CMB_RES, L"", kCombo},
        {L"STATIC", IDC_LBL_GEOM, L"", 0},                  {L"COMBOBOX", IDC_CMB_GEOM, L"", kCombo},
        {L"BUTTON", IDC_CHK_VSR, L"", BS_AUTOCHECKBOX},
        {L"STATIC", IDC_LBL_VSR_QUAL, L"", 0},              {L"COMBOBOX", IDC_CMB_VSR_QUAL, L"", kCombo},
        {L"STATIC", IDC_LBL_PEAK_NITS, L"", 0},             {L"EDIT", IDC_EDT_PEAK_NITS, L"1000", kEditNum},
        {L"STATIC", IDC_LBL_FPS, L"", 0},                   {L"COMBOBOX", IDC_CMB_FPS, L"", kCombo},
        {L"STATIC", IDC_LBL_RIFE, L"", 0},                  {L"EDIT", IDC_EDT_RIFE_ENGINE, L"", kEditText},
        {L"BUTTON", IDC_BTN_BROWSE_RIFE, L"...", BS_OWNERDRAW},
        {L"STATIC", IDC_LBL_GPU, L"", 0},                  {L"EDIT", IDC_EDT_GPU, L"0", kEditNum},
        {L"STATIC", IDC_LBL_FRAMES, L"", 0},                {L"EDIT", IDC_EDT_FRAMES, L"0", kEditNum},
        {L"BUTTON", IDC_CHK_AUDIO, L"", BS_AUTOCHECKBOX},
        {L"BUTTON", IDC_CHK_HDR10PLUS, L"", BS_AUTOCHECKBOX},
        {L"STATIC", IDC_LBL_LUT, L"", 0},                   {L"EDIT", IDC_EDT_LUT, L"", kEditText},
        {L"BUTTON", IDC_BTN_BROWSE_LUT, L"...", BS_OWNERDRAW},
        {L"BUTTON", IDC_BTN_START, L"", BS_OWNERDRAW},
        {L"BUTTON", IDC_BTN_STOP, L"", BS_OWNERDRAW},
        {L"STATIC", IDC_LBL_STATUS, L"", 0},                {L"STATIC", IDC_LBL_TELEMETRY, L"", 0},
        {L"LISTBOX", IDC_LST_QUEUE, L"", WS_BORDER | LBS_NOINTEGRALHEIGHT | WS_VSCROLL},
        {L"BUTTON", IDC_BTN_PRESET_MASTER, L"", BS_OWNERDRAW}, {L"BUTTON", IDC_BTN_PRESET_RIFE, L"", BS_OWNERDRAW},
        {L"BUTTON", IDC_BTN_PRESET_ESPORTS, L"", BS_OWNERDRAW}, {L"BUTTON", IDC_BTN_PRESET_COMPAT, L"", BS_OWNERDRAW},
        {L"BUTTON", IDC_BTN_PRESET_NATIVE, L"", BS_OWNERDRAW},
        {L"BUTTON", IDC_BTN_QUEUE_ADD, L"+", BS_OWNERDRAW}, {L"BUTTON", IDC_BTN_QUEUE_REMOVE, L"-", BS_OWNERDRAW},
        {L"BUTTON", IDC_BTN_QUEUE_CLEAR, L"x", BS_OWNERDRAW},
        {L"BUTTON", IDC_TAB_WS_ENCODER, L"", BS_OWNERDRAW}, {L"BUTTON", IDC_TAB_WS_PLAYER, L"", BS_OWNERDRAW},
        {L"BUTTON", IDC_TAB_WS_NLE, L"", BS_OWNERDRAW},     {L"BUTTON", IDC_BTN_PROBE, L"", BS_OWNERDRAW},
        {L"BUTTON", IDC_BTN_STEP_BACK, L"<<", BS_OWNERDRAW}, {L"BUTTON", IDC_BTN_STEP_FWD, L">>", BS_OWNERDRAW},
        {L"BUTTON", IDC_BTN_NLE_EXPORT, L"", BS_OWNERDRAW}, {L"STATIC", IDC_LBL_VSR_OSD, L"", 0},
        {L"BUTTON", IDC_BTN_PLAYER_FULLSCREEN, L"⛶", BS_OWNERDRAW}, {L"STATIC", IDC_LBL_PLAYER_TIME, L"", 0},
        {L"STATIC", IDC_LBL_P_TARGET, L"", 0},              {L"COMBOBOX", IDC_CMB_P_TARGET, L"", kCombo},
        {L"STATIC", IDC_LBL_P_VSR, L"", 0},                 {L"COMBOBOX", IDC_CMB_P_VSR, L"", kCombo},
        {L"STATIC", IDC_LBL_P_VSR_Q, L"", 0},               {L"COMBOBOX", IDC_CMB_P_VSR_Q, L"", kCombo},
        {L"STATIC", IDC_LBL_P_TRUEHDR, L"", 0},             {L"COMBOBOX", IDC_CMB_P_TRUEHDR, L"", kCombo},
        {L"STATIC", IDC_LBL_P_INTERP, L"", 0},              {L"COMBOBOX", IDC_CMB_P_INTERP, L"", kCombo},
        {L"STATIC", IDC_LBL_P_FACTOR, L"", 0},              {L"COMBOBOX", IDC_CMB_P_FACTOR, L"", kCombo},
        {L"STATIC", IDC_LBL_P_PEAK, L"", 0},                {L"EDIT", IDC_EDT_P_PEAK, L"1000", kEditNum},
        {L"LISTBOX", IDC_LST_BIN, L"", WS_BORDER | LBS_NOTIFY | WS_VSCROLL},
        {L"STATIC", IDC_LBL_TIMECODE, L"", 0},
        {L"BUTTON", IDC_BTN_MARK_IN, L"I", BS_OWNERDRAW},   {L"BUTTON", IDC_BTN_MARK_OUT, L"O", BS_OWNERDRAW},
        {L"BUTTON", IDC_BTN_RAZOR, L"C", BS_OWNERDRAW},
    };
    for (const auto& [cls, id, txt, style] : kControls) {
        (void)createCtrl(cls, txt, style, id);
    }
    (void)createCtrl(L"BUTTON", chromeText(requireApp(hwnd).language, ChromeText::LangButton),
                     BS_OWNERDRAW, IDC_BTN_LANG);
    (void)createCtrl(L"BUTTON", playbackCaption(requireApp(hwnd)), BS_OWNERDRAW, IDC_BTN_PLAYER_PLAY);
    static_cast<void>(rtx::sys::sendMessageW(rtx::sys::getDlgItem(hwnd, IDC_CHK_VSR), BM_SETCHECK, static_cast<WPARAM>(BST_CHECKED), 0));
    static_cast<void>(rtx::sys::sendMessageW(rtx::sys::getDlgItem(hwnd, IDC_CHK_AUDIO), BM_SETCHECK, static_cast<WPARAM>(BST_CHECKED), 0));
    rtx::sys::enableWindow(rtx::sys::getDlgItem(hwnd, IDC_BTN_STOP), FALSE);
    HWND hProgress = createCtrl(kProgressClassW, L"", 0, IDC_PROGRESS);
    rtx::sys::sendMessageW(hProgress, kPbmSetRange32, 0, 1000);
    HWND hScrub = createCtrl(kTrackbarClassW, L"", kTbsHorz, IDC_TRK_SCRUB);
    rtx::sys::sendMessageW(hScrub, kTbmSetRange, TRUE, MAKELPARAM(0, 30000));
    rtx::sys::sendMessageW(hScrub, kTbmSetPos, TRUE, 0);

    HINSTANCE instance = GetModuleHandleW(nullptr);
    (void)registerTimelineCanvasWindowClass(instance);
    HWND hTimeline = rtx::sys::createWindowExW(0, kTimelineCanvasClass, L"",
                                     WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0, 0, 0, 0, hwnd,
                                     (HMENU)(intptr_t)IDC_NLE_TIMELINE, instance, &requireApp(hwnd));
    rtx::sys::sendMessageW(hTimeline, WM_SETFONT, (WPARAM)font, TRUE);
    (void)registerPipelineCanvasWindowClass(instance);
    HWND hPipeline = rtx::sys::createWindowExW(0, kPipelineCanvasClass, L"",
                                     WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0, 0, 0, 0, hwnd,
                                     (HMENU)(intptr_t)IDC_PIPELINE_CANVAS, instance, &requireApp(hwnd));
    rtx::sys::sendMessageW(hPipeline, WM_SETFONT, (WPARAM)font, TRUE);
}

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
    constexpr rtx::PlayerVsrScale kScales[] = {rtx::PlayerVsrScale::Off, rtx::PlayerVsrScale::X1_5,
                                               rtx::PlayerVsrScale::X2, rtx::PlayerVsrScale::X3,
                                               rtx::PlayerVsrScale::X4};
    constexpr rtx::PlayerInterp kInterps[] = {rtx::PlayerInterp::Off, rtx::PlayerInterp::Nvofa,
                                              rtx::PlayerInterp::Rife};
    gears.vsr_scale = kScales[std::clamp(sel(IDC_CMB_P_VSR), 0, 4)];
    gears.vsr_quality = std::clamp(sel(IDC_CMB_P_VSR_Q), 0, 3) + 1;
    gears.truehdr = sel(IDC_CMB_P_TRUEHDR) == 1;
    gears.interp = kInterps[std::clamp(sel(IDC_CMB_P_INTERP), 0, 2)];
    gears.interp_factor =
        std::clamp(sel(IDC_CMB_P_FACTOR), 0, rtx::kPlayerInterpFactorMax - rtx::kPlayerInterpFactorMin) +
        rtx::kPlayerInterpFactorMin;
    constexpr int kTargets[] = {0, 24, 30, 60, 120};
    gears.target_fps = kTargets[std::clamp(sel(IDC_CMB_P_TARGET), 0, 4)];

    wchar_t peak[32]{};
    rtx::sys::getDlgItemTextW(hwnd, IDC_EDT_P_PEAK, peak, static_cast<int>(std::size(peak)));
    const int32_t nits = rtx::playerPeakNitsClamp(_wtoi(peak));
    gears.peak_nits = static_cast<double>(nits);
    rtx::sys::setDlgItemTextW(hwnd, IDC_EDT_P_PEAK, std::to_wstring(nits).c_str());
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
