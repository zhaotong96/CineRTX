// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors

#ifndef RTX_GUI_RTX_GUI_INTERNAL_H
#define RTX_GUI_RTX_GUI_INTERNAL_H

#include "workstation_canvas.h"

namespace rtx::gui {

inline constexpr UINT kPbmSetPos = WM_USER + 2;

// Browse button spec: button id, target edit id, filter StrId, pattern, save, probe.
using BrowseSpec = std::tuple<int, int, rtx::StrId, const wchar_t*, bool, bool>;
inline constexpr BrowseSpec kBrowseSpecs[] = {
    {IDC_BTN_BROWSE_IN, IDC_EDT_INPUT, rtx::StrId::GuiFilterSupportedMedia,
     L"*.mp4;*.mkv;*.mov;*.webm;*.avi;*.ts;*.m2ts;*.flv;*.mxf;*.wmv;*.asf;*.mpg;*.mpeg;*.vob;*.rmvb;*.ivf",
     false, true},
    {IDC_BTN_BROWSE_OUT, IDC_EDT_OUTPUT, rtx::StrId::GuiFilterMp4, L"*.mp4", true, false},
    {IDC_BTN_BROWSE_LUT, IDC_EDT_LUT, rtx::StrId::GuiFilterLut, L"*.cube", false, false},
    {IDC_BTN_BROWSE_RIFE, IDC_EDT_RIFE_ENGINE, rtx::StrId::GuiFilterEngine, L"*.engine", false, false},
};

// rtx_gui_layout.cpp
[[nodiscard]] rtx::UniqueFont makeUiFont(int dpi) noexcept;
void refreshUiFont(HWND hwnd, int dpi);
void applyWorkspaceLayout(HWND hwnd);
void commitViewportVsrScale(HWND hwnd);
void setWorkspace(HWND hwnd, WorkspaceMode mode);
void setBorderlessFullscreen(HWND hwnd, bool fullscreen);

// rtx_gui_commands.cpp
void applyProbedMedia(HWND hwnd, const std::filesystem::path& path);
void refreshQueueListbox(HWND hwnd);
void syncActivePendingJobs(HWND hwnd);
void onStartTranscode(HWND hwnd);
void onStopTranscode(HWND hwnd);
void onQueueAdd(HWND hwnd);
void onPlayerOpenInEncoder(HWND hwnd);
void onNleExport(HWND hwnd);
void onToggleLanguage(HWND hwnd);
void onQueueRemove(HWND hwnd);
void onQueueClear(HWND hwnd);

// rtx_gui_dialogs.cpp
std::wstring makeMediaFilter(const rtx::LanguageState& language);
std::vector<std::filesystem::path> runComFileDialog(HWND hwnd, const wchar_t* filter,
                                                    bool save, bool multi);
void onBrowse(HWND hwnd, const BrowseSpec& spec);

}  // namespace rtx::gui

#endif  // RTX_GUI_RTX_GUI_INTERNAL_H
