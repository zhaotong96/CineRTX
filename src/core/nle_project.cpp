// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors
//
// Phase 11.3-R：统一 NLE 核心工程实现。
// 以纯函数 + 6 支 std::variant 代数和实现全部 7 类可逆编辑操作与 Undo/Redo，
// 以零尾逗号（严格 RFC 8259）输出 JSON，并以无异常 Result<T> 链路解析。

#include "rtx/nle_project.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>
#include <ranges>
#include <utility>

#include "rtx/json.h"

namespace rtx {
namespace {

void pushUndo(EditStacks& history, NleEditDelta delta) {
    auto& [undo_stack, redo_stack] = history;
    redo_stack.clear();
    undo_stack.push_back(std::move(delta));
    while (undo_stack.size() > kNleUndoCapacity) {
        undo_stack.pop_front();
    }
}

[[nodiscard]] bool validLane(int lane) noexcept {
    return lane >= 0 && lane < static_cast<int>(kNleTrackCount);
}

[[nodiscard]] bool validLaneStack(const std::array<int8_t, kNleTrackCount>& stack) noexcept {
    std::array<bool, kNleTrackCount> seen{};
    for (int8_t v : stack) {
        if (v < 0 || v >= static_cast<int8_t>(kNleTrackCount)) return false;
        if (seen[static_cast<std::size_t>(v)]) return false;
        seen[static_cast<std::size_t>(v)] = true;
    }
    return true;
}

template <class... Ts> struct Overloaded : Ts... { using Ts::operator()...; };

Result<void> applyDelta(NleProject& project, const NleEditDelta& delta, bool invert) {
    return std::visit(Overloaded{
        [&](const std::pair<bool, TimelineClip>& op) -> Result<void> {
            const auto& [is_delete, clip_copy] = op;
            const auto& [cc_id, cc_aid, cc_nm, cc_ln, cc_st, cc_in, cc_out, cc_g] = clip_copy;
            (void)cc_nm;(void)cc_ln;(void)cc_st;(void)cc_in;(void)cc_out;(void)cc_g;
            if (invert ? !is_delete : is_delete) {
                if (std::erase_if(project.clips, [&](const TimelineClip& c) { return nleClipId(c) == cc_id; }) == 0) {
                    return err(ErrorCode::NotFound, "nle: clip not found for delete");
                }
                if (project.selected_clip_id == cc_id) project.selected_clip_id = 0;
            } else {
                if (!project.asset(cc_aid)) return err(ErrorCode::InvalidArgument, "nle: asset not registered for clip");
                if (!project.clip(cc_id)) project.clips.push_back(clip_copy);
            }
            return {};
        },
        [&](const std::tuple<uint64_t, std::pair<int64_t, int64_t>, std::pair<int64_t, int64_t>>& op) -> Result<void> {
            const auto& [clip_id, old_io, new_io] = op;
            auto* target = project.clip(clip_id);
            if (!target) return err(ErrorCode::NotFound, "nle: clip not found for trim");
            auto& [tid, taid, tnm, tln, tst, tin, tout, tg] = *target;
            (void)tid;(void)taid;(void)tnm;(void)tln;(void)tst;(void)tg;
            std::tie(tin, tout) = invert ? old_io : new_io;
            return {};
        },
        [&](const std::tuple<uint64_t, uint64_t, int64_t, int64_t>& op) -> Result<void> {
            const auto& [kept_id, created_id, split_at, old_out] = op;
            auto* left = project.clip(kept_id);
            if (!left) return err(ErrorCode::NotFound, "nle: clip not found for split");
            if (invert) {
                std::erase_if(project.clips, [&](const TimelineClip& c) { return nleClipId(c) == created_id; });
                auto& [lid, laid, lnm, lln, lst, lin, lout, lg] = *project.clip(kept_id);
                (void)lid;(void)laid;(void)lnm;(void)lln;(void)lst;(void)lin;(void)lg;
                lout = old_out;
                if (project.selected_clip_id == created_id) project.selected_clip_id = kept_id;
            } else {
                auto& [lid, laid, lnm, lln, lst, lin, lout, lg] = *left;
                (void)lid;(void)laid;(void)lnm;(void)lln;(void)lg;
                const int64_t split_src = lin + (split_at - lst);
                TimelineClip right = *left;
                auto& [rid, raid, rnm, rln, rst, rin, rout, rg] = right;
                (void)raid;(void)rnm;(void)rln;(void)rg;
                rid = created_id;
                rst = split_at;
                rin = split_src;
                rout = old_out;
                lout = split_src;
                project.clips.push_back(std::move(right));
            }
            return {};
        },
        [&](const std::tuple<uint64_t, std::pair<int, int64_t>, std::pair<int, int64_t>>& op) -> Result<void> {
            const auto& [clip_id, old_pos, new_pos] = op;
            auto* target = project.clip(clip_id);
            if (!target) return err(ErrorCode::NotFound, "nle: clip not found for move");
            auto& [tid, taid, tnm, tln, tst, tin, tout, tg] = *target;
            (void)tid;(void)taid;(void)tnm;(void)tin;(void)tout;(void)tg;
            std::tie(tln, tst) = invert ? old_pos : new_pos;
            return {};
        },
        [&](const std::pair<std::array<int8_t, kNleTrackCount>, std::array<int8_t, kNleTrackCount>>& op) -> Result<void> {
            const auto& [old_stack, new_stack] = op;
            project.lane_stack = invert ? old_stack : new_stack;
            return {};
        },
        [&](const std::tuple<uint64_t, NleMediaAsset, NleMediaAsset>& op) -> Result<void> {
            const auto& [asset_id, prev_asset, verified_asset] = op;
            auto* target = project.asset(asset_id);
            if (!target) return err(ErrorCode::NotFound, "nle: asset not found for relink");
            *target = invert ? prev_asset : verified_asset;
            return {};
        },
    }, delta);
}

const rtx::json::Json* findMember(const rtx::json::Json& object, std::string_view key) {
    const auto it = object.find(key);
    return it == object.end() ? nullptr : &*it;
}

// Integer members keep the historical contract: a missing or null member
// falls back, a JSON integer is accepted, and anything else is malformed.
Result<int64_t> memberInt64(const rtx::json::Json& value) {
    if (value.is_number_unsigned()) {
        const uint64_t raw = value.get<uint64_t>();
        if (raw > static_cast<uint64_t>(std::numeric_limits<int64_t>::max())) {
            return err(ErrorCode::InvalidArgument, "nle: JSON integer exceeds int64 range");
        }
        return static_cast<int64_t>(raw);
    }
    if (value.is_number_integer()) return value.get<int64_t>();
    return err(ErrorCode::InvalidArgument, "nle: malformed integer in JSON member");
}
Result<int64_t> memberInt64(const rtx::json::Json& object, std::string_view key, int64_t fallback) {
    const rtx::json::Json* member = findMember(object, key);
    if (member == nullptr || member->is_null()) return fallback;
    return memberInt64(*member);
}
Result<int> memberInt(const rtx::json::Json& object, std::string_view key, int fallback) {
    auto value = memberInt64(object, key, fallback);
    if (!value.has_value()) return std::unexpected(value.error());
    return static_cast<int>(*value);
}
Result<double> memberDouble(const rtx::json::Json& object, std::string_view key, double fallback) {
    const rtx::json::Json* member = findMember(object, key);
    if (member == nullptr || member->is_null()) return fallback;
    if (member->is_number()) return member->get<double>();
    return err(ErrorCode::InvalidArgument, std::format("nle: malformed float in JSON key \"{}\"", key));
}
Result<bool> memberBool(const rtx::json::Json& object, std::string_view key, bool fallback) {
    const rtx::json::Json* member = findMember(object, key);
    if (member == nullptr) return fallback;
    if (member->is_boolean()) return member->get<bool>();
    return err(ErrorCode::InvalidArgument, std::format("nle: expected boolean for JSON key \"{}\"", key));
}
Result<std::string> memberString(const rtx::json::Json& object, std::string_view key) {
    const rtx::json::Json* member = findMember(object, key);
    if (member == nullptr || member->is_null()) return std::string{};
    if (!member->is_string()) {
        return err(ErrorCode::InvalidArgument, std::format("nle: expected string for JSON key \"{}\"", key));
    }
    return member->get<std::string>();
}
Result<const rtx::json::Json*> memberArray(const rtx::json::Json& object, std::string_view key) {
    const rtx::json::Json* member = findMember(object, key);
    if (member == nullptr) return static_cast<const rtx::json::Json*>(nullptr);
    if (!member->is_array()) {
        return err(ErrorCode::InvalidArgument, std::format("nle: expected array for JSON key \"{}\"", key));
    }
    return member;
}

}  // namespace

int64_t NleProject::timelineDurationFlicks() const noexcept {
    int64_t max_end = 0;
    for (const auto& c : clips) {
        const auto& [cid, caid, cnm, cln, cst, cin, cout, cg] = c; (void)cid;(void)caid;(void)cnm;(void)cln;(void)cin;(void)cout;(void)cg; max_end = std::max(max_end, cst + nleClipDuration(c));
    }
    return max_end;
}

std::string NleProject::toJson() const {
    rtx::json::Json doc = rtx::json::Json::object();
    doc["version"] = 1;
    doc["nextId"] = next_id;
    doc["playheadFlicks"] = playhead_flicks;
    doc["markInFlicks"] = mark_in_flicks;
    doc["markOutFlicks"] = mark_out_flicks;
    doc["selectedClipId"] = selected_clip_id;

    rtx::json::Json lane_array = rtx::json::Json::array();
    for (const int8_t lane : lane_stack) {
        lane_array.push_back(static_cast<int>(lane));
    }
    doc["laneStack"] = std::move(lane_array);

    rtx::json::Json asset_array = rtx::json::Json::array();
    for (const auto& [a_id, a_uuid, a_name, a_path, a_dur, a_w, a_h, a_off] : assets) {
        rtx::json::Json item = rtx::json::Json::object();
        item["id"] = a_id;
        item["uuid"] = a_uuid;
        item["name"] = a_name;
        item["path"] = a_path;
        item["durationFlicks"] = a_dur;
        item["width"] = a_w;
        item["height"] = a_h;
        item["offline"] = a_off;
        asset_array.push_back(std::move(item));
    }
    doc["assets"] = std::move(asset_array);

    rtx::json::Json clip_array = rtx::json::Json::array();
    for (const auto& [c_id, c_aid, c_name, c_lane, c_st, c_in, c_out, c_gain] : clips) {
        rtx::json::Json item = rtx::json::Json::object();
        item["id"] = c_id;
        item["assetId"] = c_aid;
        item["name"] = c_name;
        item["lane"] = c_lane;
        item["startFlicks"] = c_st;
        item["inFlicks"] = c_in;
        item["outFlicks"] = c_out;
        // Gain is a float; the historical format printed six decimals, so
        // round the double to keep the persisted value identical.
        item["gain"] = std::round(static_cast<double>(c_gain) * 1e6) / 1e6;
        clip_array.push_back(std::move(item));
    }
    doc["clips"] = std::move(clip_array);

    const auto dumped = rtx::json::dumpJson(doc);
    // The boundary rejects invalid UTF-8 instead of emitting a broken
    // document; this API has no error channel, so callers get an empty
    // string (fromJson("") surfaces the failure) rather than invalid JSON.
    if (!dumped.has_value()) return {};
    return *dumped + "\n";
}

Result<NleProject> NleProject::fromJson(std::string_view json_text) {
    auto parsed = rtx::json::parseJson(json_text);
    if (!parsed.has_value()) return std::unexpected(parsed.error());
    const rtx::json::Json& root = *parsed;
    if (!root.is_object()) {
        return err(ErrorCode::InvalidArgument, "nle: root JSON value must be an object");
    }

    NleProject project{};
    if (auto v = memberInt64(root, "nextId", 1); v.has_value()) {
        if (*v <= 0) return err(ErrorCode::InvalidArgument, "nle: nextId must be positive");
        project.next_id = static_cast<uint64_t>(*v);
    } else {
        return std::unexpected(v.error());
    }
    if (auto v = memberInt64(root, "playheadFlicks", 0); v.has_value()) {
        project.playhead_flicks = std::max<int64_t>(0, *v);
    } else {
        return std::unexpected(v.error());
    }
    if (auto v = memberInt64(root, "markInFlicks", -1); v.has_value()) {
        project.mark_in_flicks = *v;
    } else {
        return std::unexpected(v.error());
    }
    if (auto v = memberInt64(root, "markOutFlicks", -1); v.has_value()) {
        project.mark_out_flicks = *v;
    } else {
        return std::unexpected(v.error());
    }
    if (auto v = memberInt64(root, "selectedClipId", 0); v.has_value()) {
        project.selected_clip_id = *v > 0 ? static_cast<uint64_t>(*v) : 0;
    } else {
        return std::unexpected(v.error());
    }

    if (findMember(root, "laneStack") != nullptr) {
        auto arr = memberArray(root, "laneStack");
        if (!arr.has_value()) return std::unexpected(arr.error());
        const rtx::json::Json& lanes = **arr;
        if (lanes.size() != kNleTrackCount) {
            return err(ErrorCode::InvalidArgument, "nle: laneStack must have 4 elements");
        }
        std::array<int8_t, kNleTrackCount> parsed_stack{};
        for (std::size_t i = 0; i < kNleTrackCount; ++i) {
            auto val = memberInt64(lanes[i]);
            if (!val.has_value()) {
                return err(ErrorCode::InvalidArgument, "nle: invalid integer token in laneStack");
            }
            parsed_stack[i] = static_cast<int8_t>(*val);
        }
        if (!validLaneStack(parsed_stack)) {
            return err(ErrorCode::InvalidArgument, "nle: laneStack must be a permutation of 0..3");
        }
        project.lane_stack = parsed_stack;
    }

    if (findMember(root, "assets") != nullptr) {
        auto arr = memberArray(root, "assets");
        if (!arr.has_value()) return std::unexpected(arr.error());
        const rtx::json::Json& items = **arr;
        project.assets.reserve(items.size());
        for (const rtx::json::Json& obj : items) {
            if (!obj.is_object()) {
                return err(ErrorCode::InvalidArgument, "nle: asset entry must be an object");
            }
            auto id = memberInt64(obj, "id", 0);
            if (!id.has_value()) return std::unexpected(id.error());
            if (*id <= 0) return err(ErrorCode::InvalidArgument, "nle: asset id must be positive");
            auto uuid = memberString(obj, "uuid");
            if (!uuid.has_value()) return std::unexpected(uuid.error());
            auto name = memberString(obj, "name");
            if (!name.has_value()) return std::unexpected(name.error());
            auto path = memberString(obj, "path");
            if (!path.has_value()) return std::unexpected(path.error());
            auto dur = memberInt64(obj, "durationFlicks", 0);
            if (!dur.has_value()) return std::unexpected(dur.error());
            if (*dur < 0) return err(ErrorCode::InvalidArgument, "nle: asset duration must be >= 0");
            auto w = memberInt(obj, "width", 0);
            if (!w.has_value()) return std::unexpected(w.error());
            auto h = memberInt(obj, "height", 0);
            if (!h.has_value()) return std::unexpected(h.error());
            auto offline = memberBool(obj, "offline", false);
            if (!offline.has_value()) return std::unexpected(offline.error());
            const uint64_t aid = static_cast<uint64_t>(*id);
            project.next_id = std::max(project.next_id, aid + 1);
            project.assets.push_back(makeNleAsset(aid, std::move(*uuid), std::move(*name), std::move(*path), *dur, *w, *h, *offline));
        }
    }

    if (findMember(root, "clips") != nullptr) {
        auto arr = memberArray(root, "clips");
        if (!arr.has_value()) return std::unexpected(arr.error());
        const rtx::json::Json& items = **arr;
        project.clips.reserve(items.size());
        for (const rtx::json::Json& obj : items) {
            if (!obj.is_object()) {
                return err(ErrorCode::InvalidArgument, "nle: clip entry must be an object");
            }
            auto id = memberInt64(obj, "id", 0);
            if (!id.has_value()) return std::unexpected(id.error());
            if (*id <= 0) return err(ErrorCode::InvalidArgument, "nle: clip id must be positive");
            auto asset_id = memberInt64(obj, "assetId", 0);
            if (!asset_id.has_value()) return std::unexpected(asset_id.error());
            if (*asset_id <= 0 || project.asset(static_cast<uint64_t>(*asset_id)) == nullptr) {
                return err(ErrorCode::InvalidArgument, "nle: clip references unknown assetId");
            }
            auto name = memberString(obj, "name");
            if (!name.has_value()) return std::unexpected(name.error());
            auto lane = memberInt(obj, "lane", 1);
            if (!lane.has_value()) return std::unexpected(lane.error());
            if (!validLane(*lane)) return err(ErrorCode::InvalidArgument, "nle: clip lane out of range");
            auto start = memberInt64(obj, "startFlicks", 0);
            if (!start.has_value()) return std::unexpected(start.error());
            if (*start < 0) return err(ErrorCode::InvalidArgument, "nle: clip startFlicks must be >= 0");
            auto in_f = memberInt64(obj, "inFlicks", 0);
            if (!in_f.has_value()) return std::unexpected(in_f.error());
            auto out_f = memberInt64(obj, "outFlicks", 0);
            if (!out_f.has_value()) return std::unexpected(out_f.error());
            if (*in_f < 0 || *out_f < *in_f) return err(ErrorCode::InvalidArgument, "nle: clip in/out range invalid");
            auto gain = memberDouble(obj, "gain", 1.0);
            if (!gain.has_value()) return std::unexpected(gain.error());
            if (!std::isfinite(*gain) || *gain < 0.0) return err(ErrorCode::InvalidArgument, "nle: clip gain invalid");
            const uint64_t cid = static_cast<uint64_t>(*id);
            project.next_id = std::max(project.next_id, cid + 1);
            project.clips.push_back(makeTimelineClip(cid, static_cast<uint64_t>(*asset_id), std::move(*name), *lane, *start, *in_f, *out_f, static_cast<float>(*gain)));
        }
    }

    return project;
}

Result<uint64_t> nleRegisterAsset(NleProject& project, NleMediaAsset asset) {
    auto& [a_id, a_uuid, a_name, a_path, a_dur, a_w, a_h, a_off] = asset;
    (void)a_uuid;(void)a_name;(void)a_w;(void)a_h;(void)a_off;
    if (a_path.empty()) return err(ErrorCode::InvalidArgument, "nle: asset path must not be empty");
    if (a_dur < 0) return err(ErrorCode::InvalidArgument, "nle: asset duration must be >= 0");
    if (a_id == 0) {
        a_id = project.next_id++;
    } else {
        if (project.asset(a_id) != nullptr) {
            return err(ErrorCode::InvalidArgument, "nle: duplicate asset id " + std::to_string(a_id));
        }
        project.next_id = std::max(project.next_id, a_id + 1);
    }
    const uint64_t assigned_id = a_id;
    project.assets.push_back(std::move(asset));
    return assigned_id;
}

Result<uint64_t> nleAddClip(NleProject& project, EditStacks& history, TimelineClip clip) {
    auto& [c_id, c_aid, c_name, c_lane, c_st, c_in, c_out, c_gain] = clip;
    (void)c_name;(void)c_gain;
    if (project.asset(c_aid) == nullptr) return err(ErrorCode::InvalidArgument, "nle: addClip references unregistered asset");
    if (!validLane(c_lane)) return err(ErrorCode::InvalidArgument, "nle: addClip lane out of range");
    if (c_st < 0 || c_in < 0 || c_out <= c_in) return err(ErrorCode::InvalidArgument, "nle: addClip timing range invalid");
    if (c_id == 0) {
        c_id = project.next_id++;
    } else {
        if (project.clip(c_id) != nullptr) {
            return err(ErrorCode::InvalidArgument, "nle: duplicate clip id " + std::to_string(c_id));
        }
        project.next_id = std::max(project.next_id, c_id + 1);
    }
    const uint64_t assigned_id = c_id;
    NleEditDelta delta = std::pair<bool, TimelineClip>{false, clip};
    if (auto applied = applyDelta(project, delta, false); !applied.has_value()) return std::unexpected(applied.error());
    pushUndo(history, std::move(delta));
    return assigned_id;
}

Result<void> nleTrimClip(NleProject& project, EditStacks& history, uint64_t clip_id,
                         int64_t new_in_flicks, int64_t new_out_flicks) {
    auto* target = project.clip(clip_id);
    if (!target) return err(ErrorCode::NotFound, "nle: trimClip target not found");
    if (new_in_flicks < 0 || new_out_flicks <= new_in_flicks) return err(ErrorCode::InvalidArgument, "nle: trimClip range invalid");
    const auto& [tid, taid, tnm, tln, tst, tin, tout, tg] = *target;
    (void)tid;(void)tnm;(void)tln;(void)tst;(void)tg;
    if (const auto* a = project.asset(taid); a != nullptr) {
        const auto& [aid, au, an, ap, adur, aw, ah, aoff] = *a;
        (void)aid;(void)au;(void)an;(void)ap;(void)aw;(void)ah;(void)aoff;
        if (adur > 0 && new_out_flicks > adur) return err(ErrorCode::InvalidArgument, "nle: trimClip exceeds asset duration");
    }
    NleEditDelta delta = std::tuple<uint64_t, std::pair<int64_t, int64_t>, std::pair<int64_t, int64_t>>{
        clip_id, {tin, tout}, {new_in_flicks, new_out_flicks}};
    if (auto applied = applyDelta(project, delta, false); !applied.has_value()) return applied;
    pushUndo(history, std::move(delta));
    return {};
}

Result<uint64_t> nleSplitClip(NleProject& project, EditStacks& history, uint64_t clip_id,
                              int64_t split_timeline_flicks) {
    auto* target = project.clip(clip_id);
    if (!target) return err(ErrorCode::NotFound, "nle: splitClip target not found");
    const auto& [tid, taid, tnm, tln, tst, tin, tout, tg] = *target;
    (void)tid;(void)taid;(void)tnm;(void)tln;(void)tin;(void)tg;
    const int64_t end_flicks = tst + nleClipDuration(*target);
    if (split_timeline_flicks <= tst || split_timeline_flicks >= end_flicks) {
        return err(ErrorCode::InvalidArgument, "nle: split point must lie strictly inside clip");
    }
    const uint64_t created_id = project.next_id++;
    NleEditDelta delta = std::tuple<uint64_t, uint64_t, int64_t, int64_t>{
        clip_id, created_id, split_timeline_flicks, tout};
    if (auto applied = applyDelta(project, delta, false); !applied.has_value()) return std::unexpected(applied.error());
    pushUndo(history, std::move(delta));
    return created_id;
}

Result<void> nleMoveClip(NleProject& project, EditStacks& history, uint64_t clip_id,
                         int new_lane, int64_t new_start_flicks) {
    auto* target = project.clip(clip_id);
    if (!target) return err(ErrorCode::NotFound, "nle: moveClip target not found");
    if (!validLane(new_lane) || new_start_flicks < 0) return err(ErrorCode::InvalidArgument, "nle: moveClip lane or start invalid");
    const auto& [tid, taid, tnm, tln, tst, tin, tout, tg] = *target;
    (void)tid;(void)taid;(void)tnm;(void)tin;(void)tout;(void)tg;
    NleEditDelta delta = std::tuple<uint64_t, std::pair<int, int64_t>, std::pair<int, int64_t>>{
        clip_id, {tln, tst}, {new_lane, new_start_flicks}};
    if (auto applied = applyDelta(project, delta, false); !applied.has_value()) {
        return applied;
    }
    pushUndo(history, std::move(delta));
    return {};
}

Result<void> nleDeleteClip(NleProject& project, EditStacks& history, uint64_t clip_id) {
    auto* target = project.clip(clip_id);
    if (!target) {
        return err(ErrorCode::NotFound, "nle: deleteClip target not found");
    }
    NleEditDelta delta = std::pair<bool, TimelineClip>{true, *target};
    if (auto applied = applyDelta(project, delta, false); !applied.has_value()) {
        return applied;
    }
    pushUndo(history, std::move(delta));
    return {};
}

Result<void> nleReorderTracks(NleProject& project, EditStacks& history,
                              std::array<int8_t, kNleTrackCount> new_stack) {
    if (!validLaneStack(new_stack)) {
        return err(ErrorCode::InvalidArgument, "nle: reorderTracks requires permutation of 0..3");
    }
    NleEditDelta delta = std::pair<std::array<int8_t, kNleTrackCount>,
                                   std::array<int8_t, kNleTrackCount>>{project.lane_stack, new_stack};
    if (auto applied = applyDelta(project, delta, false); !applied.has_value()) {
        return applied;
    }
    pushUndo(history, std::move(delta));
    return {};
}

Result<void> nleRelinkAsset(NleProject& project, EditStacks& history, uint64_t asset_id,
                            std::string new_path, int64_t verified_duration_flicks,
                            int verified_width, int verified_height) {
    auto* target = project.asset(asset_id);
    if (!target) {
        return err(ErrorCode::NotFound, "nle: relinkAsset target not found");
    }
    if (new_path.empty()) {
        return err(ErrorCode::InvalidArgument, "nle: relinkAsset path must not be empty");
    }
    NleMediaAsset verified = *target;
    auto& [vid, vuuid, vname, vpath, vdur, vw, vh, voff] = verified;
    (void)vid;(void)vuuid;(void)vname;
    vpath = std::move(new_path);
    if (verified_duration_flicks >= 0) vdur = verified_duration_flicks;
    if (verified_width > 0) vw = verified_width;
    if (verified_height > 0) vh = verified_height;
    voff = false;

    const int64_t new_duration = vdur;
    NleEditDelta delta = std::tuple<uint64_t, NleMediaAsset, NleMediaAsset>{
        asset_id, *target, std::move(verified)};
    if (auto applied = applyDelta(project, delta, false); !applied.has_value()) return applied;
    pushUndo(history, std::move(delta));

    // 若新素材时长缩短，自动截断所有引用该素材且 out_flicks 越界的片段并压入可逆 Trim delta。
    if (verified_duration_flicks > 0) {
        for (const auto& c : project.clips) {
            const auto& [cid, caid, cnm, cln, cst, cin, cout, cg] = c;
            (void)cnm;(void)cln;(void)cst;(void)cg;
            if (caid != asset_id || cout <= new_duration) continue;
            const int64_t clamped_in = std::min(cin, std::max<int64_t>(0, new_duration - 1));
            const int64_t clamped_out = new_duration;
            if (clamped_out > clamped_in) {
                NleEditDelta trim_delta =
                    std::tuple<uint64_t, std::pair<int64_t, int64_t>, std::pair<int64_t, int64_t>>{
                        cid, {cin, cout}, {clamped_in, clamped_out}};
                if (auto trimmed = applyDelta(project, trim_delta, false); trimmed.has_value()) {
                    pushUndo(history, std::move(trim_delta));
                }
            }
        }
    }
    return {};
}

Result<void> nleUndo(NleProject& project, EditStacks& history) {
    auto& [undo_stack, redo_stack] = history;
    if (undo_stack.empty()) {
        return err(ErrorCode::NotFound, "nle: undo stack is empty");
    }
    NleEditDelta delta = std::move(undo_stack.back());
    undo_stack.pop_back();
    if (auto applied = applyDelta(project, delta, true); !applied.has_value()) {
        undo_stack.push_back(std::move(delta));
        return applied;
    }
    redo_stack.push_back(std::move(delta));
    return {};
}

Result<void> nleRedo(NleProject& project, EditStacks& history) {
    auto& [undo_stack, redo_stack] = history;
    if (redo_stack.empty()) {
        return err(ErrorCode::NotFound, "nle: redo stack is empty");
    }
    NleEditDelta delta = std::move(redo_stack.back());
    redo_stack.pop_back();
    if (auto applied = applyDelta(project, delta, false); !applied.has_value()) {
        redo_stack.push_back(std::move(delta));
        return applied;
    }
    undo_stack.push_back(std::move(delta));
    return {};
}

}  // namespace rtx
