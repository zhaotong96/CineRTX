// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors

#include "workstation_canvas.h"
#include "workstation_canvas_internal.h"

#include <windowsx.h>

#include "rtx/sys_dynload.h"

namespace rtx::gui {

[[nodiscard]] int64_t effectiveTimelineSpan(const WorkstationApp& app,
                                            const rtx::NleProject& project) noexcept {
    return std::max<int64_t>({project.timelineDurationFlicks(),
                              app.mediaDurationFlicks,
                              kDefaultTimelineSpan.count()});
}

namespace {

constexpr int kTrackCount = static_cast<int>(rtx::kNleTrackCount);
constexpr wchar_t kTrackLabels[kTrackCount][4] = {L"V2", L"V1", L"A1", L"S1"};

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
            const rtx::HwTranscodeOptions opts = rtx::profileToHwOptions(app.profile);
            const auto track = rtx::executedPipelineCardTrack(opts);
            const bool ai_locked = rtx::rifeOverridesOrder(opts);
            if (index >= 0 && !ai_locked && (track[index] == rtx::PipelineStage::Vsr ||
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
    const rtx::HwTranscodeOptions opts = rtx::profileToHwOptions(app.profile);
    const bool ai_locked = rtx::rifeOverridesOrder(opts);
    const auto track = dragging ? app.pipelineDragOrder : rtx::executedPipelineCardTrack(opts);
    const auto nodes = pipelineCardNodes(app.language, track, ai_locked);
    const rtx::PipelinePlan plan = rtx::effectivePipelinePlan(
        opts, rtx::rifeRouteRequested(opts), 0, 0, app.profile.target_width,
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

}  // namespace rtx::gui
