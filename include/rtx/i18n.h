// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors
//
// Strongly typed localisation backed by a configure-time generated catalogue.
// The generated table is compiled into the application; runtime lookups remain
// static-index reads and do not load locale files or allocate on the Win32 paint path.

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string>
#include <span>
#include <string_view>
#include <utility>

#include "rtx/enum_reflection.h"
#include "rtx/status.h"

namespace rtx {

// Locale order is the sorted locales/*.json order; the generated catalogue
// table is indexed by this enum, so keep it in sync with the file list.
enum class Language : uint8_t {
    Ar = 0,  // ar-SA
    De,      // de-DE
    En,      // en-US
    Es,      // es-ES
    Fr,      // fr-FR
    Hi,      // hi-IN
    Id,      // id-ID
    It,      // it-IT
    Ja,      // ja-JP
    Ko,      // ko-KR
    Nl,      // nl-NL
    Pl,      // pl-PL
    Pt,      // pt-BR
    Ru,      // ru-RU
    Th,      // th-TH
    Tr,      // tr-TR
    Vi,      // vi-VN
    Zh,      // zh-CN
    Count
};

// Count is the catalogue sentinel, not a locale: magic_enum reflects it as an
// enumerator, so the reflected count is the locale rows plus one.
static_assert(magic_enum::enum_count<Language>() == static_cast<std::size_t>(Language::Count) + 1,
              "Language must have one enumerator per locale plus the Count sentinel");

enum class StrId : uint32_t {
    AppTitle = 0,
    StatusFrucEngine,
    ParamInput,
    ParamOutput,
    ParamCodec,
    ParamResolution,
    ParamPreset,
    ParamRateControl,
    ParamBitrate,
    ParamCq,
    ParamVsr,
    ParamVsrQuality,
    ParamTrueHdr,
    ParamPeakNits,
    ParamAspect,
    ParamAudioCopy,
    BtnBrowse,
    ButtonStart,
    ButtonStop,
    ButtonDropFirst,
    TelemetryTitle,
    ProgressLabel,
    ProgressIdle,
    StatThroughput,
    StatFrames,
    StatElapsed,
    StatZeroCopy,
    ValueZeroCopyClean,
    ValueHostCopies,
    ValueRunning,
    ValueDash,
    StatusGpuProbing,
    StatusReady,
    StatusWorking,
    StatusStopping,
    StatusCancelled,
    StatusFailed,
    StatusDonePrefix,
    StatusSamePath,
    StatusDropFileOnly,
    StatusBusy,
    LangToggleHint,
    ViewportTitle,
    ErrorInvalidArgument,
    ErrorIo,
    ErrorOutOfMemory,
    ErrorDeviceLost,
    StatusProbeOk,

// Stage 2 SSOT additions: unified WebUI & shared parameter labels
    WuiSubtitle,
    WuiParamsTitle,
    WuiParamFps,
    WuiParamRifeEngine,
    WuiParamHdr10plus,
    WuiAutoOutput,
    WuiParamLut,
    WuiParamGpu,
    WuiParamFrames,
    WuiEngine,
    WuiProbeTitle,
    WuiProbeRun,
    WuiReportTitle,
    WuiLogTitle,
    WuiFsGo,
    WuiFsUp,
    WuiFsSelect,
    WuiFoot,
    WuiProbeUnavailable,
    WuiReqFailed,
    WuiThemeLabel,
    WuiThemeCinema,
    WuiThemeGraphite,
    WuiThemeDaylight,
    WuiThemeMidnight,
    PlayerVsrScale,
    PlayerInterp,
    PlayerInterpFactor,
    PlayerOptOff,
    PlayerOptOn,
    PlayerOptNvofa,
    PlayerOptRife,

// Stage 2 SSOT additions: unified dropdown option labels (Win32 GUI + WebUI)
    OptCodecAv1,
    OptCodecHevc,
    OptPresetP1,
    OptPresetP2,
    OptPresetP3,
    OptPresetP4,
    OptPresetP5,
    OptPresetP6,
    OptPresetP7,
    OptRcCbr,
    OptRcVbr,
    OptRcQp,
    OptRes4k,
    OptRes2k,
    OptResFhd,
    OptResNative,
    OptGeomAuto,
    OptGeomPillar,
    OptVsrQ1,
    OptVsrQ2,
    OptVsrQ3,
    OptVsrQ4,
    OptFpsOriginal,
    OptFps60Nvofa,
    OptFps120Nvofa,
    OptFps60Rife,
    OptFps120Rife,

// Phase 10 SSOT additions (CQ / CRF / CPU Codecs / Pipeline Order / Queue)
    OptRcCq,
    OptRcCrf,
    OptCodecAv1Cpu,
    ParamPipelineOrder,
    OptPipeVsrFirst,
    OptPipeFgFirst,
    BtnQueueAdd,
    BtnQueueRemove,
    BtnQueueUp,
    BtnQueueDown,
    BtnQueueSkip,

    // Win32 workstation chrome and dynamic status messages.
    GuiWorkspaceEncoder,
    GuiWorkspacePlayer,
    GuiWorkspaceNle,
    GuiPresetsTitle,
    GuiPresetMaster,
    GuiPresetRife,
    GuiPresetEsports,
    GuiPresetCompat,
    GuiPresetNative,
    GuiQueueTitle,
    GuiQueueAdd,
    GuiQueueRemove,
    GuiQueueClear,
    GuiBinTitle,
    GuiMarkIn,
    GuiMarkOut,
    GuiRazor,
    GuiStepBack,
    GuiStepForward,
    GuiSendEncoder,
    PlayerOpenInEncoder,
    GuiProbe,
    GuiLanguageToggle,
    GuiPlay,
    GuiPause,
    GuiFullscreenHint,
    GuiTimelineTitle,
    GuiSubtitle,
    GuiNleTimecode,
    GuiNleExportFailed,
    GuiNleExportCancelled,
    GuiNleExportComplete,
    GuiProbeDialogTitle,
    GuiVsrActive,
    GuiVsrBypass,
    GuiQueuePending,
    GuiQueueDone,
    GuiQueueFailed,
    GuiQueueCancelled,
    GuiQueueRunning,
    GuiTelemetryBatch,
    GuiTelemetryProgress,
    GuiInputFileNotFound,
    GuiRifeConfigValidationFailed,
    GuiRifeBanner,
    GuiJobEnqueueFailed,
    GuiTranscodeFailed,
    GuiUnknownError,

    // Human-readable CLI messages. Protocol keys and hardware identifiers stay stable.
    CliErrorPrefix,
    CliRequiresValue,
    CliUnknownLanguage,
    CliInvalidInteger,
    CliInvalidFrameRate,
    CliInvalidProfile,
    CliUnknownArgument,
    CliNoCommand,
    CliBuildRequiresOnnx,
    CliBuildRequiresEngine,
    CliSchemaOptionsHeading,
    CliDefault,
    CliBoolean,
    CliString,
    CliIntegerConstraint,
    CliEnumConstraint,
    CliBooleanConstraint,
    CliStringConstraint,
    CliNgxBridgeProbeTitle,
    CliShimProbeTitle,
    CliStatusLabel,
    CliDetailLine,
    CliBridgeLine,
    CliBridgeFeaturesLine,
    CliQueryCapsError,
    CliAvailable,
    CliMissing,
    CliCreated,
    CliNotCreated,
    CliUnavailable,
    CliBackendLine,
    CliPathLine,
    CliInputLine,
    CliOutputLine,
    CliFramesLine,
    CliBitstreamLine,
    CliZeroCopyLine,
    CliYes,
    CliNo,
    CliHostCopiesLine,
    CliFrucLine,
    CliElapsedLine,
    CliProgressKnown,
    CliProgressUnknown,
    CliShimLine,
    CliResultLine,
    CliDiagnosticLine,
    CliSummaryLine,
    CliDeviceLine,
    CliComputeLine,
    CliVramLine,
    CliCudaLine,
    CliCapabilitiesLine,
    CliComponentsTitle,
    CliNoCapabilities,
    CliComponentLine,
    CliBuildingRifeEngine,
    CliOnnxLine,
    CliEngineLine,
    CliProfileOptLine,
    CliBuildFailed,
    CliBuildSucceeded,
    CliBridgeLoadFailed,
    CliRifeApiUnsupported,
    GuiFilterSupportedMedia,
    GuiFilterMp4,
    GuiFilterMatroska,
    GuiFilterLut,
    GuiFilterEngine,
    GuiFilterAllFiles,

    // Phase 14 (P-13): pipeline card editor (titles appended in StrId order).
    PipelineCardDecode,
    PipelineCardVsr,
    PipelineCardFg,
    PipelineCardTrueHdr,
    PipelineCardLut,
    PipelineCardEncode,
    PipelineRejectEndpoints,
    PipelineRejectAiOrder,
    PipelineRejectColorAfterAi,
    PipelineRejectUnknownStage,
    PipelineRejectColorOrder,

    // Phase 18 (P18-T16): WebUI DOM labels without a shared semantic StrId.
    WuiBtnQueueDeselect,
    WuiFsSelectAll,
    WuiInspectorDraft,
    WuiInspectorEditingPrefix,
    WuiInspectorReadonlyPrefix,
    WuiGroupIo,
    WuiGroupVsrFruc,
    WuiNleEffectsTitle,
    WuiPlayerPlaceholder,
    WuiPresetCpuMasterName,
    WuiQueueEmptyTitle,
    WuiWarnRemoveRunning,
    WuiBtnQueueClear,
    WuiNavEncoder,
    WuiNavPlayer,
    WuiNavNle,
    WuiFxVsr,
    WuiFxVsrTag,
    WuiFxHdr,
    WuiFxHdrTag,
    WuiFxFruc,
    WuiFxFrucTag,

    Count
};



inline constexpr size_t kStrIdCount = static_cast<size_t>(StrId::Count);

// The owned language state. The composition root (CLI/GUI/WebUI entry point)
// creates exactly one and hands it to every component that renders localised
// text or reads the active language; there is no process-wide mutable state,
// no singleton and no service locator.
//
// std::atomic because the UI thread toggles the language while worker threads
// (job queue, NLE export, WebUI request handlers) read it. Relaxed ordering is
// sufficient: the value is independent state, and no other data is published
// through it.
//
// This is a std-first alias rather than a named struct because the project's
// named-type budget is at its hard cap (35/35, cmake/AuditTypes.cmake); the
// same alias idiom is used by Logger, WebUiServer, PlaybackOptions and
// PlaybackClockState.
using LanguageState = std::atomic<Language>;

// The startup default: maps the Windows UI locale onto the catalogue; unknown
// locales fall back to English. Chosen once by each entry point.
[[nodiscard]] Language detectSystemLanguage() noexcept;
[[nodiscard]] LanguageState makeLanguageState() noexcept;

Language currentLanguage(const LanguageState& state) noexcept;
void setLanguage(LanguageState& state, Language language) noexcept;
// Advances to the next language in the catalogue order and returns it (Ctrl+L).
Language toggleLanguage(LanguageState& state) noexcept;
// Short UI token ("en", "zh", "ja", ...) used by the schema i18n object and WebUI state.
const char* languageTag(Language language) noexcept;
Result<Language> parseLanguage(std::string_view tag);

// Zero-allocation accessor for the Win32 paint path. Never returns nullptr;
// an out-of-range id yields L"".
const wchar_t* trW(const LanguageState& state, StrId id) noexcept;
std::wstring_view trWView(const LanguageState& state, StrId id) noexcept;

// UTF-8 accessor for the CLI, WebUI schema export, and logs.
std::string tr(const LanguageState& state, StrId id);
std::string trForLanguage(Language language, StrId id);

// Convenience for diagnostics & WebUI binding: stable identifier of an enumerator.
const char* strIdName(StrId id) noexcept;
std::string_view strIdNameView(StrId id) noexcept;

// Exports the complete bilingual dictionary {"en":{...},"zh":{...}} as JSON
// so WebUI and external tools never duplicate translations.
std::string exportI18nJson();


// Phase 13 (Wave 4-A): Zero-heap named placeholder interpolation ({key} -> value) into caller stack buffer.
[[nodiscard]] std::string_view formatI18nTemplate(
    std::string_view tmpl,
    std::span<const std::pair<std::string_view, std::string_view>> args,
    char* out_buf,
    size_t out_cap) noexcept;

// Allocating convenience wrapper for CLI/UI messages with named placeholders.
[[nodiscard]] std::string formatI18nNamed(
    const LanguageState& state,
    StrId id,
    std::span<const std::pair<std::string_view, std::string_view>> args);


// Wave D-2 (80_ Task D-2): Single-source std::vformat interpolation (stateless, zero global flags).
[[nodiscard]] inline std::string formatI18nVFormat(const LanguageState& state, StrId id,
                                                  std::format_args args) {
    const std::string pattern = tr(state, id);
    return std::vformat(pattern, args);
}

template <typename... Args>
[[nodiscard]] inline std::string formatI18n(const LanguageState& state, StrId id, Args&&... args) {
    return formatI18nVFormat(state, id, std::make_format_args(args...));
}

}  // namespace rtx
