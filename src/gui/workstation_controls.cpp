// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors

#include "workstation_canvas.h"
#include "workstation_canvas_internal.h"

#include "rtx/geometry.h"
#include "rtx/param_schema.h"
#include "rtx/sys_dynload.h"

#include "shim_probe.h"

namespace rtx::gui {

namespace {

constexpr wchar_t kProgressClassW[] = L"msctls_progress32";
constexpr wchar_t kTrackbarClassW[] = L"msctls_trackbar32";
constexpr UINT kPbmSetRange32 = WM_USER + 6;
constexpr UINT kTbmSetPos     = WM_USER + 5;
constexpr UINT kTbmSetRange   = WM_USER + 6;
constexpr DWORD kTbsHorz      = 0x0000u;

using TokenLabel = std::pair<std::string_view, rtx::StrId>;

// The GUI lists only the CSV tokens it has a label for, in CSV order.
constexpr TokenLabel kCodecLabels[] = {
    {"av1", rtx::StrId::OptCodecAv1},
    {"hevc", rtx::StrId::OptCodecHevc},
};
constexpr TokenLabel kRateControlLabels[] = {
    {"cq", rtx::StrId::OptRcCq},
    {"vbr", rtx::StrId::OptRcVbr},
    {"cbr", rtx::StrId::OptRcCbr},
    {"qp", rtx::StrId::OptRcQp},
};
constexpr TokenLabel kResolutionLabels[] = {
    {"4k", rtx::StrId::OptRes4k},
    {"2k", rtx::StrId::OptRes2k},
    {"fhd", rtx::StrId::OptResFhd},
    {"native", rtx::StrId::OptResNative},
};
constexpr TokenLabel kGeometryLabels[] = {
    {"auto", rtx::StrId::OptGeomAuto},
    {"pillarbox", rtx::StrId::OptGeomPillar},
};
constexpr TokenLabel kFpsModeLabels[] = {
    {"original", rtx::StrId::OptFpsOriginal},
    {"60-nvofa", rtx::StrId::OptFps60Nvofa},
    {"120-nvofa", rtx::StrId::OptFps120Nvofa},
    {"60-rife", rtx::StrId::OptFps60Rife},
    {"120-rife", rtx::StrId::OptFps120Rife},
};

std::vector<TokenLabel> labeledEnum(std::string_view key, std::span<const TokenLabel> labels) {
    std::vector<TokenLabel> options;
    for (std::string_view token : rtx::enumTokens(key)) {
        for (const TokenLabel& label : labels) {
            if (label.first == token) {
                options.push_back(label);
                break;
            }
        }
    }
    return options;
}

std::string_view comboTokenAt(std::string_view key, std::span<const TokenLabel> labels, int index) {
    const std::vector<TokenLabel> options = labeledEnum(key, labels);
    if (options.empty()) return {};
    const int last = static_cast<int>(options.size()) - 1;
    return options[static_cast<std::size_t>(std::clamp(index, 0, last))].first;
}

int comboIndexForToken(std::string_view key, std::span<const TokenLabel> labels, std::string_view token) {
    const std::vector<TokenLabel> options = labeledEnum(key, labels);
    for (std::size_t i = 0; i < options.size(); ++i) {
        if (options[i].first == token) return static_cast<int>(i);
    }
    return 0;
}

consteval std::pair<int, int> intRangeOf(std::string_view key) {
    for (const auto& [meta, member] : rtx::kParamDescriptors) {
        (void)member;
        if (std::get<0>(meta) == key) return {std::get<4>(meta), std::get<5>(meta)};
    }
    return {0, 0};
}
constexpr std::pair<int, int> kPresetRange = intRangeOf("preset");

}  // namespace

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

    profile.codec = std::string(comboTokenAt("codec", kCodecLabels, sel(IDC_CMB_CODEC)));

    profile.preset = std::clamp(sel(IDC_CMB_PRESET) + 1, kPresetRange.first, kPresetRange.second);

    profile.rate_control = std::string(comboTokenAt("rateControl", kRateControlLabels, sel(IDC_CMB_RC)));

    profile.bitrate_kbps = _wtoi(text(IDC_EDT_BITRATE).c_str());
    profile.qp = _wtoi(text(IDC_EDT_QP).c_str());
    profile.resolution = std::string(comboTokenAt("resolution", kResolutionLabels, sel(IDC_CMB_RES)));
    profile.geometry = std::string(comboTokenAt("geometry", kGeometryLabels, sel(IDC_CMB_GEOM)));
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

    setSel(IDC_CMB_CODEC, comboIndexForToken("codec", kCodecLabels, profile.codec));

    setSel(IDC_CMB_PRESET, std::clamp(profile.preset, kPresetRange.first, kPresetRange.second) -
                               kPresetRange.first);

    setSel(IDC_CMB_RC, comboIndexForToken("rateControl", kRateControlLabels, profile.rate_control));

    setEdit(IDC_EDT_BITRATE, std::to_wstring(profile.bitrate_kbps));
    setEdit(IDC_EDT_QP, std::to_wstring(profile.qp));
    setSel(IDC_CMB_RES, comboIndexForToken("resolution", kResolutionLabels, profile.resolution));
    setSel(IDC_CMB_GEOM, comboIndexForToken("geometry", kGeometryLabels, profile.geometry));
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
    auto refillEnum = [&](int id, std::string_view key, std::span<const TokenLabel> labels, int defaultSel) {
        std::vector<const wchar_t*> option_labels;
        for (const TokenLabel& option : labeledEnum(key, labels)) {
            option_labels.push_back(rtx::trW(requireApp(hwnd).language, option.second));
        }
        refillText(id, option_labels, defaultSel);
    };
    refillEnum(IDC_CMB_CODEC, "codec", kCodecLabels, 0);
    refill(IDC_CMB_PRESET,
           {rtx::StrId::OptPresetP1, rtx::StrId::OptPresetP2, rtx::StrId::OptPresetP3,
            rtx::StrId::OptPresetP4, rtx::StrId::OptPresetP5, rtx::StrId::OptPresetP6,
            rtx::StrId::OptPresetP7}, 4);
    refillEnum(IDC_CMB_RC, "rateControl", kRateControlLabels, 0);
    refillEnum(IDC_CMB_RES, "resolution", kResolutionLabels, 0);
    refillEnum(IDC_CMB_GEOM, "geometry", kGeometryLabels, 0);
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
    std::vector<std::wstring> target_labels{L"N/A"};
    for (std::size_t i = 1; i < rtx::kPlayerTargetFpsOptions.size(); ++i) {
        target_labels.push_back(std::to_wstring(rtx::kPlayerTargetFpsOptions[i]));
    }
    std::vector<const wchar_t*> target_label_ptrs;
    for (const std::wstring& label : target_labels) target_label_ptrs.push_back(label.c_str());
    const auto default_target = std::find(rtx::kPlayerTargetFpsOptions.begin(),
                                         rtx::kPlayerTargetFpsOptions.end(),
                                         rtx::PlayerEnhancement{}.target_fps);
    refillText(IDC_CMB_P_TARGET, target_label_ptrs,
               static_cast<int>(default_target - rtx::kPlayerTargetFpsOptions.begin()));
    syncPlayerGearCombos(hwnd);
    const int fpsDefault = fpsModeIndexFromString(guiProfile(requireApp(hwnd)).fps_mode);
    refillEnum(IDC_CMB_FPS, "fpsMode", kFpsModeLabels, fpsDefault);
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
    if (!rtx::applyGoldenPreset(preset_id, guiProfile(app))) {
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

}  // namespace rtx::gui
