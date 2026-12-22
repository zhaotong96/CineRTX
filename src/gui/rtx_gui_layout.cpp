// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors

#include "rtx_gui_internal.h"

#include "rtx/sys_dynload.h"

#include <initializer_list>

namespace rtx::gui {

namespace {

constexpr int kTabIds[] = {IDC_TAB_WS_ENCODER, IDC_TAB_WS_PLAYER, IDC_TAB_WS_NLE};
using InspectorRow = std::tuple<int, int, int, int>;
constexpr InspectorRow kInspectorRows[] = {
    {IDC_LBL_INPUT, IDC_EDT_INPUT, IDC_BTN_BROWSE_IN, 56},
    {IDC_LBL_OUTPUT, IDC_EDT_OUTPUT, IDC_BTN_BROWSE_OUT, 56},
    {IDC_LBL_CODEC, IDC_CMB_CODEC, -1, 0},
    {IDC_LBL_PRESET, IDC_CMB_PRESET, -1, 0},
    {IDC_LBL_RC, IDC_CMB_RC, -1, 0},
    {IDC_LBL_BITRATE, IDC_EDT_BITRATE, -1, 0},
    {IDC_LBL_QP, IDC_EDT_QP, -1, 0},
    {IDC_LBL_RES, IDC_CMB_RES, -1, 0},
    {IDC_LBL_GEOM, IDC_CMB_GEOM, -1, 0},
    {IDC_LBL_PEAK_NITS, IDC_EDT_PEAK_NITS, -1, 0},
    {IDC_LBL_FPS, IDC_CMB_FPS, -1, 0},
    {IDC_LBL_RIFE, IDC_EDT_RIFE_ENGINE, IDC_BTN_BROWSE_RIFE, 56},
    {IDC_LBL_GPU, IDC_EDT_GPU, -1, 0},
    {IDC_LBL_FRAMES, IDC_EDT_FRAMES, -1, 0},
    {IDC_LBL_LUT, IDC_EDT_LUT, IDC_BTN_BROWSE_LUT, 56},
};

BOOL CALLBACK applyControlFont(HWND child, LPARAM font) {
    rtx::sys::sendMessageW(child, WM_SETFONT, static_cast<WPARAM>(font), TRUE);
    return TRUE;
}

void showGroup(HWND hwnd, const int* ids, size_t count, bool visible) {
    for (size_t i = 0; i < count; ++i) {
        rtx::sys::showWindow(rtx::sys::getDlgItem(hwnd, ids[i]), visible ? SW_SHOW : SW_HIDE);
    }
}

void updateTabStates(HWND hwnd) {
    for (int id : kTabIds) {
        rtx::sys::invalidateRect(rtx::sys::getDlgItem(hwnd, id), nullptr, FALSE);
    }
}

}  // namespace

[[nodiscard]] rtx::UniqueFont makeUiFont(int dpi) noexcept {
    return rtx::UniqueFont{rtx::sys::createFontW(rtx::gui::uiFontHeightForDpi(dpi), 0, 0, 0,
                                       FW_NORMAL, FALSE, FALSE,
                                       FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                       CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                       DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI")};
}

// Rebuilds the GDI control font for a DPI and hands it to every child control.
// The old font is destroyed only after the controls no longer reference it.
void refreshUiFont(HWND hwnd, int dpi) {
    rtx::UniqueFont next = makeUiFont(dpi);
    rtx::sys::enumChildWindows(hwnd, applyControlFont, reinterpret_cast<LPARAM>(next.get()));
    rtx::gui::requireApp(hwnd).hFont = std::move(next);
}

void applyWorkspaceLayout(HWND hwnd) {
    RECT rc{};
    rtx::sys::getClientRect(hwnd, &rc);
    const int width = rc.right - rc.left;
    const int height = rc.bottom - rc.top;
    const int dpi = rtx::sys::getDpiForWindow(hwnd);
    const auto u = [dpi](int v) { return MulDiv(v, dpi, 96); };
    const auto place = [hwnd](int id, int x, int y, int w, int h) {
        rtx::sys::moveWindow(rtx::sys::getDlgItem(hwnd, id), x, y, w, h, TRUE);
    };

    auto& app = rtx::gui::requireApp(hwnd);
    const bool fullscreen = app.fullscreen;
    const int topbarH = u(52);
    const int bodyTop = topbarH + 2;
    const int bodyH = height - bodyTop;
    const bool isEncoder = (app.workspace == rtx::gui::WorkspaceMode::Encoder);
    const bool isPlayer = (app.workspace == rtx::gui::WorkspaceMode::Player);
    const bool isNle = (app.workspace == rtx::gui::WorkspaceMode::Nle);
    const bool showInspector = (isEncoder || isNle) && !fullscreen;
    const bool showPlayer = isPlayer && !fullscreen;

    const std::tuple<const int*, size_t, bool> kGroups[] = {
        {kInspectorIds, std::size(kInspectorIds), showInspector},
        {kEncoderIds, std::size(kEncoderIds), isEncoder && !fullscreen},
        {kPlayerIds, std::size(kPlayerIds), showPlayer || (isPlayer && fullscreen)},
        {kPlayerGearIds, std::size(kPlayerGearIds), showPlayer},
        {kNleIds, std::size(kNleIds), isNle && !fullscreen},
    };
    for (const auto& [ids, count, visible] : kGroups) showGroup(hwnd, ids, count, visible);
    // The viewport sits below the transport controls so they stay visible and clickable in fullscreen.
    if (app.previewViewport.has_value()) {
        rtx::sys::setWindowPos(app.previewViewport->hwnd(), HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    // The viewport scale readout is not a VSR status: playback runs without VSR, so it stays hidden.
    rtx::sys::showWindow(rtx::sys::getDlgItem(hwnd, IDC_LBL_VSR_OSD), SW_HIDE);
    rtx::sys::showWindow(rtx::sys::getDlgItem(hwnd, IDC_TRK_SCRUB), (showPlayer || isEncoder) ? SW_SHOW : SW_HIDE);
    for (int id : {IDC_TAB_WS_ENCODER, IDC_TAB_WS_PLAYER, IDC_TAB_WS_NLE, IDC_BTN_PROBE, IDC_BTN_LANG}) {
        rtx::sys::showWindow(rtx::sys::getDlgItem(hwnd, id), fullscreen ? SW_HIDE : SW_SHOW);
    }
    if (fullscreen) {
        if (app.previewViewport.has_value()) app.previewViewport->setBounds(0, 0, width, height);
        if (isPlayer) {
            place(IDC_TRK_SCRUB, u(8), height - u(40), width - u(16), u(26));
            place(IDC_BTN_STEP_BACK, u(8), height - u(72), u(64), u(26));
            place(IDC_BTN_STEP_FWD, u(80), height - u(72), u(64), u(26));
            place(IDC_BTN_PLAYER_PLAY, u(152), height - u(72), u(84), u(26));
            place(IDC_LBL_PLAYER_TIME, u(248), height - u(68), std::max(u(120), width - u(312)), u(22));
            place(IDC_BTN_PLAYER_FULLSCREEN, width - u(64), height - u(72), u(56), u(26));
            rtx::sys::showWindow(rtx::sys::getDlgItem(hwnd, IDC_BTN_NLE_EXPORT), SW_HIDE);
        }
        return;
    }
    // Tabs start after the header subtitle, which is about 420 logical px wide.
    const int tabStartX = u(440), tabW = u(110);
    for (size_t i = 0; i < 3; ++i) place(kTabIds[i], tabStartX + static_cast<int>(i) * (tabW + u(6)), u(11), tabW, u(30));
    place(IDC_BTN_PROBE, width - u(220), u(14), u(100), u(24));
    place(IDC_BTN_LANG, width - u(112), u(14), u(100), u(24));

    // Run controls live at the bottom of the left column for Encoder and NLE, so the inspector
    // keeps the full window height for its settings rows.
    // Footer height is about 160 logical px; Start and Stop stack full-width so localized labels fit.
    const int footerTop = height - u(168);
    const auto placeRunFooter = [&](int x, int w, int top) {
        place(IDC_BTN_START, x, top, w, u(32));
        place(IDC_BTN_STOP, x, top + u(38), w, u(32));
        place(IDC_PROGRESS, x, top + u(78), w, u(14));
        // Status may wrap to two lines in the narrow column.
        place(IDC_LBL_STATUS, x, top + u(96), w, u(44));
        place(IDC_LBL_TELEMETRY, x, top + u(142), w, u(16));
    };

    if (isEncoder) {
        const int railW = u(224), railBtnW = railW - u(24);
        int y = bodyTop + u(10);
        for (int id : {IDC_BTN_PRESET_MASTER, IDC_BTN_PRESET_RIFE, IDC_BTN_PRESET_ESPORTS,
                       IDC_BTN_PRESET_COMPAT, IDC_BTN_PRESET_NATIVE}) {
            place(id, u(12), y, railBtnW, u(30));
            y += u(34);
        }
        y += u(10);
        // Queue buttons: Add | Remove on one row, Clear on its own row, so labels fit the rail width.
        const int halfBtnW = (railBtnW - u(6)) / 2;
        place(IDC_BTN_QUEUE_ADD, u(12), y, halfBtnW, u(26));
        place(IDC_BTN_QUEUE_REMOVE, u(12) + halfBtnW + u(6), y, halfBtnW, u(26));
        y += u(30);
        place(IDC_BTN_QUEUE_CLEAR, u(12), y, railBtnW, u(26));
        y += u(30);
        place(IDC_LST_QUEUE, u(12), y, railBtnW, std::max(u(60), footerTop - u(10) - y));
        placeRunFooter(u(12), railBtnW, footerTop);
        const int centerW = width - railW - u(460), vpH = bodyH - u(240);
        if (app.previewViewport.has_value()) app.previewViewport->setBounds(railW, bodyTop, std::max(u(120), centerW), std::max(u(80), vpH));
        place(IDC_TRK_SCRUB, railW, bodyTop + vpH + u(8), std::max(u(120), centerW), u(26));
        place(IDC_PIPELINE_CANVAS, railW, bodyTop + vpH + u(42), std::max(u(120), centerW), u(96));
    } else if (isPlayer) {
        // Two gear rows sit under the transport controls, so the viewport gives up more height.
        const int vpH = bodyH - u(150), btnY = bodyTop + vpH + u(40);
        if (app.previewViewport.has_value()) app.previewViewport->setBounds(0, bodyTop, width, std::max(u(80), vpH));
        place(IDC_TRK_SCRUB, u(8), bodyTop + vpH + u(8), width - u(16), u(26));
        place(IDC_BTN_STEP_BACK, u(8), btnY, u(72), u(28));
        place(IDC_BTN_STEP_FWD, u(88), btnY, u(72), u(28));
        place(IDC_BTN_PLAYER_PLAY, u(168), btnY, u(110), u(28));
        place(IDC_BTN_PLAYER_FULLSCREEN, u(286), btnY, u(40), u(28));
        place(IDC_BTN_NLE_EXPORT, u(334), btnY, u(200), u(28));
        place(IDC_LBL_PLAYER_TIME, u(546), btnY + u(4), std::max(u(120), width - u(558)), u(22));
        // Per slot: {label id, control id, label width, control width, control height}.
        // Combo heights set the drop-list height; the closed box stays one line.
        // Two rows: the full gear set is wider than the player window at high DPI.
        const auto placeGearRow = [&](int rowIndex, std::initializer_list<std::array<int, 5>> slots) {
            const int gearY = btnY + u(34) + rowIndex * u(30);
            int gearX = u(8);
            for (const auto& slot : slots) {
                place(slot[0], gearX, gearY + u(3), slot[2], u(18));
                place(slot[1], gearX + slot[2] + u(4), gearY, slot[3], slot[4]);
                gearX += slot[2] + u(4) + slot[3] + u(8);
            }
        };
        placeGearRow(0, {
            std::array<int, 5>{IDC_LBL_P_TARGET, IDC_CMB_P_TARGET, u(270), u(72), u(120)},
            std::array<int, 5>{IDC_LBL_P_VSR, IDC_CMB_P_VSR, u(84), u(96), u(120)},
            std::array<int, 5>{IDC_LBL_P_VSR_Q, IDC_CMB_P_VSR_Q, u(84), u(230), u(120)},
            std::array<int, 5>{IDC_LBL_P_TRUEHDR, IDC_CMB_P_TRUEHDR, u(84), u(96), u(120)},
        });
        placeGearRow(1, {
            std::array<int, 5>{IDC_LBL_P_INTERP, IDC_CMB_P_INTERP, u(150), u(120), u(120)},
            std::array<int, 5>{IDC_LBL_P_FACTOR, IDC_CMB_P_FACTOR, u(150), u(60), u(120)},
            std::array<int, 5>{IDC_LBL_P_PEAK, IDC_EDT_P_PEAK, u(64), u(64), u(24)},
        });
    } else {
        const int binW = u(220), timelineH = u(230);
        const int monitorW = width - binW - u(460), monitorH = bodyH - timelineH - u(40);
        const int nleFooterTop = height - timelineH - u(192);
        place(IDC_LST_BIN, u(8), bodyTop + u(8), binW - u(16), std::max(u(60), nleFooterTop - u(10) - (bodyTop + u(8))));
        placeRunFooter(u(8), binW - u(16), nleFooterTop);
        if (app.previewViewport.has_value()) app.previewViewport->setBounds(binW, bodyTop, std::max(u(120), monitorW), std::max(u(80), monitorH));
        const int toolY = bodyTop + monitorH + u(8), timecodeW = std::max(u(200), monitorW - u(300));
        place(IDC_LBL_TIMECODE, binW, toolY, timecodeW, u(22));
        place(IDC_BTN_MARK_IN, binW + timecodeW, toolY, u(90), u(24));
        place(IDC_BTN_MARK_OUT, binW + timecodeW + u(94), toolY, u(90), u(24));
        place(IDC_BTN_RAZOR, binW + timecodeW + u(188), toolY, u(110), u(24));
        place(IDC_NLE_TIMELINE, u(4), height - timelineH - u(4), width - u(8), timelineH);
    }
    if (showInspector) {
        // The inspector is wide enough that most labels fit on one line.
        const int panelW = u(460), panelX = width - panelW, lblW = u(170), rowH = u(24), gap = u(1);
        const int comboDropH = u(260);
        const auto isComboBox = [](int id) noexcept {
            return id == IDC_CMB_CODEC || id == IDC_CMB_PRESET || id == IDC_CMB_RC ||
                   id == IDC_CMB_RES || id == IDC_CMB_GEOM || id == IDC_CMB_FPS ||
                   id == IDC_CMB_VSR_QUAL;
        };
        int y = bodyTop + u(10);
        HDWP dwp = rtx::sys::beginDeferWindowPos(static_cast<int>(std::size(kInspectorRows) * 3));
        const auto deferPlace = [&](int id, int x, int yp, int w, int h) {
            HWND ch = rtx::sys::getDlgItem(hwnd, id);
            if (!ch) return;
            if (dwp) {
                dwp = rtx::sys::deferWindowPos(dwp, ch, nullptr, x, yp, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
            } else {
                rtx::sys::moveWindow(ch, x, yp, w, h, TRUE);
            }
        };
        // Phase 14 (P-6): two-phase UiNode layout drives the inspector rows: every label is
        // measured with DirectWrite at the label width, then the column is arranged.
        std::array<std::wstring, std::size(kInspectorRows)> row_labels{};
        std::vector<rtx::ui::UiNode> layout_rows;
        layout_rows.reserve(std::size(kInspectorRows));
        for (size_t row = 0; row < std::size(kInspectorRows); ++row) {
            wchar_t lblBuf[128]{};
            const int lblLen = rtx::sys::getWindowTextW(rtx::sys::getDlgItem(hwnd, std::get<0>(kInspectorRows[row])), lblBuf, 128);
            if (lblLen > 0) row_labels[row].assign(lblBuf, static_cast<size_t>(lblLen));
            rtx::ui::UiNode node{};
            node.kind = rtx::ui::UiNodeKind::Label;
            node.text = row_labels[row];
            node.min_height = static_cast<float>(rowH);
            layout_rows.push_back(node);
        }
        rtx::ui::layoutColumn(layout_rows, static_cast<float>(lblW), static_cast<std::uint32_t>(dpi));
        size_t row_index = 0;
        for (const auto& [labelId, ctrlId, extraId, extraW_raw] : kInspectorRows) {
            const int extraW = extraW_raw != 0 ? u(extraW_raw) : 0;
            const int ctrlH = isComboBox(ctrlId) ? comboDropH : rowH;
            const int measuredH = static_cast<int>(layout_rows[row_index].height + 0.5f);
            ++row_index;
            const int dynRowH = std::min(std::max(rowH, measuredH + u(4)), u(40));
            deferPlace(labelId, panelX + u(8), y + u(2), lblW, dynRowH);
            deferPlace(ctrlId, panelX + u(8) + lblW, y, panelW - lblW - u(24) - extraW, ctrlH);
            if (extraId >= 0) deferPlace(extraId, panelX + panelW - u(16) - extraW, y, extraW, rowH);
            y += dynRowH + gap;
        }
        if (dwp) rtx::sys::endDeferWindowPos(dwp);
        // Each control gets a full-width line so long labels such as "RTX VSR Super Resolution" are not clipped.
        place(IDC_CHK_VSR, panelX + u(8), y + u(2), panelW - u(16), rowH);
        y += rowH + gap;
        place(IDC_LBL_VSR_QUAL, panelX + u(8), y + u(2), lblW, rowH);
        place(IDC_CMB_VSR_QUAL, panelX + u(8) + lblW, y, panelW - lblW - u(24), comboDropH);
        y += rowH + gap + u(2);
        place(IDC_CHK_AUDIO, panelX + u(8), y + u(2), panelW - u(16), rowH);
        y += rowH + gap;
        place(IDC_CHK_HDR10PLUS, panelX + u(8), y + u(2), panelW - u(16), rowH);
    }
}

void setWorkspace(HWND hwnd, rtx::gui::WorkspaceMode mode) {
    if (rtx::gui::requireApp(hwnd).workspace == mode && !rtx::gui::requireApp(hwnd).fullscreen) {
        return;
    }
    rtx::gui::requireApp(hwnd).workspace = mode;
    rtx::gui::setActiveWorkspace(rtx::gui::requireApp(hwnd), mode);
    // Only the encoder compares A/B; the player and NLE show a single picture.
    const float split = mode == rtx::gui::WorkspaceMode::Encoder ? 0.5f : 0.0f;
    rtx::gui::requireApp(hwnd).splitRatio.store(split, std::memory_order_relaxed);
    if (rtx::gui::requireApp(hwnd).previewViewport.has_value()) {
        rtx::gui::requireApp(hwnd).previewViewport->setSplitRatio(split);
    }
    applyWorkspaceLayout(hwnd);
    updateTabStates(hwnd);
    commitViewportVsrScale(hwnd);  // RW-3 timing (2)
    if (mode == rtx::gui::WorkspaceMode::Player && !rtx::gui::requireApp(hwnd).playbackSession) {
        wchar_t inPath[1024]{};
        rtx::sys::getDlgItemTextW(hwnd, IDC_EDT_INPUT, inPath, static_cast<int>(std::size(inPath)));
        if (inPath[0] != L'\0') {
            const std::filesystem::path input_path(inPath);
            if (std::filesystem::exists(input_path) && startPlaybackSession(hwnd, input_path)) {
                rtx::sys::invalidateRect(rtx::sys::getDlgItem(hwnd, IDC_BTN_PLAYER_PLAY), nullptr, FALSE);
            }
        }
    }
    static const char* names[] = {"encoder", "player", "nle"};
    rtx::logInfo(rtx::gui::requireApp(hwnd).logger, std::string("workspace -> ") + names[static_cast<int>(mode)]);
}

void setBorderlessFullscreen(HWND hwnd, bool fullscreen) {
    if (fullscreen == rtx::gui::requireApp(hwnd).fullscreen) {
        return;
    }
    rtx::gui::requireApp(hwnd).fullscreen = fullscreen;
    if (fullscreen) {
        rtx::gui::requireApp(hwnd).prevStyle = static_cast<DWORD>(rtx::sys::getWindowLongW(hwnd, GWL_STYLE));
        rtx::gui::requireApp(hwnd).prevPlacement.length = sizeof(WINDOWPLACEMENT);
        rtx::sys::getWindowPlacement(hwnd, &rtx::gui::requireApp(hwnd).prevPlacement);
        rtx::sys::setWindowLongW(hwnd, GWL_STYLE, static_cast<LONG>(WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN));
        const HMONITOR monitor = rtx::sys::monitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        rtx::sys::getMonitorInfoW(monitor, &mi);
        rtx::sys::setWindowPos(hwnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top,
                     mi.rcMonitor.right - mi.rcMonitor.left,
                     mi.rcMonitor.bottom - mi.rcMonitor.top,
                     SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    } else {
        rtx::sys::setWindowLongW(hwnd, GWL_STYLE, static_cast<LONG>(rtx::gui::requireApp(hwnd).prevStyle));
        rtx::sys::setWindowPlacement(hwnd, &rtx::gui::requireApp(hwnd).prevPlacement);
        rtx::sys::setWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    }
    applyWorkspaceLayout(hwnd);
    commitViewportVsrScale(hwnd);  // RW-3 timing (1)
}

void commitViewportVsrScale(HWND hwnd) {
    if (!rtx::gui::requireApp(hwnd).previewViewport.has_value()) {
        return;
    }
    RECT vp{};
    if (!rtx::sys::getClientRect(rtx::gui::requireApp(hwnd).previewViewport->hwnd(), &vp) || vp.right <= 0 || vp.bottom <= 0) {
        return;
    }
    const rtx::gui::DynamicVsrTarget target =
        rtx::gui::computeViewportVsrTarget(rtx::gui::requireApp(hwnd).srcWidth, rtx::gui::requireApp(hwnd).srcHeight, vp.right, vp.bottom);
    const auto [target_w, target_h, scale, vsr_active] = target;
    rtx::gui::requireApp(hwnd).previewViewport->resizeSwapChain(vp.right, vp.bottom);
    const std::wstring scaleStr = rtx::gui::formatVsrScale(static_cast<float>(scale));
    const std::string scale_text = wideToUtf8(scaleStr);
    const std::string width_text = std::to_string(target_w);
    const std::string height_text = std::to_string(target_h);
    const std::array active_args{
        std::pair<std::string_view, std::string_view>{"scale", scale_text},
        std::pair<std::string_view, std::string_view>{"width", width_text},
        std::pair<std::string_view, std::string_view>{"height", height_text},
    };
    const std::array bypass_args{
        std::pair<std::string_view, std::string_view>{"scale", scale_text},
    };
    const std::wstring osd = vsr_active
        ? rtx::gui::formatI18nWide(rtx::gui::requireApp(hwnd).language, rtx::StrId::GuiVsrActive,
                                   active_args)
        : rtx::gui::formatI18nWide(rtx::gui::requireApp(hwnd).language, rtx::StrId::GuiVsrBypass,
                                   bypass_args);
    rtx::sys::setDlgItemTextW(hwnd, IDC_LBL_VSR_OSD, osd.c_str());
    rtx::logInfo(rtx::gui::requireApp(hwnd).logger, "VSR: " + wideToUtf8(osd) + " (viewport " + std::to_string(vp.right) + "x" +
                 std::to_string(vp.bottom) + ")");
}

}  // namespace rtx::gui
