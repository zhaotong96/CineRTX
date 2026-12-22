// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors

#include "workstation_canvas.h"

namespace rtx::gui {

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

}  // namespace rtx::gui
