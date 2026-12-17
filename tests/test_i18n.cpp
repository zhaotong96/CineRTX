// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors
//
// Strongly-typed localisation and Stage 2 SSOT parameter schema contract tests.

#include "test_framework.h"

#include <chrono>
#include <string>

#include "rtx/i18n.h"
#include "rtx/json.h"
#include "rtx/logger.h"
#include "rtx/param_schema.h"
#include "rtx/status.h"

using namespace rtx;

RTX_TEST(i18n_table_bounds) {
    RTX_CHECK_EQ(static_cast<size_t>(Language::Count), static_cast<size_t>(18));

    LanguageState lang_state = makeLanguageState();
    const Language saved = currentLanguage(lang_state);
    for (size_t index = 0; index < static_cast<size_t>(Language::Count); ++index) {
        const Language language = static_cast<Language>(index);
        setLanguage(lang_state, language);
        RTX_CHECK(currentLanguage(lang_state) == language);
        for (size_t id_index = 0; id_index < static_cast<size_t>(StrId::Count); ++id_index) {
            const StrId id = static_cast<StrId>(id_index);
            const wchar_t* wide = trW(lang_state, id);
            RTX_REQUIRE(wide != nullptr);
            RTX_CHECK(wide[0] != L'\0');
            RTX_CHECK(!tr(lang_state, id).empty());
            RTX_CHECK(strIdName(id) != std::string("Unknown"));
        }
        // Every language round-trips through its short UI token.
        const auto parsed = parseLanguage(languageTag(language));
        RTX_REQUIRE(parsed.has_value());
        RTX_CHECK(parsed.value() == language);
    }
    // The WebUI persists these two tokens; they must stay stable.
    RTX_CHECK_EQ(std::string(languageTag(Language::En)), std::string("en"));
    RTX_CHECK_EQ(std::string(languageTag(Language::Zh)), std::string("zh"));
    RTX_CHECK(trW(lang_state, static_cast<StrId>(9999))[0] == L'\0');
    RTX_CHECK_EQ(std::string(strIdName(static_cast<StrId>(9999))), std::string("Unknown"));

    setLanguage(lang_state, Language::En);
    const std::string english = tr(lang_state, StrId::AppTitle);
    setLanguage(lang_state, Language::Zh);
    const std::string chinese = tr(lang_state, StrId::AppTitle);
    RTX_CHECK(english != chinese);
    RTX_CHECK(!english.empty());
    RTX_CHECK(!chinese.empty());

    // Out-of-range languages are rejected; Ctrl+L cycles through the full catalogue.
    setLanguage(lang_state, Language::En);
    setLanguage(lang_state, Language::Count);
    RTX_CHECK(currentLanguage(lang_state) == Language::En);
    setLanguage(lang_state, Language::Ar);
    for (size_t index = 0; index < static_cast<size_t>(Language::Count); ++index) {
        (void)toggleLanguage(lang_state);
    }
    RTX_CHECK(currentLanguage(lang_state) == Language::Ar);

    const std::string json_dict = exportI18nJson();
    for (size_t index = 0; index < static_cast<size_t>(Language::Count); ++index) {
        const std::string key = std::string("\"") + languageTag(static_cast<Language>(index)) + "\":";
        RTX_CHECK(json_dict.find(key) != std::string::npos);
    }
    RTX_CHECK(json_dict.find("\"OptFps60Rife\":") != std::string::npos);
    setLanguage(lang_state, saved);
}
RTX_TEST(i18n_switch_latency) {
    LanguageState lang_state = makeLanguageState();
    const Language saved = currentLanguage(lang_state);
    constexpr int kIterations = 2000;
    volatile size_t sink = 0;

    const auto start = std::chrono::steady_clock::now();
    for (int iteration = 0; iteration < kIterations; ++iteration) {
        const Language language = (iteration & 1) == 0 ? Language::En : Language::Zh;
        setLanguage(lang_state, language);
        for (size_t index = 0; index < static_cast<size_t>(StrId::Count); ++index) {
            const wchar_t* text = trW(lang_state, static_cast<StrId>(index));
            sink = sink + (text != nullptr ? 1u : 0u);
        }
    }
    const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(
                             std::chrono::steady_clock::now() - start)
                             .count();

    const double per_lookup_ns =
        static_cast<double>(elapsed) / (static_cast<double>(kIterations) *
                                        static_cast<double>(StrId::Count));
    RTX_CHECK(per_lookup_ns < 1000.0);
    RTX_CHECK(sink > 0);

    RTX_CHECK(parseLanguage("zh-CN").has_value());
    RTX_CHECK(parseLanguage("EN").has_value());
    RTX_CHECK(parseLanguage("").has_value());
    RTX_CHECK_EQ(parseLanguage("klingon").error().code, ErrorCode::InvalidArgument);
    RTX_CHECK(parseLanguage("zh").value() == Language::Zh);
    RTX_CHECK(parseLanguage("en").value() == Language::En);
    RTX_CHECK(parseLanguage("ja-JP").value() == Language::Ja);
    RTX_CHECK(parseLanguage("JA").value() == Language::Ja);
    RTX_CHECK(parseLanguage("ar").value() == Language::Ar);

    setLanguage(lang_state, saved);
}
RTX_TEST(param_schema_ssot_contract) {
    RTX_CHECK_EQ(kParamDescriptors.size(), static_cast<size_t>(20));

    TranscodeProfile profile{};
    profile.input = "clip.mp4";
    const auto valid = validateAndNormalizeProfile(profile, /*require_io_paths=*/true);
    RTX_REQUIRE(valid.has_value());
    RTX_CHECK_EQ(profile.output, std::string("clip_remaster_av1.mp4"));
    RTX_CHECK_EQ(profile.rate_control, std::string("cq"));
    RTX_CHECK_EQ(profile.qp, 22);
    RTX_CHECK_EQ(profile.preset, 5);
    RTX_CHECK_EQ(profile.vsr_quality, 4);
    RTX_CHECK_EQ(profile.peak_nits, 1000);
    RTX_CHECK_EQ(profile.fps_mode, std::string("60-nvofa"));
    RTX_CHECK_EQ(profile.pipeline_order, std::string("vsr-first"));

    profile.codec = "hevc";
    RTX_REQUIRE(validateAndNormalizeProfile(profile, true).has_value());
    RTX_CHECK_EQ(profile.output, std::string("clip_remaster_hevc.mp4"));
// Changing codec to hevc with auto_output=true updates auto-generated output suffix.

    profile.codec = "av1_cpu";
    auto r_cpu_av1 = validateAndNormalizeProfile(profile, true);
    RTX_REQUIRE(r_cpu_av1.has_value());
// hevc_cpu has no GPL-free encoder and is removed from the schema, so it must be rejected.
    profile.codec = "hevc_cpu";
    RTX_CHECK(!validateAndNormalizeProfile(profile, true).has_value());

    profile.codec = "h264";
    RTX_CHECK(!validateAndNormalizeProfile(profile, true).has_value());

    // qp spans NVENC 0..51 and SVT-AV1 CRF 0..63; values above 51 require crf on the CPU encoder.
    profile.codec = "av1";
    profile.rate_control = "cq";
    profile.qp = 51;
    RTX_CHECK(validateAndNormalizeProfile(profile, true).has_value());
    profile.qp = 63;
    RTX_CHECK(!validateAndNormalizeProfile(profile, true).has_value());
    profile.codec = "av1_cpu";
    profile.rate_control = "crf";
    RTX_CHECK(validateAndNormalizeProfile(profile, true).has_value());
    RTX_CHECK_EQ(profile.qp, 63);
    profile.codec = "av1";
    profile.rate_control = "cq";
    profile.qp = 22;

// Deprecated 8-bit SDR H.264 output is rejected by the 10-bit HDR10 pipeline.
    const std::string schema_json = exportSchemaJson();
    const auto schema = rtx::json::parseJson(schema_json);
    RTX_REQUIRE(schema.has_value());
    RTX_CHECK((*schema).contains("defaults"));
    RTX_CHECK_EQ((*schema)["defaults"]["qp"].get<int>(), 22);
// JSON parsing and schema export round-trip.
    RTX_CHECK_EQ((*schema)["defaults"]["pipelineOrder"].get<std::string>(), std::string("vsr-first"));

    LanguageState lang_state = makeLanguageState();
    auto parsed = parseProfileFromJson(
        "{\"profile\":{\"input\":\"a.mp4\",\"codec\":\"hevc\",\"preset\":6,\"peakNits\":1500,\"fpsMode\":\"60-rife\",\"pipelineOrder\":\"fg-first\"}}",
        lang_state);
    RTX_REQUIRE(parsed.has_value());
    RTX_REQUIRE(validateAndNormalizeProfile(parsed.value(), true).has_value());
    const HwTranscodeOptions hw = profileToHwOptions(parsed.value());
    RTX_CHECK(hw.codec == VideoCodec::HEVC);
    RTX_CHECK_EQ(hw.preset, 6);
    RTX_CHECK_EQ(hw.peak_nits, 1500);
    RTX_CHECK(!hw.rife_engine_path.empty());
    RTX_CHECK_EQ(hw.vsr_before_fg, false);
}
