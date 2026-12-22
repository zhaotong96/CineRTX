// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors
//
// Phase 11.3-R: contract tests for the native C++23 constexpr descriptor table
// (kParamDescriptors, validateParamDescriptors, kFieldBindings,
// kCliFlags, forEachProfileField, findCliFieldBinding) and zero-dependency JSON
// layer in src/core/param_schema.cpp.

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

#include "rtx/i18n.h"
#include "rtx/json.h"
#include "rtx/param_schema.h"
#include "test_framework.h"

namespace {

using namespace rtx;

std::vector<std::string> fieldValues(const TranscodeProfile& profile) {
    std::vector<std::string> out;
    forEachProfileField(profile, [&](const ParamMeta&, const auto& value) {
        using T = std::decay_t<decltype(value)>;
        if constexpr (std::is_same_v<T, std::string>) {
            out.push_back(value);
        } else if constexpr (std::is_same_v<T, bool>) {
            out.push_back(value ? "true" : "false");
        } else {
            out.push_back(std::to_string(value));
        }
    });
    return out;
}
TranscodeProfile distinctProfile() {
    TranscodeProfile p{};
    p.input = "C:\\media\\source clip.mp4";
    p.output = "D:\\out\\graded.mp4";
    p.codec = "hevc";
    p.preset = 7;
    p.rate_control = "cq";
    p.bitrate_kbps = 12345;
    p.qp = 31;
    p.resolution = "2k";
    p.geometry = "pillarbox";
    p.vsr_enabled = false;
    p.vsr_quality = 2;
    p.peak_nits = 1600;
    p.fps_mode = "120-rife";
    p.pipeline_order = "fg-first";
    p.rife_engine = "models/custom.engine";
    p.copy_audio = false;
    p.hdr10plus = true;
    p.lut = "grade.cube";
    p.gpu = 1;
    p.frames = 900;
    return p;
}
}  // namespace

RTX_TEST(param_schema_generated_table_contract) {
    RTX_REQUIRE_EQ(kParamDescriptors.size(), 20u);
    RTX_REQUIRE(validateParamDescriptors());
    RTX_REQUIRE_EQ(kFieldBindings<TranscodeProfile>.size(), 20u);
    RTX_REQUIRE_EQ(kCliFlags.size(), 15u);

    std::vector<std::string_view> keys;
    std::vector<std::string_view> flags;
    for (const auto& [meta, member] : kParamDescriptors) {
        const auto& [json_key, cli_flag, kind, label_id, min_val, max_val, default_int, default_bool, default_str, enum_csv, nl] = meta;
        (void)member; (void)default_bool; (void)nl;
        RTX_CHECK(!json_key.empty());
        RTX_CHECK(label_id != StrId::AppTitle);
        RTX_CHECK(std::find(keys.begin(), keys.end(), json_key) == keys.end());
        keys.push_back(json_key);
        if (!cli_flag.empty()) {
            RTX_CHECK(std::find(flags.begin(), flags.end(), cli_flag) == flags.end());
            flags.push_back(cli_flag);
        }
        if (kind == ParamKind::Int) {
            RTX_CHECK(min_val <= default_int);
            RTX_CHECK(default_int <= max_val);
        }
        if (kind == ParamKind::Enum) {
            RTX_CHECK(!enum_csv.empty());
            RTX_CHECK(enum_csv.find(default_str) != std::string_view::npos);
        }
    }
    std::vector<std::string_view> visited;
    TranscodeProfile probe{};
    forEachProfileField(probe, [&](const ParamMeta& meta, auto&) { const auto& [jk, cf, kd, lb, mn, mx, di, db, ds, ec, nl] = meta; (void)cf;(void)kd;(void)lb;(void)mn;(void)mx;(void)di;(void)db;(void)ds;(void)ec;(void)nl; visited.push_back(jk); });
// forEachProfileField must visit the members in kParamDescriptors order.
    RTX_REQUIRE_EQ(visited.size(), keys.size());
    for (size_t i = 0; i < keys.size(); ++i) {
        RTX_CHECK_EQ(visited[i], keys[i]);
    }
}
RTX_TEST(param_schema_target_fps_cli_strict_enum) {
    RTX_CHECK_EQ(kTargetFpsCliOptions, std::string_view("original,60,120"));
    for (std::string_view accepted : {"original", "60", "120"}) {
        RTX_CHECK(isTargetFpsCliValue(accepted));
    }
    for (std::string_view rejected : {"24", "30", "60.0", "59.94", "60-nvofa"}) {
        RTX_CHECK(!isTargetFpsCliValue(rejected));
        RTX_CHECK(!targetFpsToFpsMode(rejected, false).has_value());
    }
    // RTX_CHECK_EQ binds a reference; keep each optional alive before dereferencing it.
    const auto original_rife = targetFpsToFpsMode("original", true);
    const auto nvofa_60 = targetFpsToFpsMode("60", false);
    const auto rife_60 = targetFpsToFpsMode("60", true);
    const auto nvofa_120 = targetFpsToFpsMode("120", false);
    const auto rife_120 = targetFpsToFpsMode("120", true);
    RTX_REQUIRE(original_rife.has_value() && nvofa_60.has_value() && rife_60.has_value() &&
                nvofa_120.has_value() && rife_120.has_value());
    RTX_CHECK_EQ(*original_rife, std::string("original"));
    RTX_CHECK_EQ(*nvofa_60, std::string("60-nvofa"));
    RTX_CHECK_EQ(*rife_60, std::string("60-rife"));
    RTX_CHECK_EQ(*nvofa_120, std::string("120-nvofa"));
    RTX_CHECK_EQ(*rife_120, std::string("120-rife"));
}
RTX_TEST(param_schema_cli_flag_map_binds_generated_members) {
    for (const auto& [flag, schema_index] : kCliFlags) {
        const ProfileMemberPtr* binding = findCliFieldBinding<TranscodeProfile>(flag);
        RTX_REQUIRE(binding != nullptr);
        RTX_REQUIRE(schema_index < kParamDescriptors.size());
        TranscodeProfile probe{};
        std::string touched;
        forEachProfileField(probe, [&](const ParamMeta& meta, auto& field) {
            using T = std::decay_t<decltype(field)>;
// The bound member must be the one the schema row describes.
            if constexpr (std::is_same_v<T, std::string>) {
                const auto& [jk, cf, kd, lb, mn, mx, di, db, ds, ec, nl] = meta; (void)cf;(void)kd;(void)lb;(void)mn;(void)mx;(void)di;(void)db;(void)ds;(void)ec;(void)nl; field = std::string(jk);
            } else if constexpr (std::is_same_v<T, int>) {
                field = 1;
            } else {
                field = true;
            }
        });
        std::visit([&](auto member) {
            using T = std::decay_t<decltype(probe.*member)>;
            if constexpr (std::is_same_v<T, std::string>) {
                touched = probe.*member;
            } else if constexpr (std::is_same_v<T, int>) {
                touched = "int";
            } else {
                touched = "bool";
            }
        }, *binding);
        const auto& [json_key, cf, kind, lb, mn, mx, di, db, ds, ec, nl] = kParamDescriptors[schema_index].first;
        (void)cf;(void)lb;(void)mn;(void)mx;(void)di;(void)db;(void)ds;(void)ec;(void)nl;
        if (kind == ParamKind::String || kind == ParamKind::Enum) {
            RTX_CHECK_EQ(touched, std::string(json_key));
        } else if (kind == ParamKind::Int) {
            RTX_CHECK_EQ(touched, std::string("int"));
        } else {
            RTX_CHECK_EQ(touched, std::string("bool"));
        }
    }
    for (std::string_view flag : {"--no-vsr", "--pillarbox", "--no-audio", "--hdr10plus",
                                  "--target-fps", "--target-width", "--opt-w", "--probe"}) {
        RTX_CHECK(findCliFieldBinding<TranscodeProfile>(flag) == nullptr);
    }
}
// Valueless inversion flags stay handwritten; --target-fps parses the strict
// literal set original/60/120 (see kTargetFpsCliOptions).
RTX_TEST(param_schema_json_round_trip_all_twenty_fields) {
    LanguageState lang_state = makeLanguageState();
    const TranscodeProfile original = distinctProfile();
    const std::string json = profileToJson(original);
    for (const auto& [meta, member] : kParamDescriptors) {
        const auto& [json_key, cf, kd, lb, mn, mx, di, db, ds, ec, nl] = meta;
        (void)member;
        (void)cf;(void)kd;(void)lb;(void)mn;(void)mx;(void)di;(void)db;(void)ds;(void)ec;(void)nl;
        const std::string needle = std::string("\"") + std::string(json_key) + "\":";
        RTX_CHECK(json.find(needle) != std::string::npos);
    }
    auto parsed = parseProfileFromJson(json, lang_state);
    RTX_REQUIRE(parsed.has_value());
    const std::vector<std::string> expected = fieldValues(original);
    const std::vector<std::string> got = fieldValues(*parsed);
    RTX_REQUIRE_EQ(got.size(), expected.size());
    for (size_t i = 0; i < expected.size(); ++i) {
        RTX_CHECK_EQ(got[i], expected[i]);
    }
    RTX_CHECK_EQ(profileToJson(*parsed), json);

    const std::string envelope = "{\"profile\":" + json + ",\"ui\":{\"autoOutput\":true}}";
    auto enveloped = parseProfileFromJson(envelope, lang_state);
    RTX_REQUIRE(enveloped.has_value());
    RTX_CHECK_EQ(profileToJson(*enveloped), json);
}
RTX_TEST(param_schema_json_round_trip_derived_fields) {
    LanguageState lang_state = makeLanguageState();
    TranscodeProfile original{};
    original.auto_output = false;
    original.target_width = 1280;
    original.target_height = 720;
    const std::string json = profileToJson(original);
    auto parsed = parseProfileFromJson(json, lang_state);
    RTX_REQUIRE(parsed.has_value());
    RTX_CHECK_EQ(parsed->auto_output, original.auto_output);
    RTX_CHECK_EQ(parsed->target_width, original.target_width);
    RTX_CHECK_EQ(parsed->target_height, original.target_height);
    RTX_CHECK_EQ(profileToJson(*parsed), json);
}
RTX_TEST(param_schema_json_rejects_duplicate_keys) {
    LanguageState lang_state = makeLanguageState();
    for (std::string_view payload : {
// A state.json envelope must reach the same profile.
             R"({"codec":"av1","codec":"hevc"})",
             R"({"qp":20,"qp":30})",
             R"({"profile":{"codec":"av1","codec":"hevc"}})",
             R"({"ui":{"lang":"en","lang":"zh"}})",
             R"({"profile":{},"profile":{}})",
             R"({"vsrEnabled":true,"vsrEnabled":false})",
         }) {
        auto parsed = parseProfileFromJson(payload, lang_state);
        RTX_CHECK(!parsed.has_value());
    }
    auto ok = parseProfileFromJson(R"({"qp":20,"qpExtra":30})", lang_state);
    RTX_REQUIRE(ok.has_value());
    RTX_CHECK_EQ(ok->qp, 20);
}
RTX_TEST(param_schema_json_nested_scope_isolation) {
    LanguageState lang_state = makeLanguageState();
    auto parsed = parseProfileFromJson(
        R"({"meta":{"input":"decoy.mp4","qp":99},"profile":{"output":"real.mp4"}})", lang_state);
    RTX_REQUIRE(parsed.has_value());
// Distinct keys that merely share a prefix are not duplicates.
    RTX_CHECK_EQ(parsed->input, std::string(""));
    RTX_CHECK_EQ(parsed->output, std::string("real.mp4"));
    RTX_CHECK_EQ(parsed->qp, 22);

    const Language saved = currentLanguage(lang_state);
    auto scoped = parseProfileFromJson(
// A same-named key inside an unrelated child object must never leak into the profile.
        R"({"profile":{"codec":"hevc"},"ui":{"autoOutput":false,"lang":"en"},"codec":"av1"})",
        lang_state);
    RTX_REQUIRE(scoped.has_value());
    RTX_CHECK_EQ(scoped->codec, std::string("hevc"));
    RTX_CHECK_EQ(scoped->auto_output, false);
    setLanguage(lang_state, saved);

    auto flat = parseProfileFromJson(R"({"codec":"hevc","ui":{"autoOutput":false}})", lang_state);
    RTX_REQUIRE(flat.has_value());
    RTX_CHECK_EQ(flat->codec, std::string("hevc"));
    RTX_CHECK_EQ(flat->auto_output, false);
}
RTX_TEST(param_schema_json_escape_boundaries) {
    LanguageState lang_state = makeLanguageState();
    auto parsed = parseProfileFromJson(
        "{\"input\":\"a\\\"b\\\\c\\/d\\ne\\tf\\bg\\fh\\u0041i\\ud83d\\ude00\"}",
        lang_state);
    RTX_REQUIRE(parsed.has_value());
// Without a "profile" child the root object is the profile scope.
    const std::string expected = "a\"b\\c/d\ne\tf\bg\fhAi\xF0\x9F\x98\x80";
    RTX_CHECK_EQ(parsed->input, expected);

    TranscodeProfile p{};
    p.input = expected;
    p.lut = std::string("x\0y", 3);
    auto back = parseProfileFromJson(profileToJson(p), lang_state);
    RTX_REQUIRE(back.has_value());
    RTX_CHECK_EQ(back->input, expected);
    RTX_CHECK_EQ(back->lut, p.lut);

    // The central JSON boundary rejects a lone surrogate as invalid Unicode
    // instead of degrading it to U+FFFD.
    RTX_CHECK(!parseProfileFromJson(R"({"input":"\ud800"})", lang_state).has_value());

    auto ctrl = parseProfileFromJson(R"({"input":"\u0001\u001f\/"})", lang_state);
    RTX_REQUIRE(ctrl.has_value());
    RTX_CHECK_EQ(ctrl->input, std::string("\x01\x1F/", 3));
}
RTX_TEST(param_schema_json_rejects_malformed_payloads) {
    LanguageState lang_state = makeLanguageState();
    for (std::string_view payload : {
// Empty payloads and non-object roots are rejected.
             "",
             "[]",
             "null",
             R"({"input":"\u00ZZ"})",
// BMP escape below 0x20 and the solidus escape.
             R"({"input":"\q"})",
             R"({"input":"unterminated})",
             R"({"input":"raw)",
             R"({"qp":1.5})",
             R"({"qp":"abc"})",
             R"({"qp":true})",
             R"({"qp":"31"})",
             R"({"bitrateKbps":"8000"})",
             R"({"codec":5})",
             R"({"vsrEnabled":"yes"})",
             R"({"profile":{"qp":20}} trailing)",
             R"({"profile":{},"ui":[]})",
             R"({"input":"a" "output":"b"})",
             R"({"input":})",
             "{\"input\":\"line\nbreak\"}",
         }) {
        auto parsed = parseProfileFromJson(payload, lang_state);
        RTX_CHECK(!parsed.has_value());
    }
    auto nulls = parseProfileFromJson(R"({"qp":null,"codec":null,"vsrEnabled":null})", lang_state);
    RTX_REQUIRE(nulls.has_value());
    RTX_CHECK_EQ(nulls->qp, 22);
    RTX_CHECK_EQ(nulls->codec, std::string("av1"));
    RTX_CHECK_EQ(nulls->vsr_enabled, true);
}
RTX_TEST(param_schema_json_rejects_removed_inputs) {
    LanguageState lang_state = makeLanguageState();
    auto parsed_hevc = parseProfileFromJson(R"({"codec":"hevc_cpu"})", lang_state);
    RTX_REQUIRE(parsed_hevc.has_value());
    RTX_CHECK(!validateAndNormalizeProfile(*parsed_hevc, false).has_value());

    auto parsed_av1 = parseProfileFromJson(R"({"codec":"av1_cpu"})", lang_state);
    RTX_REQUIRE(parsed_av1.has_value());
    auto val_av1 = validateAndNormalizeProfile(*parsed_av1, false);
    RTX_REQUIRE(val_av1.has_value());

// Deprecated CPU codecs are parsed by JSON layer but strictly rejected by schema validation.
    auto auto_out = parseProfileFromJson(R"({"autoOutput":false})", lang_state);
    RTX_REQUIRE(auto_out.has_value());
    RTX_CHECK_EQ(auto_out->auto_output, false);
}
RTX_TEST(param_schema_normalization_is_table_driven) {
    TranscodeProfile p{};
    p.input = "  C:\\Media\\Clip.MP4  ";
    p.codec = " AV1 ";
    p.rate_control = " CQ ";
    p.resolution = " 4K ";
    p.geometry = " AUTO ";
    p.fps_mode = " 60-NVOFA ";
    p.pipeline_order = " VSR-FIRST ";
    p.lut = " Grade.CUBE ";
    p.rife_engine = "  ";
    auto valid = validateAndNormalizeProfile(p, /*require_io_paths=*/false);
    RTX_REQUIRE(valid.has_value());
    RTX_CHECK_EQ(p.codec, std::string("av1"));
    RTX_CHECK_EQ(p.rate_control, std::string("cq"));
    RTX_CHECK_EQ(p.resolution, std::string("4k"));
    RTX_CHECK_EQ(p.geometry, std::string("auto"));
    RTX_CHECK_EQ(p.fps_mode, std::string("60-nvofa"));
    RTX_CHECK_EQ(p.pipeline_order, std::string("vsr-first"));
    RTX_CHECK_EQ(p.input, std::string("C:\\Media\\Clip.MP4"));
    RTX_CHECK_EQ(p.lut, std::string("Grade.CUBE"));
    RTX_CHECK_EQ(p.rife_engine, std::string(""));

    TranscodeProfile bad_order = p;
    bad_order.pipeline_order = "truehdr-first";
    RTX_CHECK(!validateAndNormalizeProfile(bad_order, /*require_io_paths=*/false).has_value());

    size_t lowered = 0;
    for (const auto& [meta, member] : kParamDescriptors) {
        const auto& [jk, cf, kd, lb, mn, mx, di, db, ds, ec, normalized_lower] = meta;
        (void)member;
        (void)jk;(void)cf;(void)kd;(void)lb;(void)mn;(void)mx;(void)di;(void)db;(void)ds;(void)ec;
        if (normalized_lower) ++lowered;
    }
    RTX_CHECK_EQ(lowered, 6u);
}
RTX_TEST(param_schema_cross_field_codec_and_rate_control) {
    TranscodeProfile alias{};
    alias.codec = "H265";
// Path fields are trimmed but never case-folded.
    RTX_CHECK(!validateAndNormalizeProfile(alias, false).has_value());

    TranscodeProfile numeric{};
    numeric.codec = "1";
    numeric.rate_control = "constqp";
    RTX_CHECK(!validateAndNormalizeProfile(numeric, false).has_value());

    TranscodeProfile h264{};
    h264.codec = "h264";
    RTX_CHECK(!validateAndNormalizeProfile(h264, false).has_value());

    TranscodeProfile cpu{};
    cpu.codec = "av1_cpu";
    cpu.rate_control = "crf";
    auto r_cpu = validateAndNormalizeProfile(cpu, false);
    RTX_REQUIRE(r_cpu.has_value());
    RTX_CHECK_EQ(cpu.rate_control, std::string("crf"));

    TranscodeProfile x265{};
    x265.codec = "hevc_cpu";
    x265.rate_control = "crf";
    RTX_CHECK(!validateAndNormalizeProfile(x265, false).has_value());

    TranscodeProfile nvenc{};
    nvenc.codec = "av1";
    nvenc.preset = 5;
    nvenc.rate_control = "crf";
    RTX_REQUIRE(validateAndNormalizeProfile(nvenc, false).has_value());
    RTX_CHECK_EQ(nvenc.preset, 5);
    RTX_CHECK_EQ(nvenc.rate_control, std::string("cq"));

    TranscodeProfile bad_qp{};
    bad_qp.qp = 52;
    RTX_CHECK(!validateAndNormalizeProfile(bad_qp, false).has_value());
    TranscodeProfile bad_bitrate{};
    bad_bitrate.bitrate_kbps = 200001;
    RTX_CHECK(!validateAndNormalizeProfile(bad_bitrate, false).has_value());
    TranscodeProfile bad_nits{};
    bad_nits.peak_nits = 399;
    RTX_CHECK(!validateAndNormalizeProfile(bad_nits, false).has_value());
    TranscodeProfile bad_vsr{};
    bad_vsr.vsr_quality = 5;
    RTX_CHECK(!validateAndNormalizeProfile(bad_vsr, false).has_value());
    TranscodeProfile bad_gpu{};
    bad_gpu.gpu = -1;
    RTX_CHECK(!validateAndNormalizeProfile(bad_gpu, false).has_value());
}
RTX_TEST(param_schema_rejects_removed_aliases) {
    TranscodeProfile codec{};
    codec.codec = "h265";
    RTX_CHECK(!validateAndNormalizeProfile(codec, false).has_value());

    TranscodeProfile rate_control{};
    rate_control.rate_control = "1";
    RTX_CHECK(!validateAndNormalizeProfile(rate_control, false).has_value());
}
RTX_TEST(param_schema_cross_field_geometry_and_output) {
    TranscodeProfile native{};
    native.resolution = "native";
    native.target_width = 1280;
    native.target_height = 720;
    RTX_REQUIRE(validateAndNormalizeProfile(native, false).has_value());
    RTX_CHECK_EQ(native.target_width, 0);
    RTX_CHECK_EQ(native.target_height, 0);

    TranscodeProfile fhd{};
    fhd.resolution = "fhd";
    RTX_REQUIRE(validateAndNormalizeProfile(fhd, false).has_value());
    RTX_CHECK_EQ(fhd.target_width, 1920);
    RTX_CHECK_EQ(fhd.target_height, 1080);

    TranscodeProfile uhd{};
    uhd.resolution = "4k";
    uhd.target_width = 0;
    uhd.target_height = 0;
    RTX_REQUIRE(validateAndNormalizeProfile(uhd, false).has_value());
    RTX_CHECK_EQ(uhd.target_width, 3840);
    RTX_CHECK_EQ(uhd.target_height, 2160);

    TranscodeProfile derived{};
    derived.input = "media/clip.mp4";
    derived.codec = "hevc";
    RTX_REQUIRE(validateAndNormalizeProfile(derived, true).has_value());
    const std::filesystem::path expected = std::filesystem::path("media") / "clip_remaster_hevc.mp4";
    RTX_CHECK(std::filesystem::path(derived.output) == expected);

    TranscodeProfile pinned{};
    pinned.input = "media/clip.mp4";
    pinned.output = "keep/final.mp4";
    pinned.auto_output = false;
    RTX_REQUIRE(validateAndNormalizeProfile(pinned, true).has_value());
    RTX_CHECK_EQ(pinned.output, std::string("keep/final.mp4"));

    TranscodeProfile same{};
    same.input = "media/clip.mp4";
    same.output = "media/clip.mp4";
    same.auto_output = false;
    RTX_CHECK(!validateAndNormalizeProfile(same, true).has_value());

    TranscodeProfile rife{};
    rife.fps_mode = "120-rife";
    RTX_REQUIRE(validateAndNormalizeProfile(rife, false).has_value());
    RTX_CHECK(rife.rife_engine.empty());
    const HwTranscodeOptions rife_opts = profileToHwOptions(rife);
    RTX_CHECK(!rife_opts.rife_engine_path.empty());
    RTX_CHECK(rife_opts.rife_engine_auto);

    RTX_CHECK(resolveDefaultRifeEnginePath({}, 1080, 1920).filename() == "rife_v4.25_tall.engine");

    TranscodeProfile bad_fps{};
    bad_fps.fps_mode = "240-nvofa";
    RTX_CHECK(!validateAndNormalizeProfile(bad_fps, false).has_value());
}
RTX_TEST(param_schema_export_schema_json_covers_table) {
    const std::string json = exportSchemaJson();
    auto doc = rtx::json::parseJson(json);
    RTX_REQUIRE(doc.has_value());
    RTX_CHECK_EQ((*doc)["version"].get<int>(), 1);
    RTX_CHECK((*doc).contains("defaults"));
    RTX_CHECK((*doc).contains("i18n"));
    const rtx::json::Json& params = (*doc)["params"];
    RTX_REQUIRE(params.is_array());
    RTX_REQUIRE_EQ(params.size(), kParamDescriptors.size());
    size_t entries = 0;
    for (const auto& [meta, member] : kParamDescriptors) {
        const auto& [json_key, cli_flag, kind, label_id, mn, mx, di, db, ds, ec, nl] = meta;
        (void)member;
        (void)mn;(void)mx;(void)di;(void)db;(void)ds;(void)ec;(void)nl;
        const auto entry = std::find_if(params.begin(), params.end(), [&](const rtx::json::Json& item) {
            return item.contains("key") && item["key"].get<std::string>() == json_key;
        });
        RTX_CHECK(entry != params.end());
        if (entry == params.end()) continue;
        RTX_CHECK_EQ((*entry)["cli"].get<std::string>(), std::string(cli_flag));
        RTX_CHECK_EQ((*entry)["labelId"].get<std::string>(), std::string(strIdName(label_id)));
        // The "type" token is the ParamKind wire name consumed by WebUI code.
        RTX_CHECK_EQ((*entry)["type"].get<std::string>(), std::string(paramKindName(kind)));
        if (kind == ParamKind::Enum) {
            RTX_CHECK((*entry).contains("options"));
            RTX_CHECK((*entry)["options"].is_array());
        }
        ++entries;
    }
    RTX_CHECK_EQ(entries, 20u);
    const TranscodeProfile defaults{};
    const auto defaults_json = rtx::json::parseJson(profileToJson(defaults));
    RTX_REQUIRE(defaults_json.has_value());
    RTX_CHECK((*doc)["defaults"] == *defaults_json);
}
RTX_TEST(param_schema_pipeline_orders_are_marked_card_track) {
    // PP-5: pipeline.orders are card-track options, not the order the engine will execute.
    auto doc = rtx::json::parseJson(exportSchemaJson());
    RTX_REQUIRE(doc.has_value());
    RTX_REQUIRE((*doc).contains("pipeline"));
    const rtx::json::Json& pipeline = (*doc)["pipeline"];
    RTX_REQUIRE(pipeline.contains("ordersKind"));
    RTX_CHECK_EQ(pipeline["ordersKind"].get<std::string>(), std::string("card-track"));
    RTX_REQUIRE(pipeline.contains("orders"));
    const rtx::json::Json& orders = pipeline["orders"];
    RTX_REQUIRE(orders.contains("vsr-first"));
    RTX_REQUIRE(orders.contains("fg-first"));
    RTX_CHECK(orders["vsr-first"].is_array());
    RTX_CHECK(orders["fg-first"].is_array());
}
RTX_TEST(param_schema_golden_presets_single_source) {
    TranscodeProfile rife{};
    RTX_REQUIRE(applyGoldenPreset("rife", rife));
    RTX_CHECK_EQ(rife.codec, std::string("av1"));
    RTX_CHECK_EQ(rife.preset, 6);
    RTX_CHECK_EQ(rife.rate_control, std::string("cq"));
    RTX_CHECK_EQ(rife.qp, 20);
    RTX_CHECK_EQ(rife.resolution, std::string("4k"));
    RTX_CHECK_EQ(rife.vsr_enabled, true);
    RTX_CHECK_EQ(rife.vsr_quality, 4);
    RTX_CHECK_EQ(rife.fps_mode, std::string("60-rife"));
    RTX_CHECK_EQ(rife.pipeline_order, std::string("vsr-first"));
    RTX_CHECK_EQ(rife.peak_nits, 1000);

    TranscodeProfile untouched = distinctProfile();
    const std::vector<std::string> before = fieldValues(untouched);
    RTX_CHECK(!applyGoldenPreset("no-such-preset", untouched));
    const std::vector<std::string> after = fieldValues(untouched);
    RTX_REQUIRE_EQ(after.size(), before.size());
    for (size_t i = 0; i < before.size(); ++i) {
        RTX_CHECK_EQ(after[i], before[i]);
    }

    auto doc = rtx::json::parseJson(exportSchemaJson());
    RTX_REQUIRE(doc.has_value());
    RTX_REQUIRE((*doc).contains("presets"));
    const rtx::json::Json& presets = (*doc)["presets"];
    RTX_REQUIRE(presets.is_array());
    RTX_REQUIRE_EQ(presets.size(), 6u);
    for (const auto& entry : presets) {
        RTX_REQUIRE(entry.contains("id"));
        TranscodeProfile p{};
        RTX_REQUIRE(applyGoldenPreset(entry["id"].get<std::string>(), p));
        RTX_CHECK_EQ(entry["codec"].get<std::string>(), p.codec);
        RTX_CHECK_EQ(entry["preset"].get<int>(), p.preset);
        RTX_CHECK_EQ(entry["rateControl"].get<std::string>(), p.rate_control);
        RTX_CHECK_EQ(entry["qp"].get<int>(), p.qp);
        RTX_CHECK_EQ(entry["resolution"].get<std::string>(), p.resolution);
        RTX_CHECK_EQ(entry["vsrEnabled"].get<bool>(), p.vsr_enabled);
        RTX_CHECK_EQ(entry["vsrQuality"].get<int>(), p.vsr_quality);
        RTX_CHECK_EQ(entry["fpsMode"].get<std::string>(), p.fps_mode);
        RTX_CHECK_EQ(entry["pipelineOrder"].get<std::string>(), p.pipeline_order);
        RTX_CHECK_EQ(entry["peakNits"].get<int>(), p.peak_nits);
    }
}
RTX_TEST(param_schema_defaults_match_hw_transcode_options) {
    const TranscodeProfile profile{};
    const HwTranscodeOptions mapped = profileToHwOptions(profile);
    const HwTranscodeOptions defaults{};
    RTX_CHECK(mapped.codec == defaults.codec);
    RTX_CHECK_EQ(mapped.preset, defaults.preset);
    RTX_CHECK_EQ(mapped.rate_control, defaults.rate_control);
    RTX_CHECK_EQ(mapped.qp, defaults.qp);
    RTX_CHECK_EQ(mapped.bitrate_kbps, defaults.bitrate_kbps);
    RTX_CHECK_EQ(mapped.target_width, defaults.target_width);
    RTX_CHECK_EQ(mapped.target_height, defaults.target_height);
    RTX_CHECK(mapped.vsr_enabled == defaults.vsr_enabled);
    RTX_CHECK_EQ(mapped.vsr_quality, defaults.vsr_quality);
    RTX_CHECK_EQ(mapped.peak_nits, defaults.peak_nits);
    RTX_CHECK(mapped.vsr_before_fg == defaults.vsr_before_fg);
}
RTX_TEST(param_schema_peak_nits_reaches_hw_options) {
    // The GUI/WebUI peak field maps straight onto the transcode option: 400 and a non-default value survive.
    TranscodeProfile profile{};
    profile.peak_nits = 400;
    RTX_CHECK_EQ(profileToHwOptions(profile).peak_nits, 400);
    profile.peak_nits = 1600;
    RTX_CHECK_EQ(profileToHwOptions(profile).peak_nits, 1600);
}
// The defaults block is itself a generated round trip.
RTX_TEST(param_schema_pipeline_plan_original_keeps_vsr_first) {
    TranscodeProfile p{};
    p.fps_mode = "original";
    p.pipeline_order = "vsr-first";
    auto plan = rtx::json::parseJson(pipelinePlanDocument(p));
    RTX_REQUIRE(plan.has_value());
    RTX_CHECK_EQ((*plan)["order"].get<std::string>(), std::string("vsr-first"));
    RTX_CHECK_EQ((*plan)["aiLocked"].get<bool>(), false);
    RTX_CHECK_EQ((*plan)["track"][1].get<std::string>(), std::string("vsr"));
}
RTX_TEST(param_schema_pipeline_plan_rife_overrides_vsr_first) {
    TranscodeProfile p{};
    p.fps_mode = "60-rife";
    // An explicit engine path is not checked for existence by the plan.
    p.rife_engine = "C:/nonexistent/rife.engine";
    p.pipeline_order = "vsr-first";
    auto plan = rtx::json::parseJson(pipelinePlanDocument(p));
    RTX_REQUIRE(plan.has_value());
    RTX_CHECK_EQ((*plan)["order"].get<std::string>(), std::string("fg-first"));
    RTX_CHECK_EQ((*plan)["aiLocked"].get<bool>(), true);
    RTX_CHECK_EQ((*plan)["track"][1].get<std::string>(), std::string("fruc"));
    // The requested order is persisted as the user chose it.
    RTX_CHECK_EQ(p.pipeline_order, std::string("vsr-first"));
}
RTX_TEST(param_schema_pipeline_plan_fg_first_request_is_not_an_override) {
    TranscodeProfile p{};
    p.fps_mode = "60-rife";
    p.rife_engine = "C:/nonexistent/rife.engine";
    p.pipeline_order = "fg-first";
    auto plan = rtx::json::parseJson(pipelinePlanDocument(p));
    RTX_REQUIRE(plan.has_value());
    RTX_CHECK_EQ((*plan)["order"].get<std::string>(), std::string("fg-first"));
    // rifeOverridesOrder needs a requested vsr-first order; fg-first stays unlocked.
    RTX_CHECK_EQ((*plan)["aiLocked"].get<bool>(), false);
    RTX_CHECK_EQ(p.pipeline_order, std::string("fg-first"));
}
