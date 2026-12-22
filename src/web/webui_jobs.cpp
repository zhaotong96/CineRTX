// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors
//
// Job queue control: EncoderJobQueue is the executor; state.queue is its projection.

#include "webui_internal.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <ctime>
#include <filesystem>
#include <format>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "rtx/job_queue.h"
#include "rtx/json.h"
#include "rtx/logger.h"
#include "rtx/param_schema.h"
#include "rtx/string_utils.h"

namespace rtx::web {

constexpr std::size_t kMaxLogTail = 400;

std::string timestamp() {
    const std::time_t now = std::time(nullptr);
    std::tm tm{};
    localtime_s(&tm, &now);
    std::array<char, 32> buffer{};
    std::strftime(buffer.data(), buffer.size(), "%Y-%m-%dT%H:%M:%S", &tm);
    return buffer.data();
}

std::string clockStamp() {
    const std::time_t now = std::time(nullptr);
    std::tm tm{};
    localtime_s(&tm, &now);
    std::array<char, 16> buffer{};
    std::strftime(buffer.data(), buffer.size(), "%H:%M:%S", &tm);
    return buffer.data();
}

double finiteOrZero(double value) { return std::isfinite(value) ? value : 0.0; }

// ---------------------------------------------------------------------------
// Job queue: EncoderJobQueue is the executor; state.queue is its projection.

// ---------------------------------------------------------------------------

rtx::json::Json queueEntryJson(const EncoderJob& job) {
    const auto& [id, name, inputs, explicit_output, output_dir, profile, status, file_index,
                 file_pct, total_pct, fps, elapsed, error, reports, task_frames, task_total] = job;
    (void)output_dir;
    (void)elapsed;
    (void)reports;
    (void)task_frames;
    (void)task_total;
    rtx::json::Json input_list = rtx::json::Json::array();
    for (const auto& input : inputs) input_list.push_back(rtx::str::pathToUtf8(input));
    const std::string first = inputs.empty() ? std::string() : rtx::str::pathToUtf8(inputs.front());
    const std::string output = !explicit_output.empty()
                                   ? rtx::str::pathToUtf8(explicit_output)
                                   : rtx::deriveOutputPath(first, profile.codec);
    const rtx::json::Json profile_doc =
        rtx::json::parseJson(profileToJson(profile)).value_or(rtx::json::Json::object());
    return rtx::json::Json{
        {"id", std::format("{}", id)},
        {"name", name},
        {"inputs", input_list},
        {"input", first},
        {"output", output},
        {"presetName", "当前配置"},
        {"codec", profile.codec},
        {"rateControl", profile.rate_control},
        {"qp", profile.qp},
        {"resolution", profile.resolution},
        {"fpsMode", profile.fps_mode},
        {"pipelineOrder", profile.pipeline_order},
        {"peakNits", profile.peak_nits},
        {"status", jobStatusName(status)},
        {"fileCount", std::max<std::size_t>(1, inputs.size())},
        {"currentFileIndex", file_index},
        {"currentFilePct", finiteOrZero(file_pct)},
        {"totalJobPct", finiteOrZero(total_pct)},
        {"pct", finiteOrZero(total_pct)},
        {"fps", finiteOrZero(fps)},
        {"error", error.empty() ? rtx::json::Json(nullptr) : rtx::json::Json(error)},
        {"profile", profile_doc}};
}

void syncQueueFromEngine(WebUiServer& server) {
    EncoderJobQueue* queue = jobQueue(jobsOf(server));
    const std::vector<EncoderJob> jobs = queue->snapshotJobs();
    rtx::json::Json array = rtx::json::Json::array();
    for (const auto& job : jobs) array.push_back(queueEntryJson(job));
    stateMutate(loggerOf(server), stateOf(server),
                [&array](rtx::json::Json& candidate) { candidate["queue"] = array; });
    publishStateFile(server);
}

void applyJobEvent(WebUiServer& server, const JobQueueEvent& event) {
    const JobQueueEventKind kind = std::get<0>(event);
    const EncoderJob& job = std::get<2>(event);
    const auto& id = std::get<0>(job);
    const auto& status = std::get<6>(job);
    const auto& total_pct = std::get<9>(job);
    const auto& fps = std::get<10>(job);
    const auto& error = std::get<12>(job);
    const auto& reports = std::get<13>(job);
    const auto& frames = std::get<14>(job);
    const auto& total = std::get<15>(job);

    switch (kind) {
        case JobQueueEventKind::JobStarted: {
            const rtx::json::Json started{
                {"status", "running"},
                {"startedAt", timestamp()},
                {"endedAt", nullptr},
                {"exitCode", nullptr},
                {"error", nullptr},
                {"progress",
                 rtx::json::Json{{"pct", 0.0}, {"frames", 0}, {"total", 0}, {"fps", 0.0}}},
                {"report", nullptr},
                {"logTail", rtx::json::Json::array()}};
            house(server, [&](rtx::json::Json& runtime) { runtime["job"] = started; }, true, true);
            break;
        }
        case JobQueueEventKind::JobProgress: {
            house(server, [&](rtx::json::Json& runtime) {
                rtx::json::Json& job_doc = runtime["job"];
                if (!job_doc.is_object()) job_doc = job0Json();
                job_doc["progress"] = rtx::json::Json{{"pct", finiteOrZero(total_pct)},
                                                     {"frames", frames},
                                                     {"total", total},
                                                     {"fps", finiteOrZero(fps)}};
            });
            break;
        }
        case JobQueueEventKind::JobFinished: {
            const std::string status_name(jobStatusName(status));
            int exit_code = 1;
            if (status == JobStatus::Completed) exit_code = 0;
            if (status == JobStatus::Cancelled) exit_code = 130;
            rtx::json::Json report = nullptr;
            if (!reports.empty()) {
                const auto parsed = rtx::json::parseJson(reports.back().toJson());
                report = parsed ? *parsed : rtx::json::Json(nullptr);
            }
            const rtx::json::Json log_entry{{"t", clockStamp()},
                                            {"src", "INFO"},
                                            {"text", std::format("job {} {}", id, status_name)}};
            house(
                server,
                [&](rtx::json::Json& runtime) {
                    rtx::json::Json& job_doc = runtime["job"];
                    if (!job_doc.is_object()) job_doc = job0Json();
                    job_doc["status"] = status_name;
                    job_doc["exitCode"] = exit_code;
                    job_doc["error"] =
                        error.empty() ? rtx::json::Json(nullptr) : rtx::json::Json(error);
                    job_doc["report"] = report;
                    job_doc["endedAt"] = timestamp();
                    if (status == JobStatus::Completed) {
                        if (!job_doc.contains("progress") || !job_doc["progress"].is_object()) {
                            job_doc["progress"] = rtx::json::Json::object();
                        }
                        job_doc["progress"]["pct"] = 100.0;
                    }
                    if (!job_doc.contains("logTail") || !job_doc["logTail"].is_array()) {
                        job_doc["logTail"] = rtx::json::Json::array();
                    }
                    job_doc["logTail"].push_back(log_entry);
                    trimArray(job_doc["logTail"], kMaxLogTail);
                },
                true, true);
            break;
        }
        default:
            break;
    }
    syncQueueFromEngine(server);
}

std::optional<std::uint64_t> parseJobId(std::string_view text) {
    const auto parsed = rtx::str::parseInt<std::uint64_t>(text);
    if (!parsed) return std::nullopt;
    return *parsed;
}

Result<std::vector<std::filesystem::path>> parseInputs(const rtx::json::Json& raw_array) {
    if (!raw_array.is_array()) return err(ErrorCode::InvalidArgument, "inputs must be an array");
    std::vector<std::filesystem::path> inputs;
    for (const auto& item : raw_array) {
        if (!item.is_string()) return err(ErrorCode::InvalidArgument, "inputs must hold strings");
        const std::string_view trimmed = rtx::str::trimAscii(item.get_ref<const std::string&>());
        if (!trimmed.empty()) inputs.push_back(rtx::str::utf8ToPath(trimmed));
    }
    return inputs;
}

Result<TranscodeProfile> profileFromMembers(StateDocument& state, const rtx::json::Json& members,
                                            LanguageState& language) {
    if (const rtx::json::Json* raw_profile = jsonMember(members, "profile")) {
        if (!raw_profile->is_object()) {
            return err(ErrorCode::InvalidArgument, "profile must be an object");
        }
        return parseProfileFromJson(rtx::json::dumpJson(*raw_profile).value_or("{}"), language);
    }
    return parseProfileFromJson(rtx::json::dumpJson(stateSnapshot(state)).value_or("{}"), language);
}

Result<rtx::json::Json> jobAction(WebUiServer& server, std::string_view body) {
    const auto parsed = rtx::json::parseJson(body);
    if (!parsed || !parsed->is_object()) {
        return err(ErrorCode::InvalidArgument, "job payload must be a JSON object");
    }
    const rtx::json::Json& members = *parsed;
    std::string action = "start";
    if (const rtx::json::Json* action_value = jsonMember(members, "action")) {
        if (!action_value->is_string()) {
            return err(ErrorCode::InvalidArgument, "action must be a string");
        }
        action = action_value->get<std::string>();
    }
    const auto job_id_text = [&]() -> Result<std::string> {
        if (const rtx::json::Json* value = jsonMember(members, "jobId")) {
            if (!value->is_string()) {
                return err(ErrorCode::InvalidArgument, "jobId must be a string");
            }
            return value->get<std::string>();
        }
        return std::string();
    };
    std::lock_guard<std::mutex> control(jobControlMutex(jobsOf(server)));
    EncoderJobQueue* queue = jobQueue(jobsOf(server));
    auto& media = mediaOf(server);

    if (action == "enqueue" || action == "update") {
        std::vector<std::filesystem::path> inputs;
        if (const rtx::json::Json* raw = jsonMember(members, "inputs")) {
            if (!raw->is_array()) return err(ErrorCode::InvalidArgument, "inputs must be an array");
            auto parsed_inputs = parseInputs(*raw);
            if (!parsed_inputs) return err(ErrorCode::InvalidArgument, parsed_inputs.error().message);
            inputs = std::move(*parsed_inputs);
        }

        if (action == "enqueue") {
            auto profile_result = profileFromMembers(stateOf(server), members, languageOf(server));
            if (!profile_result) return std::unexpected(profile_result.error());
            TranscodeProfile profile = std::move(*profile_result);
            if (inputs.empty() && !profile.input.empty()) {
                inputs.push_back(rtx::str::utf8ToPath(profile.input));
            }
            if (inputs.empty()) {
                return err(ErrorCode::InvalidArgument,
                           "enqueue requires at least one non-empty input file");
            }
            profile.input = rtx::str::pathToUtf8(inputs.front());
            const bool explicit_output =
                inputs.size() == 1 && !profile.output.empty() && profile.output != profile.input;
            if (explicit_output) {
                profile.auto_output = false;
            } else {
                profile.output = deriveOutputPath(profile.input, profile.codec);
                profile.auto_output = true;
            }
            auto valid = validateAndNormalizeProfile(profile, true);
            if (!valid) return err(ErrorCode::InvalidArgument, valid.error().toString());
            std::filesystem::path output_dir;
            if (!profile.output.empty()) {
                output_dir = rtx::str::utf8ToPath(profile.output).parent_path();
            }
            auto id = queue->enqueueJob(inputs, profile, output_dir);
            if (!id) return std::unexpected(id.error());
            for (const auto& input : inputs) allowMedia(media, input);
            syncQueueFromEngine(server);
            return rtx::json::Json{
                {"ok", true}, {"enqueued", true}, {"jobId", std::format("{}", *id)}};
        }

        const auto job_id = job_id_text();
        if (!job_id) return std::unexpected(job_id.error());
        const auto id = parseJobId(*job_id);
        if (!id) return err(ErrorCode::InvalidArgument, "jobId is required for update");
        const auto existing = queue->findJob(*id);
        if (!existing) return err(ErrorCode::NotFound, std::format("job not found: {}", *id));
        TranscodeProfile profile = std::get<TranscodeProfile>(*existing);
        if (jsonMember(members, "profile") != nullptr) {
            auto profile_result = profileFromMembers(stateOf(server), members, languageOf(server));
            if (!profile_result) return std::unexpected(profile_result.error());
            profile = std::move(*profile_result);
        }
        std::optional<std::vector<std::filesystem::path>> new_inputs;
        if (!inputs.empty()) {
            profile.input = rtx::str::pathToUtf8(inputs.front());
            new_inputs = std::move(inputs);
        }
        auto valid = validateAndNormalizeProfile(profile, true);
        if (!valid) return err(ErrorCode::InvalidArgument, valid.error().toString());
        if (new_inputs) {
            for (const auto& input : *new_inputs) allowMedia(media, input);
        }
        auto updated = queue->updatePendingJob(*id, profile, new_inputs);
        if (!updated) return std::unexpected(updated.error());
        syncQueueFromEngine(server);
        return rtx::json::Json{{"ok", true}, {"updated", true}, {"jobId", std::format("{}", *id)}};
    }

    if (action == "remove" || action == "move" || action == "retry") {
        const auto job_id = job_id_text();
        if (!job_id) return std::unexpected(job_id.error());
        const auto id = parseJobId(*job_id);
        if (action == "remove") {
            if (!id) return err(ErrorCode::InvalidArgument, "jobId is required for remove");
            auto removed = queue->removeJob(*id);
            if (!removed) return std::unexpected(removed.error());
            syncQueueFromEngine(server);
            return rtx::json::Json{
                {"ok", true}, {"removed", true}, {"jobId", std::format("{}", *id)}};
        }
        if (action == "move") {
            if (!id) return err(ErrorCode::InvalidArgument, "jobId is required for move");
            int delta = 0;
            if (const rtx::json::Json* value = jsonMember(members, "delta")) {
                if (!value->is_number_integer()) {
                    return err(ErrorCode::InvalidArgument, "delta must be an integer");
                }
                delta = value->get<int>();
            }
            auto moved = queue->moveJob(*id, delta);
            if (!moved) return std::unexpected(moved.error());
            syncQueueFromEngine(server);
            return rtx::json::Json{
                {"ok", true}, {"moved", true}, {"jobId", std::format("{}", *id)}};
        }
        std::size_t retried = 0;
        if (id) {
            auto result = queue->retryJob(*id);
            if (!result) return std::unexpected(result.error());
            retried = 1;
        } else {
            for (const auto& queued : queue->snapshotJobs()) {
                const JobStatus queued_status = encoderJobStatus(queued);
                if (queued_status != JobStatus::Failed && queued_status != JobStatus::Cancelled) {
                    continue;
                }
                auto result = queue->retryJob(encoderJobId(queued));
                if (result) ++retried;
            }
        }
        syncQueueFromEngine(server);
        return rtx::json::Json{{"ok", true}, {"retried", retried}};
    }

    if (action == "clear") {
        bool completed_only = true;
        if (const rtx::json::Json* value = jsonMember(members, "completedOnly")) {
            if (!value->is_boolean()) {
                return err(ErrorCode::InvalidArgument, "completedOnly must be a boolean");
            }
            completed_only = value->get<bool>();
        }
        queue->clearNonRunningJobs(completed_only);
        syncQueueFromEngine(server);
        return rtx::json::Json{{"ok", true}, {"cleared", true}};
    }

    if (action == "skip") {
        queue->skipCurrentJob();
        return rtx::json::Json{{"ok", true}, {"skipped", true}};
    }

    if (action == "stop" || action == "cancel") {
        queue->stopQueue(true);
        syncQueueFromEngine(server);
        return rtx::json::Json{{"ok", true}, {"cancelled", true}, {"stopped", true}};
    }

    if (action == "start") {
        if (queue->isWorkerRunning()) {
            return err(ErrorCode::State, "a job is already running");
        }
        const std::vector<EncoderJob> queued = queue->snapshotJobs();
        const bool has_pending =
            std::any_of(queued.begin(), queued.end(), [](const EncoderJob& entry) {
                return encoderJobStatus(entry) == JobStatus::Pending;
            });
        if (!has_pending) {
            auto profile_result = profileFromMembers(stateOf(server), members, languageOf(server));
            if (!profile_result) return std::unexpected(profile_result.error());
            TranscodeProfile profile = std::move(*profile_result);
            if (profile.input.empty()) {
                return err(ErrorCode::InvalidArgument, "profile.input is empty");
            }
            if (profile.output.empty()) {
                profile.output = deriveOutputPath(profile.input, profile.codec);
                profile.auto_output = true;
            }
            auto valid = validateAndNormalizeProfile(profile, true);
            if (!valid) return err(ErrorCode::InvalidArgument, valid.error().toString());
            allowMedia(media, rtx::str::utf8ToPath(profile.input));
            std::filesystem::path output_dir;
            if (!profile.output.empty()) {
                output_dir = rtx::str::utf8ToPath(profile.output).parent_path();
            }
            auto id = queue->enqueueJob({rtx::str::utf8ToPath(profile.input)}, profile, output_dir);
            if (!id) return std::unexpected(id.error());
        }
        queue->startWorker();
        syncQueueFromEngine(server);
        return rtx::json::Json{{"ok", true}, {"started", true}};
    }

    return err(ErrorCode::InvalidArgument,
               "action must be one of: enqueue, update, remove, move, skip, retry, clear, start, stop, cancel");
}

void restorePendingJobs(WebUiServer& server) {
    const rtx::json::Json doc = stateSnapshot(stateOf(server));
    const rtx::json::Json* queue = jsonMember(doc, "queue");
    if (queue == nullptr || !queue->is_array()) return;
    for (const auto& item : *queue) {
        if (jsonStringOr(item, "status") != "pending") continue;
        std::vector<std::filesystem::path> inputs;
        if (const rtx::json::Json* raw = jsonMember(item, "inputs")) {
            auto parsed = parseInputs(*raw);
            if (parsed) inputs = std::move(*parsed);
        }
        if (inputs.empty()) {
            const std::string single = jsonStringOr(item, "input");
            if (!single.empty()) inputs.push_back(rtx::str::utf8ToPath(single));
        }
        if (inputs.empty()) continue;
        TranscodeProfile profile{};
        if (const rtx::json::Json* raw_profile = jsonMember(item, "profile")) {
            auto parsed = parseProfileFromJson(rtx::json::dumpJson(*raw_profile).value_or("{}"), languageOf(server));
            if (!parsed) {
                rtx::logWarn(loggerOf(server), "webui: dropping pending job with invalid profile: " +
                             parsed.error().toString());
                continue;
            }
            profile = std::move(*parsed);
        }
        profile.input = rtx::str::pathToUtf8(inputs.front());
        if (profile.output.empty()) profile.output = deriveOutputPath(profile.input, profile.codec);
        const auto valid = validateAndNormalizeProfile(profile, true);
        if (!valid) {
            rtx::logWarn(loggerOf(server), "webui: dropping pending job with invalid profile: " +
                         valid.error().toString());
            continue;
        }
        const std::filesystem::path output_dir = rtx::str::utf8ToPath(profile.output).parent_path();
        (void)jobQueue(jobsOf(server))->enqueueJob(inputs, profile, output_dir);
        for (const auto& input : inputs) allowMedia(mediaOf(server), input);
    }
    syncQueueFromEngine(server);
}

}  // namespace rtx::web
