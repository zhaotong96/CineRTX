// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors

#include "rtx/ui_node.h"

#include <algorithm>

#include "rtx/param_schema.h"
#include "rtx/sys_dynload.h"
#include "workstation_canvas.h"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#endif

namespace rtx::ui {
namespace {

#if defined(_WIN32)
IDWriteFactory* textFactory() noexcept {
    static IDWriteFactory* cached = []() noexcept -> IDWriteFactory* {
        IUnknown* raw = nullptr;
        if (FAILED(rtx::sys::dwriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                                &raw)) ||
            raw == nullptr) {
            return nullptr;
        }
        return static_cast<IDWriteFactory*>(raw);
    }();
    return cached;
}

// GUI-thread only: one cached text format, rebuilt when the DPI changes.
IDWriteTextFormat* textFormat(std::uint32_t dpi) noexcept {
    static IDWriteTextFormat* cached = nullptr;
    static std::uint32_t cached_dpi = 0;
    if (cached != nullptr && cached_dpi == dpi) {
        return cached;
    }
    if (cached != nullptr) {
        cached->Release();
        cached = nullptr;
    }
    IDWriteFactory* factory = textFactory();
    if (factory == nullptr) {
        return nullptr;
    }
    const float size = static_cast<float>(MulDiv(10, static_cast<int>(dpi), 96));
    if (FAILED(factory->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                                        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size,
                                        L"", &cached))) {
        cached = nullptr;
        return nullptr;
    }
    cached->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
    cached_dpi = dpi;
    return cached;
}

ID2D1Factory* d2dFactory() noexcept {
    static ID2D1Factory* cached = []() noexcept -> ID2D1Factory* {
        ID2D1Factory* factory = nullptr;
        if (FAILED(rtx::sys::d2d1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory),
                                              nullptr, reinterpret_cast<void**>(&factory)))) {
            return nullptr;
        }
        return factory;
    }();
    return cached;
}

// GUI-thread only: single-line drawing format with ellipsis trimming, cached per DPI.
IDWriteTextFormat* drawFormat(std::uint32_t dpi) noexcept {
    static IDWriteTextFormat* cached = nullptr;
    static IDWriteInlineObject* ellipsis = nullptr;
    static std::uint32_t cached_dpi = 0;
    if (cached != nullptr && cached_dpi == dpi) {
        return cached;
    }
    if (cached != nullptr) {
        cached->Release();
        cached = nullptr;
    }
    IDWriteFactory* factory = textFactory();
    if (factory == nullptr) {
        return nullptr;
    }
    const float size = static_cast<float>(MulDiv(10, static_cast<int>(dpi), 96));
    if (FAILED(factory->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                                        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size,
                                        L"", &cached))) {
        cached = nullptr;
        return nullptr;
    }
    cached->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    cached->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    if (ellipsis == nullptr) {
        (void)factory->CreateEllipsisTrimmingSign(cached, &ellipsis);
    }
    if (ellipsis != nullptr) {
        const DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        (void)cached->SetTrimming(&trimming, ellipsis);
    }
    cached_dpi = dpi;
    return cached;
}
#endif

}  // namespace

float measureTextHeight(std::wstring_view text, float max_width, std::uint32_t dpi) noexcept {
#if defined(_WIN32)
    if (text.empty() || max_width <= 0.0f || dpi == 0u) {
        return 0.0f;
    }
    IDWriteFactory* factory = textFactory();
    IDWriteTextFormat* format = factory != nullptr ? textFormat(dpi) : nullptr;
    if (format == nullptr) {
        return 0.0f;
    }
    IDWriteTextLayout* layout = nullptr;
    if (FAILED(factory->CreateTextLayout(text.data(), static_cast<UINT32>(text.size()), format,
                                        max_width, 1.0e6f, &layout)) ||
        layout == nullptr) {
        return 0.0f;
    }
    DWRITE_TEXT_METRICS metrics{};
    const HRESULT metrics_result = layout->GetMetrics(&metrics);
    layout->Release();
    return SUCCEEDED(metrics_result) ? metrics.height : 0.0f;
#else
    (void)text;
    (void)max_width;
    (void)dpi;
    return 0.0f;
#endif
}

void layoutColumn(std::span<UiNode> nodes, float available_width, std::uint32_t dpi) noexcept {
    if (nodes.empty() || available_width <= 0.0f) {
        return;
    }
    const float dpi_scale = static_cast<float>(dpi) / 96.0f;

    // Phase 1 (measure): natural height of every node against the available width.
    for (UiNode& node : nodes) {
        node.x = 0.0f;
        node.width = available_width;
        const float min_height = node.min_height * dpi_scale;
        if (node.kind == UiNodeKind::Label || node.kind == UiNodeKind::PipelineCard) {
            node.height = std::max(min_height, measureTextHeight(node.text, available_width, dpi));
        } else {
            node.height = min_height;
        }
    }

    // Phase 2 (arrange): stack in order; a scroll container owns the following nodes.
    float cursor = 0.0f;
    for (size_t index = 0; index < nodes.size(); ++index) {
        UiNode& node = nodes[index];
        node.y = cursor;
        if (node.kind == UiNodeKind::ScrollContainer && node.child_count > 0u &&
            index + node.child_count < nodes.size()) {
            const size_t last_child = index + node.child_count;
            float content = 0.0f;
            for (size_t child = index + 1; child <= last_child; ++child) {
                content += nodes[child].height;
            }
            node.content_height = content;
            const float max_offset = std::max(0.0f, content - node.height);
            node.scroll_offset = std::clamp(node.scroll_offset, 0.0f, max_offset);
            float child_cursor = node.y - node.scroll_offset;
            for (size_t child = index + 1; child <= last_child; ++child) {
                nodes[child].x = node.x;
                nodes[child].y = child_cursor;
                child_cursor += nodes[child].height;
            }
            cursor += node.height;
            index = last_child;
            continue;
        }
        cursor += node.height;
    }
}

bool drawText(void* hdc, int left, int top, int right, int bottom, std::wstring_view text,
              std::uint32_t dpi, std::uint32_t rgb) noexcept {
#if defined(_WIN32)
    HDC dc = static_cast<HDC>(hdc);
    if (dc == nullptr || text.empty() || right <= left || bottom <= top || dpi == 0u) {
        return false;
    }
    ID2D1Factory* factory = d2dFactory();
    IDWriteFactory* write = textFactory();
    IDWriteTextFormat* format = write != nullptr ? drawFormat(dpi) : nullptr;
    if (factory == nullptr || write == nullptr || format == nullptr) {
        return false;
    }
    ID2D1DCRenderTarget* target = nullptr;
    const D2D1_RENDER_TARGET_PROPERTIES properties = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), 96.0f, 96.0f);
    if (FAILED(factory->CreateDCRenderTarget(&properties, &target)) || target == nullptr) {
        return false;
    }
    const RECT area{left, top, right, bottom};
    bool drawn = false;
    IDWriteTextLayout* layout = nullptr;
    if (SUCCEEDED(target->BindDC(dc, &area)) &&
        SUCCEEDED(write->CreateTextLayout(text.data(), static_cast<UINT32>(text.size()), format,
                                         static_cast<float>(right - left),
                                         static_cast<float>(bottom - top), &layout)) &&
        layout != nullptr) {
        const D2D1_COLOR_F color = D2D1::ColorF(
            static_cast<float>((rgb >> 16) & 0xFFu) / 255.0f,
            static_cast<float>((rgb >> 8) & 0xFFu) / 255.0f,
            static_cast<float>(rgb & 0xFFu) / 255.0f, 1.0f);
        ID2D1SolidColorBrush* brush = nullptr;
        if (SUCCEEDED(target->CreateSolidColorBrush(color, &brush)) && brush != nullptr) {
            target->BeginDraw();
            target->DrawTextLayout(D2D1::Point2F(0.0f, 0.0f), layout, brush);
            drawn = SUCCEEDED(target->EndDraw());
            brush->Release();
        }
    }
    if (layout != nullptr) {
        layout->Release();
    }
    target->Release();
    return drawn;
#else
    (void)hdc; (void)left; (void)top; (void)right; (void)bottom;
    (void)text; (void)dpi; (void)rgb;
    return false;
#endif
}

}  // namespace rtx::ui

// Phase 14 (P-13): pipeline card model.  Lives beside the UiNode layout code so
// both the Win32 GUI executable and the headless test binary share one
// implementation; the WebUI consumes the same model through --schema-json.
namespace rtx::gui {
namespace {
[[nodiscard]] rtx::StrId pipelineCardStrId(rtx::PipelineStage stage) noexcept {
    switch (stage) {
        case rtx::PipelineStage::Decode: return rtx::StrId::PipelineCardDecode;
        case rtx::PipelineStage::Vsr: return rtx::StrId::PipelineCardVsr;
        case rtx::PipelineStage::Fruc: return rtx::StrId::PipelineCardFg;
        case rtx::PipelineStage::TrueHdr: return rtx::StrId::PipelineCardTrueHdr;
        case rtx::PipelineStage::Lut3D: return rtx::StrId::PipelineCardLut;
        case rtx::PipelineStage::Encode: return rtx::StrId::PipelineCardEncode;
    }
    return rtx::StrId::PipelineCardDecode;
}
}  // namespace

std::array<rtx::PipelineStage, rtx::kPipelineCardCount> pipelineTrackStages(
    const rtx::TranscodeProfile& profile) {
    return rtx::pipelineCardTrack(rtx::profileToHwOptions(profile));
}
const wchar_t* pipelineStageTitle(const rtx::LanguageState& language,
                                 rtx::PipelineStage stage) noexcept {
    return rtx::trW(language, pipelineCardStrId(stage));
}
std::array<rtx::ui::UiNode, rtx::kPipelineCardCount> pipelineCardNodes(
    const rtx::LanguageState& language, std::span<const rtx::PipelineStage> track) noexcept {
    std::array<rtx::ui::UiNode, rtx::kPipelineCardCount> cards{};
    for (std::size_t i = 0; i < cards.size() && i < track.size(); ++i) {
        cards[i].kind = rtx::ui::UiNodeKind::PipelineCard;
        cards[i].text = rtx::trWView(language, pipelineCardStrId(track[i]));
        cards[i].draggable =
            track[i] == rtx::PipelineStage::Vsr || track[i] == rtx::PipelineStage::Fruc;
        cards[i].min_height = 54.0f;
    }
    return cards;
}
rtx::StrId pipelineRejectStrId(std::string_view reason) noexcept {
    if (reason == rtx::kPipelineRejectColorAfterAi) return rtx::StrId::PipelineRejectColorAfterAi;
    if (reason == rtx::kPipelineRejectColorOrder) return rtx::StrId::PipelineRejectColorOrder;
    if (reason == rtx::kPipelineRejectAiOrder) return rtx::StrId::PipelineRejectAiOrder;
    if (reason == rtx::kPipelineRejectUnknownStage) return rtx::StrId::PipelineRejectUnknownStage;
    return rtx::StrId::PipelineRejectEndpoints;
}
std::string_view validateProfilePipeline(const rtx::TranscodeProfile& profile) {
    // The token is the only user-controlled topology input; the plan comparison
    // below is structural (both orders are executable, P-5), so reject a token
    // that profileToHwOptions would otherwise silently coerce to vsr-first.
    // PP-6: this validates the card model against the REQUESTED plan derived
    // from the same profile -- it is not a request-vs-execution check (the RIFE
    // override is described by effectivePipelinePlan()).
    if (profile.pipeline_order != "vsr-first" && profile.pipeline_order != "fg-first") {
        return rtx::kPipelineRejectUnknownStage;
    }
    return rtx::pipelineOrderRejectReason(rtx::profileToHwOptions(profile),
                                         pipelineTrackStages(profile), 0, 0,
                                         profile.target_width, profile.target_height);
}
std::tuple<bool, std::string_view> applyPipelineCardDrop(
    rtx::TranscodeProfile& profile, std::span<const rtx::PipelineStage> candidate) {
    // The plan is evaluated for the *candidate* order, so a drop is accepted
    // exactly when the executable plan reproduces the requested topology.
    rtx::HwTranscodeOptions opts = rtx::profileToHwOptions(profile);
    const auto vsr = std::find(candidate.begin(), candidate.end(), rtx::PipelineStage::Vsr);
    const auto fruc = std::find(candidate.begin(), candidate.end(), rtx::PipelineStage::Fruc);
    const bool vsr_first = vsr < fruc;
    opts.vsr_before_fg = vsr_first;
    const std::string_view reason = rtx::pipelineOrderRejectReason(
        opts, candidate, 0, 0, profile.target_width, profile.target_height);
    if (!reason.empty()) return {false, reason};
    profile.pipeline_order = vsr_first ? "vsr-first" : "fg-first";
    return {true, {}};
}
}  // namespace rtx::gui
