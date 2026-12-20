// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors

#include "test_framework.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <mutex>
#include <numeric>
#include <optional>
#include <string>
#include <thread>
#include <system_error>
#include <vector>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <unknwn.h>
#include <windows.h>

#include "rtx/flicks.h"
#include "rtx/io.h"
#include "rtx/ngx_remaster.h"
#include "rtx/nvidia_shim.h"
#include "rtx/param_schema.h"
#include "rtx/shot_segmenter.h"
#include "rtx/playback_enhance.h"
#include "rtx/playback_pipeline.h"
#include "rtx/playback_session.h"
#include "rtx/rational.h"
#include "rtx/telemetry_bus.h"
#include "rtx/time_model.h"

using namespace rtx;

namespace {

constexpr int64_t kSecond = static_cast<int64_t>(kFlicksPerSecond);

const char* fixtureName(VideoCodec codec) {
    switch (codec) {
        case VideoCodec::H264: return "h264_25fps_gop12.mkv";
        case VideoCodec::HEVC: return "hevc_25fps_gop12.mkv";
        case VideoCodec::AV1: return "av1_25fps_gop12.mkv";
        default: return nullptr;
    }
}
[[nodiscard]] std::filesystem::path currentExecutableDir() {
#if defined(_WIN32)
    std::wstring buf(512, L'\0');
    for (;;) {
        const DWORD len = ::GetModuleFileNameW(
            nullptr, buf.data(), static_cast<DWORD>(buf.size()));
        if (len == 0) return {};
        if (static_cast<size_t>(len) < buf.size()) {
            buf.resize(len);
            return std::filesystem::path(buf).parent_path();
        }
        if (buf.size() >= 32768) return {};
        buf.resize(buf.size() * 2);
    }
#else
    return {};
#endif
}

[[nodiscard]] std::optional<std::filesystem::path> resolveFixturePath(const char* name) {
    if (name == nullptr || *name == '\0') return std::nullopt;
    std::error_code ec;
    const std::filesystem::path rel_name(name);
    auto isRegular = [&ec](const std::filesystem::path& p) {
        return std::filesystem::exists(p, ec) && std::filesystem::is_regular_file(p, ec);
    };

    // 1. 首选：可执行文件同级 fixtures/ 目录（CMake POST_BUILD 标准部署位）
    const std::filesystem::path exe_dir = currentExecutableDir();
    if (!exe_dir.empty()) {
        const std::filesystem::path alongside = exe_dir / "fixtures" / rel_name;
        if (isRegular(alongside)) return alongside;
    }

    // 2. 次选：当前工作目录（兼容从仓库根目录或构建目录直接调用）
    const std::filesystem::path cwd = std::filesystem::current_path(ec);
    if (!cwd.empty()) {
        for (const std::filesystem::path& cand :
             {cwd / "fixtures" / rel_name, cwd / "tests" / "fixtures" / rel_name}) {
            if (isRegular(cand)) return cand;
        }
    }

    // 3. 回退：沿可执行目录向上逐层探测源码树 tests/fixtures/（零宿主路径硬编码）
    if (!exe_dir.empty()) {
        std::filesystem::path probe = exe_dir;
        for (int depth = 0; depth < 6; ++depth) {
            const std::filesystem::path cand = probe / "tests" / "fixtures" / rel_name;
            if (isRegular(cand)) return cand;
            const std::filesystem::path parent = probe.parent_path();
            if (parent.empty() || parent == probe) break;
            probe = parent;
        }
    }
    return std::nullopt;
}

[[nodiscard]] std::optional<std::vector<uint8_t>> readFixture(const char* name) {
    const auto resolved = resolveFixturePath(name);
    if (!resolved.has_value()) return std::nullopt;
    std::ifstream file(*resolved, std::ios::binary | std::ios::ate);
    if (!file) return std::nullopt;
    const std::streamoff raw_size = file.tellg();
    if (raw_size <= 0) return std::nullopt;
    const auto byte_count = static_cast<std::streamsize>(raw_size);
    file.seekg(0, std::ios::beg);
    std::vector<uint8_t> buffer(static_cast<size_t>(raw_size));
    if (!file.read(reinterpret_cast<char*>(buffer.data()), byte_count) ||
        file.gcount() != byte_count) {
        return std::nullopt;
    }
    return buffer;
}
// One key=value token of an ev= event line (values carry no spaces; detail is last).
std::optional<std::string> eventField(std::string_view line, std::string_view key) {
    const std::string needle = std::string(key) + "=";
    std::size_t pos = line.find(needle);
    while (pos != std::string_view::npos) {
        if (pos == 0 || line[pos - 1] == ' ') {
            const std::size_t end = line.find(' ', pos);
            return std::string(line.substr(pos + needle.size(),
                                           (end == std::string_view::npos ? line.size() : end) -
                                               (pos + needle.size())));
        }
        pos = line.find(needle, pos + 1);
    }
    return std::nullopt;
}

std::optional<double> eventNumber(std::string_view line, std::string_view key) {
    const auto text = eventField(line, key);
    if (!text.has_value()) return std::nullopt;
    try {
        return std::stod(*text);
    } catch (...) {
        return std::nullopt;
    }
}

struct FakeAudioClock {
    int64_t value = 0;
    bool active = false;
    AudioMasterClockFn asClock() noexcept {
        return [this]() noexcept -> std::optional<int64_t> {
            return active ? std::optional<int64_t>(value) : std::nullopt;
        };
    }
};

struct FakeDemuxer {
    int64_t last_seek_pts = -1;
    int seek_calls = 0;
    bool fail_seek = false;
    std::function<Result<void>(int64_t)> asSeekFn() noexcept {
        return [this](int64_t video_stream_pts) -> Result<void> {
            ++seek_calls;
            if (fail_seek) return err(ErrorCode::Io, "fake demuxer seek failure");
            last_seek_pts = video_stream_pts;
            return {};
        };
    }
};

struct CountingSink {
    Result<PresentDisposition> presentFrame(const RtxFrameDesc& frame, int64_t deadline_flicks, uint64_t retire_fence) {
        std::lock_guard<std::mutex> lock(mutex);
        ++presented;
        last_deadline = deadline_flicks;
        last_pts = frame.pts;
        last_fence = retire_fence;
        deadlines.push_back(deadline_flicks);
        return PresentDisposition::Presented;
    }
    uint64_t completedFence() const noexcept { return UINT64_MAX; }
    // Non-owning proxy: the test keeps the sink alive longer than the session it feeds, and inspects it after.
    VideoFrameSink asSink() noexcept { return this; }
    std::mutex mutex;
    uint64_t presented = 0;
    int64_t last_deadline = 0;
    int64_t last_pts = 0;
    uint64_t last_fence = 0;
    std::vector<int64_t> deadlines;
};

struct GatedFenceSink {
    Result<PresentDisposition> presentFrame(const RtxFrameDesc&, int64_t, uint64_t retire_fence) {
        std::lock_guard<std::mutex> lock(mutex);
        issued = retire_fence;
        ++presented;
        return PresentDisposition::Presented;
    }
    uint64_t completedFence() const noexcept { return released.load(std::memory_order_acquire); }
    // Non-owning proxy: the test keeps the sink alive longer than the session it feeds, and releases the fence.
    VideoFrameSink asSink() noexcept { return this; }
    void release(uint64_t token) noexcept { released.store(token, std::memory_order_release); }

    std::mutex mutex;
    std::atomic<uint64_t> issued{0};
    uint64_t presented = 0;
    std::atomic<uint64_t> released{0};
};

// Blocks the video worker inside present until the test releases it, to exercise control requests that
// arrive while the session is busy.
struct BlockingSink {
    Result<PresentDisposition> presentFrame(const RtxFrameDesc&, int64_t, uint64_t) {
        std::unique_lock<std::mutex> lock(mutex);
        in_present = true;
        cv.notify_all();
        cv.wait(lock, [&] { return open; });
        in_present = false;
        ++presented;
        return PresentDisposition::Presented;
    }
    uint64_t completedFence() const noexcept { return UINT64_MAX; }
    VideoFrameSink asSink() noexcept { return this; }
    bool waitInPresent(int timeout_ms) {
        std::unique_lock<std::mutex> lock(mutex);
        return cv.wait_for(lock, std::chrono::milliseconds(timeout_ms), [&] { return in_present; });
    }
    void release() {
        std::lock_guard<std::mutex> lock(mutex);
        open = true;
        cv.notify_all();
    }
    void close() {
        std::lock_guard<std::mutex> lock(mutex);
        open = false;
    }

    std::mutex mutex;
    std::condition_variable cv;
    bool in_present = false;
    bool open = false;
    uint64_t presented = 0;
};

// Reports every present as a recoverable drop.
struct DroppingSink {
    Result<PresentDisposition> presentFrame(const RtxFrameDesc&, int64_t, uint64_t) {
        std::lock_guard<std::mutex> lock(mutex);
        ++calls;
        return PresentDisposition::DroppedRecoverable;
    }
    uint64_t completedFence() const noexcept { return UINT64_MAX; }
    VideoFrameSink asSink() noexcept { return this; }

    std::mutex mutex;
    uint64_t calls = 0;
};

// Fails the first present with the given error code.
struct FatalSink {
    explicit FatalSink(ErrorCode failure = ErrorCode::DeviceLost) : code(failure) {}
    Result<PresentDisposition> presentFrame(const RtxFrameDesc&, int64_t, uint64_t) {
        std::lock_guard<std::mutex> lock(mutex);
        ++calls;
        return std::unexpected(Error{code, "injected present failure"});
    }
    uint64_t completedFence() const noexcept { return UINT64_MAX; }
    VideoFrameSink asSink() noexcept { return this; }

    ErrorCode code;
    std::mutex mutex;
    uint64_t calls = 0;
};

bool waitFor(const std::function<bool()>& predicate, int timeout_ms) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    while (std::chrono::steady_clock::now() < deadline) {
        if (predicate()) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return predicate();
}
}  // namespace

RTX_TEST(playback_clock_software_master) {
    PlaybackClockState clock{AudioMasterClockFn{}, std::nullopt, Flicks{0}, 1.0};
    RTX_CHECK_EQ(clockNow(clock).count(), 0LL);
    clockAnchor(clock, Flicks{5 * kSecond}, 1.0);
    RTX_CHECK(clockNow(clock).count() >= (5 * kSecond));

    {
        auto& [audio_clk, anchor_tp, base_flicks, clk_speed] = clock;
        (void)audio_clk;
        base_flicks = clockNow(clock);
        anchor_tp.reset();
        const int64_t frozen = clockNow(clock).count();
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        RTX_CHECK_EQ(clockNow(clock).count(), frozen);
        clockAnchor(clock, base_flicks, clk_speed);
        RTX_CHECK(clockNow(clock).count() >= frozen);
    }

    RTX_CHECK_NEAR(clampPlaybackSpeed(4.0), 2.0, 1e-12);
    RTX_CHECK_NEAR(clampPlaybackSpeed(0.01), 0.25, 1e-12);
    RTX_CHECK_NEAR(clampPlaybackSpeed(-1.0), 0.25, 1e-12);
    RTX_CHECK_NEAR(clampPlaybackSpeed(1.0), 1.0, 1e-12);

    clockAnchor(clock, clockNow(clock), 2.0);
    const int64_t start = clockNow(clock).count();
    std::this_thread::sleep_for(std::chrono::milliseconds(40));
    RTX_CHECK(clockNow(clock).count() - start >= static_cast<int64_t>(kFlicksPerSecond) * 60 / 1000);
}
RTX_TEST(playback_clock_audio_master_override) {
    FakeAudioClock audio;
    PlaybackClockState clock{audio.asClock(), std::nullopt, Flicks{0}, 1.0};
    clockAnchor(clock, Flicks{0}, 1.0);

    audio.active = false;
    RTX_CHECK(waitFor([&] { return clockNow(clock).count() > 0; }, 1000));

    audio.active = true;
    audio.value = 42 * kSecond;
    RTX_CHECK_EQ(clockNow(clock).count(), 42 * kSecond);
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    RTX_CHECK_EQ(clockNow(clock).count(), 42 * kSecond);

    auto& [audio_clk, anchor_tp, base_flicks, clk_speed] = clock;
    (void)clk_speed;
    anchor_tp.reset();
    audio.value = 43 * kSecond;
    RTX_CHECK_EQ(clockNow(clock).count(), 43 * kSecond);

    audio_clk = nullptr;
    audio.active = false;
    RTX_CHECK_EQ(clockNow(clock), base_flicks);
}
RTX_TEST(playback_frame_deadline_verdicts) {
    const int64_t interval = kSecond / 24;
    const int64_t tolerance = dropToleranceFlicks(interval);
    RTX_CHECK_EQ(tolerance, interval / 2);

    const int64_t deadline = 10 * interval;
    RTX_CHECK(classifyFrameDeadline(deadline, deadline - 1, tolerance) == FrameVerdict::Wait);
    RTX_CHECK(classifyFrameDeadline(deadline, deadline, tolerance) == FrameVerdict::Present);
    RTX_CHECK(classifyFrameDeadline(deadline, deadline + interval / 2, tolerance) == FrameVerdict::Present);
    RTX_CHECK(classifyFrameDeadline(deadline, deadline + interval / 2 + 1, tolerance) == FrameVerdict::Drop);
    RTX_CHECK_EQ(waitDurationFlicks(deadline, deadline - 500), 500LL);
    RTX_CHECK_EQ(waitDurationFlicks(deadline, deadline + 500), 0LL);

    RTX_CHECK_EQ(dropToleranceFlicks(kSecond / 120), kSecond / 240);
    RTX_CHECK_EQ(dropToleranceFlicks(1), 1LL);
    RTX_CHECK_EQ(dropToleranceFlicks(0), 1LL);
}
RTX_TEST(playback_synthetic_frame_generation_gate) {
    // Current generation, no rebuild during present: the frame still views a live interp slot.
    RTX_CHECK(rtx::acceptFrameGeneration(7, 7, 7, true));
    // Frame produced by an older bridge (e.g. the auto-gear governor rebuilt without clearing the queue).
    RTX_CHECK(!rtx::acceptFrameGeneration(6, 7, 7, true));
    // Rebuild triggered by this very frame (TrueHDR hands the old bridge over inside present).
    RTX_CHECK(!rtx::acceptFrameGeneration(7, 7, 8, true));
    // Source frames are owned by the decoder, not by the bridge, and are never gated.
    RTX_CHECK(rtx::acceptFrameGeneration(0, 7, 8, false));
}
RTX_TEST(playback_enhance_gear_tokens_and_output_size) {
    RTX_CHECK(rtx::PlayerEnhancement{}.truehdr);

    RTX_CHECK(rtx::parsePlayerVsrScale("5x") == std::nullopt);
    RTX_CHECK(rtx::parsePlayerVsrScale("2X") == std::nullopt);
    RTX_CHECK(rtx::parsePlayerInterp("RIFE") == std::nullopt);
    RTX_CHECK(rtx::parsePlayerVsrScale(rtx::playerVsrScaleToken(rtx::PlayerVsrScale::X1_5)) == rtx::PlayerVsrScale::X1_5);
    RTX_CHECK(rtx::parsePlayerInterp(rtx::playerInterpToken(rtx::PlayerInterp::Nvofa)) == rtx::PlayerInterp::Nvofa);

    RTX_CHECK(!rtx::validPlayerInterpFactor(1));
    RTX_CHECK(rtx::validPlayerInterpFactor(2));
    RTX_CHECK(rtx::validPlayerInterpFactor(4));
    RTX_CHECK(!rtx::validPlayerInterpFactor(5));

    const auto off = rtx::playerOutputSize(1279, 719, rtx::PlayerVsrScale::Off);
    RTX_CHECK(off.first == 1279 && off.second == 719);
    const auto odd = rtx::playerOutputSize(1279, 719, rtx::PlayerVsrScale::X1_5);
    RTX_CHECK(odd.first % 2 == 0 && odd.second % 2 == 0);
    const auto x2 = rtx::playerOutputSize(1280, 720, rtx::PlayerVsrScale::X2);
    RTX_CHECK(x2.first == 2560 && x2.second == 1440);
}
RTX_TEST(playback_auto_gears_resolve_from_target_fps) {
    rtx::PlayerEnhancement manual;
    manual.target_fps = 0;
    manual.interp = rtx::PlayerInterp::Rife;
    manual.interp_factor = 3;
    manual.vsr_scale = rtx::PlayerVsrScale::X2;
    const auto kept = rtx::resolvePlayerGears(manual, 24.0, {4, 0, false});
    RTX_CHECK(kept.interp == rtx::PlayerInterp::Rife && kept.interp_factor == 3);
    RTX_CHECK(kept.vsr_scale == rtx::PlayerVsrScale::X2);

    rtx::PlayerEnhancement autoGear;
    autoGear.target_fps = 60;
    autoGear.truehdr = true;
    // Auto gears start on RIFE (D-a) and run NVOFA once the governor switched.
    const auto p24 = rtx::resolvePlayerGears(autoGear, 24.0, {0, 0, false});
    RTX_CHECK(p24.interp == rtx::PlayerInterp::Rife && p24.interp_factor == 3);
    RTX_CHECK(p24.vsr_scale == rtx::PlayerVsrScale::X4 && p24.vsr_quality == 4);
    RTX_CHECK(p24.truehdr);
    const auto switched = rtx::resolvePlayerGears(autoGear, 24.0, {0, 1, true});
    RTX_CHECK(switched.interp == rtx::PlayerInterp::Nvofa && switched.interp_factor == 2);
    RTX_CHECK(rtx::resolvePlayerGears(autoGear, 30.0, {0, 0, false}).interp_factor == 2);
    RTX_CHECK(rtx::resolvePlayerGears(autoGear, 10.0, {0, 0, false}).interp_factor == 4);
    RTX_CHECK(rtx::resolvePlayerGears(autoGear, 60.0, {0, 0, false}).interp == rtx::PlayerInterp::Off);
    RTX_CHECK(rtx::resolvePlayerGears(autoGear, 24.0, {5, 0, false}).vsr_scale == rtx::PlayerVsrScale::Off);

    RTX_CHECK(rtx::playerGoalFps(p24, 24.0) == 60.0);
    RTX_CHECK(rtx::playerGoalFps(rtx::resolvePlayerGears(autoGear, 60.0, {0, 0, false}), 60.0) == 60.0);
}
RTX_TEST(playback_start_vsr_rung_follows_height_cap) {
    const int32_t off = rtx::kPlayerVsrRungCount - 1;
    RTX_CHECK_EQ(rtx::playerStartVsrRung(1080), 3);
    RTX_CHECK_EQ(rtx::playerStartVsrRung(720), 2);
    RTX_CHECK_EQ(rtx::playerStartVsrRung(540), 0);
    RTX_CHECK_EQ(rtx::playerStartVsrRung(1440), 4);
    // No rung fits under the cap: rung 4 (1.5x q1), the overshoot is accepted (D-c).
    RTX_CHECK_EQ(rtx::playerStartVsrRung(1600), 4);
    RTX_CHECK_EQ(rtx::playerStartVsrRung(1943), 4);
    RTX_CHECK_EQ(rtx::playerStartVsrRung(1944), off);  // 90% of 2160 and above: no super-resolution
    RTX_CHECK_EQ(rtx::playerStartVsrRung(2000), off);
    RTX_CHECK_EQ(rtx::playerStartVsrRung(2160), off);
    RTX_CHECK_EQ(rtx::playerStartVsrRung(1920), 4);    // portrait 1080x1920 decides by height: still below 1944
    RTX_CHECK_EQ(rtx::playerStartVsrRung(0), off);
    RTX_CHECK(rtx::playerStartAutoGear(1600) == (rtx::PlayerAutoGear{4, 0, false}));
}
RTX_TEST(playback_auto_gear_governor_steps_vsr_then_interp) {
    rtx::PlayerEnhancement autoGear;
    autoGear.target_fps = 60;
    // 1080p source: start rung 3 (2x q2). Below 95% of the 60 fps goal, VSR steps down first.
    const rtx::PlayerAutoGear start{3, 0, false};
    RTX_CHECK(rtx::nextPlayerAutoGear(autoGear, 24.0, 1080, start, 50.0) == (rtx::PlayerAutoGear{4, 0, false}));
    RTX_CHECK(rtx::nextPlayerAutoGear(autoGear, 24.0, 1080, start, 58.0) == start);
    // (a) once VSR left the start rung: restore it and switch RIFE to NVOFA.
    RTX_CHECK(rtx::nextPlayerAutoGear(autoGear, 24.0, 1080, {4, 0, false}, 50.0) == (rtx::PlayerAutoGear{3, 0, true}));
    RTX_CHECK(rtx::nextPlayerAutoGear(autoGear, 24.0, 1080, {4, 1, false}, 40.0) == (rtx::PlayerAutoGear{3, 1, true}));
    // After the one-time switch the ladder walks down to Off.
    RTX_CHECK(rtx::nextPlayerAutoGear(autoGear, 24.0, 1080, {3, 0, true}, 50.0) == (rtx::PlayerAutoGear{4, 0, true}));
    RTX_CHECK(rtx::nextPlayerAutoGear(autoGear, 24.0, 1080, {4, 0, true}, 50.0) == (rtx::PlayerAutoGear{5, 0, true}));
    RTX_CHECK(rtx::nextPlayerAutoGear(autoGear, 24.0, 1080, {3, 0, false}, 58.0) == (rtx::PlayerAutoGear{3, 0, false}));
    // VSR already Off: interpolation drops one factor, accepted because the goal falls from 60 to 48.
    const rtx::PlayerAutoGear vsr_off{rtx::kPlayerVsrRungCount - 1, 0, true};
    RTX_CHECK(rtx::nextPlayerAutoGear(autoGear, 24.0, 1080, vsr_off, 50.0) ==
              (rtx::PlayerAutoGear{rtx::kPlayerVsrRungCount - 1, 1, true}));
    // A 30 fps source needs factor 2 for 60 fps, so a drop cannot lower the goal and is refused.
    RTX_CHECK(rtx::nextPlayerAutoGear(autoGear, 30.0, 1080, vsr_off, 10.0) == vsr_off);
    // Factor 2 is the floor for a 24 fps source (goal 48 at factor 2).
    const rtx::PlayerAutoGear floor_gear{rtx::kPlayerVsrRungCount - 1, 2, true};
    RTX_CHECK(rtx::nextPlayerAutoGear(autoGear, 24.0, 1080, floor_gear, 10.0) == floor_gear);
    // A source that starts with VSR off goes straight to the RIFE-to-NVOFA switch.
    RTX_CHECK(rtx::nextPlayerAutoGear(autoGear, 24.0, 2160, {rtx::kPlayerVsrRungCount - 1, 0, false}, 50.0) ==
              (rtx::PlayerAutoGear{rtx::kPlayerVsrRungCount - 1, 0, true}));
    // Manual gears are never governed.
    rtx::PlayerEnhancement manual;
    manual.target_fps = 0;
    RTX_CHECK(rtx::nextPlayerAutoGear(manual, 24.0, 1080, start, 1.0) == start);
}
RTX_TEST(playback_peak_nits_from_display_or_default) {
    // Detected path: MaxFullFrameLuminance wins, MaxLuminance is the fallback, the gear maximum clamps.
    RTX_CHECK_EQ(rtx::playerPeakNitsFromDisplay(1000.0f, 1499.0f), (std::optional<double>(1000.0)));
    RTX_CHECK_EQ(rtx::playerPeakNitsFromDisplay(0.0f, 600.0f), (std::optional<double>(600.0)));
    RTX_CHECK_EQ(rtx::playerPeakNitsFromDisplay(6000.0f, 6000.0f), (std::optional<double>(4000.0)));
    // Failure path: an SDR display, an unreported value and NaN are unusable; the gears then keep 1000 nits.
    RTX_CHECK(!rtx::playerPeakNitsFromDisplay(80.0f, 80.0f).has_value());
    RTX_CHECK(!rtx::playerPeakNitsFromDisplay(0.0f, 0.0f).has_value());
    RTX_CHECK(!rtx::playerPeakNitsFromDisplay(std::numeric_limits<float>::quiet_NaN(), 0.0f).has_value());
    RTX_CHECK_EQ(rtx::playerPeakNits(std::optional<double>(1400.0)), 1400.0);
    RTX_CHECK_EQ(rtx::playerPeakNits(std::nullopt), 1000.0);
    // Explicit values clamp into the one shared range.
    RTX_CHECK_EQ(rtx::playerPeakNitsClamp(399), rtx::kPlayerPeakNitsMin);
    RTX_CHECK_EQ(rtx::playerPeakNitsClamp(400), 400);
    RTX_CHECK_EQ(rtx::playerPeakNitsClamp(4000), 4000);
    RTX_CHECK_EQ(rtx::playerPeakNitsClamp(4001), rtx::kPlayerPeakNitsMax);
    // The parameter schema publishes the same range the clamp enforces.
    const auto peak_meta = std::find_if(rtx::kParamDescriptors.begin(), rtx::kParamDescriptors.end(),
        [](const auto& entry) { return std::get<0>(std::get<0>(entry)) == "peakNits"; });
    RTX_REQUIRE(peak_meta != rtx::kParamDescriptors.end());
    RTX_CHECK_EQ(std::get<4>(std::get<0>(*peak_meta)), rtx::kPlayerPeakNitsMin);
    RTX_CHECK_EQ(std::get<5>(std::get<0>(*peak_meta)), rtx::kPlayerPeakNitsMax);
    // The probe itself is well-formed whenever this host reports a value (no output here: nothing reported).
    rtx::Logger logger = rtx::makeLogger();
    const std::optional<double> detected = rtx::PlaybackPipeline::detectDisplayPeakNits(logger, nullptr, nullptr);
    std::printf("[PLAYBACK] display peak nits: %s\n", detected ? std::to_string(*detected).c_str() : "not reported");
    RTX_CHECK(!detected || (*detected >= 400.0 && *detected <= 4000.0));
}

RTX_TEST(playback_heartbeat_stall_predicate) {
    RTX_CHECK(rtx::playbackHeartbeatStalled(10'000, 6'000, true, false, 3'000));
    RTX_CHECK(!rtx::playbackHeartbeatStalled(10'000, 6'000, false, false, 3'000));
    RTX_CHECK(!rtx::playbackHeartbeatStalled(10'000, 6'000, true, true, 3'000));
    RTX_CHECK(!rtx::playbackHeartbeatStalled(8'000, 6'000, true, false, 3'000));
}
// A GUI-style consumer for pipeline tests: polls the latest slot at the UI cadence and returns each ticket after
// a GPU delay, as PreviewViewport does through the retirement queue.
std::jthread startUiBorrower(const std::shared_ptr<PlaybackPipeline>& pipeline, std::atomic<uint64_t>& shown) {
    return std::jthread([pipeline, &shown](std::stop_token stop) {
        std::uint32_t last = 0xFFFFFFFFu;
        while (!stop.stop_requested()) {
            std::uint32_t slot = last;
            PreviewSlotBorrow borrowed;
            PlaybackFrameInfo frame;
            if (pipeline->borrow()(slot, borrowed, frame)) {
                last = slot;
                shown.fetch_add(1);
                std::this_thread::sleep_for(std::chrono::milliseconds(8));
                (*std::get<3>(borrowed))[slot].store(0, std::memory_order_release);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(16));
        }
    });
}
RTX_TEST(playback_gear_change_rebuilds_under_hold) {
    // ISSUE-026: every gear change rebuilds on the video worker under a hold, so no build runs beside a remaster
    // and lastError(nullptr) is read on one thread; the new bridge is warmed inside the hold, so the first frame
    // after a change is not stalled. A GUI-style borrower keeps taking frames throughout.
    auto bytes = readFixture(fixtureName(VideoCodec::H264));
    RTX_REQUIRE(bytes.has_value());
    std::unique_ptr<FfmpegDemuxer> demuxer = makeMemoryDemuxer(std::move(*bytes));
    RTX_REQUIRE(demuxer != nullptr);
    Result<MediaInfo> opened = demuxer->open("fixture.mkv");
    RTX_REQUIRE(opened.has_value());
    PlayerEnhancement gears;  // manual, plain bridge: no VSR, no TrueHDR, no interpolation
    gears.target_fps = 0;
    gears.truehdr = false;
    rtx::Logger logger = rtx::makeLogger();
    Result<std::shared_ptr<PlaybackPipeline>> created = PlaybackPipeline::create(logger, opened.value(), {}, gears, false);
    if (!created.has_value()) {
        RTX_SKIP("[SKIP-GPU] gear_change_under_hold: pipeline unavailable (%s)\n",
                    created.error().message.c_str());
        return;
    }
    std::shared_ptr<PlaybackPipeline> pipeline = std::move(created.value());
    PlaybackOptions options{Rational{25, 1}, 1.0, 5u, 0, /*enable_audio=*/false, /*null_sink=*/true, 0.0f};
    Result<std::unique_ptr<MediaPlaybackSession>> session_result =
        MediaPlaybackSession::create(logger, std::move(demuxer), opened.value(), pipeline->sink(), options);
    if (!session_result.has_value()) {
        RTX_SKIP("[SKIP-GPU] gear_change_under_hold: NVDEC session unavailable (%s)\n",
                    session_result.error().message.c_str());
        return;
    }
    std::unique_ptr<MediaPlaybackSession> session = std::move(session_result.value());
    std::atomic<int> holds{0};
    pipeline->setHold([&holds, player = session.get()](bool on) {
        if (on) holds.fetch_add(1);
        player->hold(on);
    });
    std::atomic<uint64_t> shown{0};
    std::jthread ui = startUiBorrower(pipeline, shown);
    const auto dropped = [&] { return telemetryU64(session->telemetry(), TelemetrySlot::FramesDropped); };
    // The 1 s fixture restarts from the top whenever it ends while we wait.
    const auto settle = [&](const std::function<bool()>& done, int milliseconds) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);
        while (!done()) {
            if (session->state() == PlaybackState::Ended) (void)session->play();
            if (std::chrono::steady_clock::now() > deadline) return false;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return true;
    };
    // Each step posts a gear change from "the UI thread", waits for it to apply, then sees motion again.
    const auto changeGear = [&](const PlayerEnhancement& next, const std::function<bool()>& applied, int expect_holds) {
        RTX_REQUIRE(settle([&] { return pipeline->framesPresented() >= 3u; }, 5000));
        const uint64_t before = pipeline->framesPresented();
        const uint64_t shown_before = shown.load();
        const uint64_t dropped_before = dropped();
        const auto posted = std::chrono::steady_clock::now();
        pipeline->request(next);
        session->setFrameInterpolation(PlaybackPipeline::interpolationFactor(next, opened.value()),
                                       pipeline->interpolator());
        // The caller only stores the request: the rebuild runs on the video worker.
        RTX_CHECK(std::chrono::steady_clock::now() - posted < std::chrono::milliseconds(50));
        RTX_REQUIRE(settle(applied, 20000));
        // An interpolation-only switch warms its bridge on the next frame, under its own hold, so wait for that hold.
        RTX_REQUIRE(settle([&] { return holds.load() >= expect_holds; }, 5000));
        RTX_CHECK_EQ(holds.load(), expect_holds);
        RTX_REQUIRE(settle([&] { return pipeline->framesPresented() > before + 2u; }, 10000));
        RTX_REQUIRE(settle([&] { return shown.load() > shown_before; }, 5000));
        // Warmed inside the hold: the first frame on the new bridge is on time.
        RTX_CHECK_EQ(dropped(), dropped_before);
        RTX_CHECK(session->lastError().code == ErrorCode::Ok);
        std::printf("[PLAYBACK] gear change applied (holds=%d) presented=%llu shown=%llu interpolated=%llu\n",
                    holds.load(), static_cast<unsigned long long>(pipeline->framesPresented()),
                    static_cast<unsigned long long>(shown.load()),
                    static_cast<unsigned long long>(pipeline->framesInterpolated()));
    };
    RTX_REQUIRE(session->play().has_value());
    RTX_REQUIRE(settle([&] { return pipeline->framesPresented() >= 3u; }, 5000));
    RTX_CHECK_EQ(holds.load(), 1);  // the first frame warms the bridge under a hold

    PlayerEnhancement vsr = gears;
    vsr.vsr_scale = PlayerVsrScale::X1_5;
    vsr.vsr_quality = 1;
    changeGear(vsr, [&] { return pipeline->applied().vsr_scale == PlayerVsrScale::X1_5; }, 2);

    // TrueHDR hands over from a bridge without it: the old bridge is released before the rebuild.
    PlayerEnhancement hdr = vsr;
    hdr.truehdr = true;
    changeGear(hdr, [&] { return pipeline->applied().truehdr; }, 3);

    // Back to the plain bridge: the TrueHDR bridge must go first.
    changeGear(gears, [&] { return !pipeline->applied().truehdr && pipeline->applied().vsr_scale == PlayerVsrScale::Off; }, 4);

    // NVOFA on the unchanged plain bridge: no rebuild, but the optical-flow session is created under a hold.
    PlayerEnhancement nvofa = gears;
    nvofa.interp = PlayerInterp::Nvofa;
    nvofa.interp_factor = 2;
    changeGear(nvofa, [&] { return pipeline->applied().interp == PlayerInterp::Nvofa; }, 5);
    RTX_REQUIRE(settle([&] { return pipeline->framesInterpolated() > 0u; }, 5000));

    // The user's pause and play survive the hold: play() during a hold takes effect on release, pause() during a
    // hold persists after it.
    session->pause();
    session->hold(true);
    RTX_REQUIRE(session->play().has_value());
    session->hold(false);
    RTX_CHECK_EQ(session->state(), PlaybackState::Playing);
    session->hold(true);
    session->pause();
    session->hold(false);
    RTX_CHECK_EQ(session->state(), PlaybackState::Paused);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));  // the frame in flight when the hold released lands first
    const uint64_t paused_at = pipeline->framesPresented();
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    RTX_CHECK_EQ(pipeline->framesPresented(), paused_at);
    RTX_REQUIRE(session->play().has_value());
    RTX_REQUIRE(settle([&] { return pipeline->framesPresented() > paused_at + 1u; }, 5000));
    RTX_CHECK_EQ(pipeline->framesFailed(), 0u);

    ui.request_stop();
    session.reset();
}

RTX_TEST(playback_stale_synthetic_frame_is_rejected) {
    // ARCH-07: a synthetic frame views the bridge's interp slot, so the present boundary must reject one whose
    // producing bridge generation is no longer active - before any plane is handed to the bridge.
    auto bytes = readFixture(fixtureName(VideoCodec::H264));
    RTX_REQUIRE(bytes.has_value());
    std::unique_ptr<FfmpegDemuxer> demuxer = makeMemoryDemuxer(std::move(*bytes));
    RTX_REQUIRE(demuxer != nullptr);
    Result<MediaInfo> opened = demuxer->open("fixture.mkv");
    RTX_REQUIRE(opened.has_value());
    PlayerEnhancement gears;  // plain bridge: no VSR, no TrueHDR, no interpolation
    gears.target_fps = 0;
    gears.truehdr = false;
    rtx::Logger logger = rtx::makeLogger();
    Result<std::shared_ptr<PlaybackPipeline>> created = PlaybackPipeline::create(logger, opened.value(), {}, gears, true);
    if (!created.has_value()) {
        RTX_SKIP("[SKIP-GPU] stale_synthetic_frame: pipeline unavailable (%s)\n", created.error().message.c_str());
        return;
    }
    std::shared_ptr<PlaybackPipeline> pipeline = std::move(created.value());
    RtxFrameDesc stale{};
    stale.slot_index = kSyntheticSlot;
    stale.fence_value = 0;  // the first bridge build already advanced the generation past 0
    stale.pitches[0] = 64;
    stale.pitches[1] = 64;
    stale.format = static_cast<int32_t>(RTX_PIXEL_NV12);
    const uint64_t before = pipeline->framesStale();
    RTX_CHECK(pipeline->presentFrame(stale, 0, 0).has_value());
    RTX_CHECK_EQ(pipeline->framesStale(), before + 1u);
}

RTX_TEST(playback_interpolation_factor_independent_of_bit_depth) {
    rtx::PlayerEnhancement autoGear;
    autoGear.target_fps = 60;
    rtx::MediaInfo sdr;
    sdr.frame_rate.num = 24;
    sdr.frame_rate.den = 1;
    rtx::MediaInfo hdr = sdr;
    hdr.bit_depth = 10;  // 10-bit sources interpolate too (P-3i); the method is chosen by the pipeline
    RTX_CHECK_EQ(rtx::PlaybackPipeline::interpolationFactor(autoGear, sdr), 3u);
    RTX_CHECK_EQ(rtx::PlaybackPipeline::interpolationFactor(autoGear, hdr), 3u);
}
RTX_TEST(playback_p010_interpolation_keeps_ten_bits) {
    NvidiaShim shim;
    std::string shim_err;
    RtxDiagnostics diag{};
    if (!shim.open(&shim_err) || shim.probe(&diag) != RTX_OK) {
        RTX_SKIP("[SKIP-GPU] p010_interpolation: rtx_shim unavailable\n");
        return;
    }
    NgxRemasterBridge loader;
    std::string bridge_err;
    if (!loader.open(&bridge_err) || !loader.hasPlaybackPackApi() || !loader.hasInterpP010ExApi()) {
        RTX_SKIP("[SKIP-GPU] p010_interpolation: rtx_ngx_bridge P010 interpolation ABI unavailable\n");
        return;
    }
    RtxNgxBridgeConfig cfg{};
    std::memcpy(cfg.luid, diag.device.luid, sizeof(cfg.luid));
    cfg.luid_node_mask = diag.device.luid_node_mask;
    cfg.input_width = 64;
    cfg.input_height = 64;
    cfg.output_width = 64;
    cfg.output_height = 64;
    cfg.reserved[0] = 1u;
    RtxNgxBridge* bridge = nullptr;
    if (loader.create(&cfg, &bridge) != RTX_OK || bridge == nullptr) {
        RTX_SKIP("[SKIP-GPU] p010_interpolation: headless bridge create unavailable\n");
        return;
    }
    constexpr uint32_t kW = 64u;
    constexpr uint32_t kH = 64u;
    constexpr uint32_t kPitch = kW * 2u;  // bytes: 16-bit samples
    std::vector<std::uint8_t> y_host(static_cast<size_t>(kPitch) * kH, 0u);
    std::vector<std::uint8_t> uv_host(static_cast<size_t>(kPitch) * (kH / 2u), 0u);
    const auto put = [](std::vector<std::uint8_t>& plane, uint32_t x, uint32_t row, uint32_t code) {
        const std::uint16_t sample = static_cast<std::uint16_t>(code << 6);
        std::memcpy(plane.data() + static_cast<size_t>(row) * kPitch + static_cast<size_t>(x) * 2u, &sample, 2u);
    };
    // Uniform planes keep the result independent of the estimated flow: every sample of a plane carries one code,
    // so warping displaces nothing but identical values. The codes are chosen so the two low bits only exist in
    // 10-bit samples.
    const auto fill = [&](std::vector<std::uint8_t>& plane, uint32_t rows, uint32_t code) {
        for (uint32_t y = 0; y < rows; ++y) {
            for (uint32_t x = 0; x < kW; ++x) put(plane, x, y, code);
        }
    };
    const auto upload = [&](uint32_t y_code, uint32_t uv_code, std::uint64_t* y_dev, std::uint64_t* uv_dev) {
        fill(y_host, kH, y_code);
        fill(uv_host, kH / 2u, uv_code);
        return loader.uploadFrame(bridge, y_host.data(), uv_host.data(), kPitch, kPitch, static_cast<int32_t>(kW),
                                  static_cast<int32_t>(kH), y_dev, uv_dev) == RTX_OK;
    };
    std::uint64_t y_first = 0, uv_first = 0;
    if (!upload(341u, 682u, &y_first, &uv_first)) {
        RTX_SKIP("[SKIP-GPU] p010_interpolation: uploadFrame unavailable\n");
        loader.releaseBridge(bridge);
        return;
    }
    const std::uint64_t plane = static_cast<std::uint64_t>(kPitch) * kH;
    const std::uint64_t out = loader.getInterpSlot(bridge, 0u, kPitch, kH);
    RTX_CHECK(out != 0);
    const auto packed_rows = [&](std::uint64_t y, std::uint64_t uv, std::uint32_t slot) {
        std::vector<std::uint8_t> rows(7680u * 1080u, 0u);  // above any ring pitch x height
        if (loader.playbackPack(bridge, y, uv, kPitch, kPitch, kW, kH, RTX_PIXEL_P010, 0, 0, slot) != RTX_OK ||
            loader.downloadPreview(bridge, rows.data(), rows.size()) != RTX_OK) {
            rows.clear();
        }
        return rows;
    };
    const std::vector<std::uint8_t> source_rows = packed_rows(y_first, uv_first, 0u);
    RTX_CHECK(!source_rows.empty());
    RTX_CHECK(std::any_of(source_rows.begin(), source_rows.end(), [](std::uint8_t b) { return b != 0u; }));
    // Identical frames reproduce the source at every phase, down to the two bits an 8-bit path would lose.
    for (const float alpha : {0.0f, 0.25f, 0.5f, 0.75f, 1.0f}) {
        RTX_CHECK_EQ(loader.interpolateP010Ex(bridge, y_first, uv_first, y_first, uv_first, kPitch, kW, kH,
                                             alpha, out, out + plane,
                                             /*temporal_hints=*/0, /*scene_max_sample_val=*/255),
                     RTX_OK);
        RTX_CHECK(packed_rows(out, out + plane, 1u) == source_rows);
    }
    // A half-way blend of two codes that share their top eight bits reaches the 10-bit midpoint only: 341 and 343
    // truncate to the same 8-bit sample, so a truncating path reproduces 340 instead of 342.
    std::uint64_t y_second = 0, uv_second = 0, y_mid = 0, uv_mid = 0;
    RTX_CHECK(upload(343u, 684u, &y_second, &uv_second));
    RTX_CHECK(upload(342u, 683u, &y_mid, &uv_mid));
    RTX_CHECK_EQ(loader.interpolateP010Ex(bridge, y_first, uv_first, y_second, uv_second, kPitch, kW, kH,
                                         0.5f, out, out + plane,
                                         /*temporal_hints=*/0, /*scene_max_sample_val=*/255),
                 RTX_OK);
    RTX_CHECK(packed_rows(out, out + plane, 1u) == packed_rows(y_mid, uv_mid, 2u));
    loader.releaseBridge(bridge);
}
RTX_TEST(playback_p010_warp_follows_texture) {
    NvidiaShim shim;
    std::string shim_err;
    RtxDiagnostics diag{};
    if (!shim.open(&shim_err) || shim.probe(&diag) != RTX_OK) {
        RTX_SKIP("[SKIP-GPU] p010_warp_texture: rtx_shim unavailable\n");
        return;
    }
    NgxRemasterBridge loader;
    std::string bridge_err;
    if (!loader.open(&bridge_err) || !loader.hasPlaybackPackApi() || !loader.hasInterpP010ExApi() ||
        !loader.hasBlockSadApi()) {
        RTX_SKIP("[SKIP-GPU] p010_warp_texture: rtx_ngx_bridge P010 interpolation ABI unavailable\n");
        return;
    }
    RtxNgxBridgeConfig cfg{};
    std::memcpy(cfg.luid, diag.device.luid, sizeof(cfg.luid));
    cfg.luid_node_mask = diag.device.luid_node_mask;
    cfg.input_width = 64;
    cfg.input_height = 64;
    cfg.output_width = 64;
    cfg.output_height = 64;
    cfg.reserved[0] = 1u;
    RtxNgxBridge* bridge = nullptr;
    if (loader.create(&cfg, &bridge) != RTX_OK || bridge == nullptr) {
        RTX_SKIP("[SKIP-GPU] p010_warp_texture: headless bridge create unavailable\n");
        return;
    }
    constexpr std::uint32_t kW = 64u;
    constexpr std::uint32_t kH = 64u;
    constexpr std::uint32_t kPitch = kW * 2u;  // bytes: 16-bit samples
    constexpr std::uint64_t kPlane = static_cast<std::uint64_t>(kPitch) * kH;

    // Deterministic, non-periodic texture: a sum of incommensurate low-frequency sinusoids plus a
    // mild high-frequency perturbation.  White noise makes NVOFA unstable, and a linear gradient
    // makes crossfade and the true intermediate frame identical, so neither can discriminate.
    const auto texture = [](int x, int y) {
        constexpr double kTau = 6.28318530717958647692;
        const double v = 512.0
            + 60.0 * std::sin(kTau * x / 37.0 + 0.4)
            + 45.0 * std::sin(kTau * y / 29.0 + 1.1)
            + 30.0 * std::sin(kTau * (x + 2 * y) / 53.0 + 2.3)
            + 15.0 * std::sin(kTau * (3 * x - y) / 17.0 + 0.9);
        return std::clamp(static_cast<int>(std::lround(v)), 64, 960);
    };
    // curr(x,y) = prev(x-4,y), left border replicated.  The true alpha=0.5 frame is prev shifted
    // by 2; the naive crossfade is (prev+curr)/2 at the same coordinate.
    const auto shifted = [&](int x, int y, int dx) { return texture(std::max(0, x - dx), y); };

    std::vector<std::uint8_t> y_host(static_cast<size_t>(kPitch) * kH, 0u);
    std::vector<std::uint8_t> uv_host(static_cast<size_t>(kPitch) * (kH / 2u), 0u);
    const auto put = [](std::vector<std::uint8_t>& plane, std::uint32_t x, std::uint32_t row, std::uint32_t code) {
        const std::uint16_t sample = static_cast<std::uint16_t>(std::min(code, 1023u) << 6);
        std::memcpy(plane.data() + static_cast<size_t>(row) * kPitch + static_cast<size_t>(x) * 2u, &sample, 2u);
    };
    for (std::uint32_t row = 0; row < kH / 2u; ++row) {
        for (std::uint32_t x = 0; x < kW; ++x) put(uv_host, x, row, 512u);  // neutral chroma
    }
    const auto fill_y = [&](auto sample) {
        for (std::uint32_t row = 0; row < kH; ++row) {
            for (std::uint32_t x = 0; x < kW; ++x) {
                put(y_host, x, row, static_cast<std::uint32_t>(sample(static_cast<int>(x), static_cast<int>(row))));
            }
        }
    };

    const std::uint64_t slot_prev = loader.getInterpSlot(bridge, 0u, kPitch, kH);
    const std::uint64_t slot_curr = loader.getInterpSlot(bridge, 1u, kPitch, kH);
    const std::uint64_t slot_out = loader.getInterpSlot(bridge, 2u, kPitch, kH);
    const std::uint64_t slot_scratch = loader.getInterpSlot(bridge, 3u, kPitch, kH);
    RTX_REQUIRE(slot_prev != 0 && slot_curr != 0 && slot_out != 0 && slot_scratch != 0);

    // Materialise a host texture into a device slot through the bridge itself: with identical
    // inputs and alpha=1 the warp is an exact copy of the frame.
    const auto store = [&](auto sample, std::uint64_t dst) {
        fill_y(sample);
        std::uint64_t y_dev = 0, uv_dev = 0;
        if (loader.uploadFrame(bridge, y_host.data(), uv_host.data(), kPitch, kPitch, static_cast<int32_t>(kW),
                               static_cast<int32_t>(kH), &y_dev, &uv_dev) != RTX_OK) {
            return false;
        }
        return loader.interpolateP010Ex(bridge, y_dev, uv_dev, y_dev, uv_dev, kPitch, kW, kH, 1.0f,
                                        dst, dst + kPlane, /*temporal_hints=*/0, /*scene_max_sample_val=*/255) == RTX_OK;
    };
    RTX_REQUIRE(store([&](int x, int y) { return texture(x, y); }, slot_prev));
    RTX_REQUIRE(store([&](int x, int y) { return shifted(x, y, 4); }, slot_curr));

    std::uint64_t preview_ptr = 0;
    std::uint32_t preview_pitch = 0;
    RTX_REQUIRE(loader.previewBuffer(bridge, 0u, &preview_ptr, &preview_pitch) == RTX_OK);
    RTX_REQUIRE(preview_pitch >= kW * 4u);

    // Pack a P010 frame into the preview ring and read the R10G10B10A2 words back (the only D2H
    // route the bridge ABI exposes; no raw P010 readback exists).
    const auto pack_frame = [&](std::uint64_t y, std::uint64_t uv, std::uint32_t slot) {
        std::vector<std::uint32_t> pixels(static_cast<size_t>(kW) * kH, 0u);
        std::vector<std::uint8_t> rows(static_cast<size_t>(preview_pitch) * kH, 0u);
        if (loader.playbackPack(bridge, y, uv, kPitch, kPitch, kW, kH, RTX_PIXEL_P010, 0, 0, slot) != RTX_OK ||
            loader.downloadPreview(bridge, rows.data(), rows.size()) != RTX_OK) {
            return pixels;
        }
        for (std::uint32_t row = 0; row < kH; ++row) {
            std::memcpy(pixels.data() + static_cast<size_t>(row) * kW,
                        rows.data() + static_cast<size_t>(row) * preview_pitch, kW * 4u);
        }
        return pixels;
    };

    const auto prev_pixels = pack_frame(slot_prev, slot_prev + kPlane, 0u);
    const auto curr_pixels = pack_frame(slot_curr, slot_curr + kPlane, 1u);
    RTX_CHECK(std::any_of(prev_pixels.begin(), prev_pixels.end(), [](std::uint32_t w) { return w != 0u; }));

    // Endpoints are flow-independent: they only prove the prev/curr wiring.
    RTX_CHECK_EQ(loader.interpolateP010Ex(bridge, slot_prev, slot_prev + kPlane, slot_curr, slot_curr + kPlane,
                                          kPitch, kW, kH, 0.0f, slot_out, slot_out + kPlane, 0, 255),
                 RTX_OK);
    const auto out_zero = pack_frame(slot_out, slot_out + kPlane, 2u);
    std::printf("[p010-warp] alpha=0 matches prev: %d\n", out_zero == prev_pixels ? 1 : 0);
    RTX_CHECK(out_zero == prev_pixels);
    RTX_CHECK_EQ(loader.interpolateP010Ex(bridge, slot_prev, slot_prev + kPlane, slot_curr, slot_curr + kPlane,
                                          kPitch, kW, kH, 1.0f, slot_out, slot_out + kPlane, 0, 255),
                 RTX_OK);
    const auto out_one = pack_frame(slot_out, slot_out + kPlane, 2u);
    std::printf("[p010-warp] alpha=1 matches curr: %d\n", out_one == curr_pixels ? 1 : 0);
    RTX_CHECK(out_one == curr_pixels);

    RTX_CHECK_EQ(loader.interpolateP010Ex(bridge, slot_prev, slot_prev + kPlane, slot_curr, slot_curr + kPlane,
                                          kPitch, kW, kH, 0.5f, slot_out, slot_out + kPlane, 0, 255),
                 RTX_OK);
    // The Core ShotGroupSegmenter is the only scene-cut owner; this pair must not read as a cut,
    // otherwise the warp would be bypassed in production and the test would prove nothing.
    std::array<std::uint32_t, 64> block_sad{};
    const RtxResult sad_status = loader.lastBlockSad(bridge, block_sad.data());
    RTX_CHECK_EQ(sad_status, RTX_OK);
    if (sad_status == RTX_OK) {
        ShotGroupSegmenter probe = makeShotSegmenter();
        const auto decision = evaluateShot(probe, block_sad, static_cast<int>(kW), static_cast<int>(kH), 255);
        std::printf("[p010-warp] block-SAD scene-cut=%d\n", std::get<0>(decision) ? 1 : 0);
        RTX_CHECK(!std::get<0>(decision));
    }
    const auto warp_pixels = pack_frame(slot_out, slot_out + kPlane, 2u);

    RTX_REQUIRE(store([&](int x, int y) { return shifted(x, y, 2); }, slot_scratch));
    const auto mid_pixels = pack_frame(slot_scratch, slot_scratch + kPlane, 0u);
    RTX_REQUIRE(store([&](int x, int y) { return (texture(x, y) + shifted(x, y, 4) + 1) / 2; }, slot_scratch));
    const auto cross_pixels = pack_frame(slot_scratch, slot_scratch + kPlane, 0u);

    const auto mae = [&](const std::vector<std::uint32_t>& a, const std::vector<std::uint32_t>& b) {
        double sum = 0.0;
        size_t count = 0;
        for (std::uint32_t row = 8u; row + 8u < kH; ++row) {
            for (std::uint32_t x = 8u; x + 8u < kW; ++x) {
                const size_t i = static_cast<size_t>(row) * kW + x;
                sum += std::abs(static_cast<int>(a[i] & 0x3ffu) - static_cast<int>(b[i] & 0x3ffu));
                ++count;
            }
        }
        return count == 0 ? 0.0 : sum / static_cast<double>(count);
    };
    const double warp_mae = mae(warp_pixels, mid_pixels);
    const double cross_mae = mae(cross_pixels, mid_pixels);
    std::printf("[p010-warp] MAE vs true intermediate: warp=%.3f crossfade=%.3f\n", warp_mae, cross_mae);
    RTX_CHECK(warp_mae < cross_mae);
    loader.releaseBridge(bridge);
}
RTX_TEST(playback_decode_ahead_queue_bounded_deque) {
    std::deque<DecodeAheadSlot> queue;
    const uint32_t capacity = 4u;
    RTX_CHECK_EQ(capacity, 4u);
    RtxFrameDesc frame{};
    for (uint32_t i = 0; i < 4; ++i) {
        frame.pts = static_cast<int32_t>(i * 3750);
        frame.slot_index = i;
        RTX_CHECK(pushDecodeSlot(queue, capacity, frame, static_cast<int64_t>(i) * (kSecond / 24)));
    }
    RTX_CHECK_EQ(queue.size(), capacity);
    frame.pts = 99999;
    RTX_CHECK(!pushDecodeSlot(queue, capacity, frame, 0));  // 有界：满队列拒绝而不是扩容
    RTX_CHECK_EQ(queue.size(), 4u);

    for (uint32_t i = 0; i < 4; ++i) {
        RTX_REQUIRE(!queue.empty());
        auto& [q_desc, q_pts, q_gen] = queue.front();
        RTX_CHECK_EQ(q_desc.pts, static_cast<int64_t>(i) * 3750);
        RTX_CHECK_EQ(q_desc.slot_index, static_cast<uint64_t>(i));
        RTX_CHECK_EQ(q_pts, static_cast<int64_t>(i) * (kSecond / 24));
        RTX_CHECK_EQ(q_gen, 0ULL);
        q_gen = 100 + i;
        queue.pop_front();
    }
    RTX_CHECK(queue.empty());

    const uint32_t wide = 6u;
    RTX_CHECK_EQ(wide, 6u);
    for (int round = 0; round < 5; ++round) {
        for (uint32_t i = 0; i < wide; ++i) {
            frame.pts = static_cast<int32_t>(round * 100 + i);
            RTX_CHECK(pushDecodeSlot(queue, wide, frame, frame.pts));
        }
        RTX_CHECK_EQ(queue.size(), wide);
        for (uint32_t i = 0; i < wide; ++i) {
            { const auto& [q_desc, q_pts, q_gen] = queue.front(); (void)q_pts;(void)q_gen; RTX_CHECK_EQ(q_desc.pts, static_cast<int64_t>(round) * 100 + i); }
            queue.pop_front();
        }
    }

    RTX_CHECK(pushDecodeSlot(queue, wide, frame, 1));
    RTX_CHECK(pushDecodeSlot(queue, wide, frame, 2));
    queue.clear();
    RTX_CHECK(queue.empty());
    RTX_CHECK(pushDecodeSlot(queue, wide, frame, 3));
}
RTX_TEST(playback_gop_seek_preroll) {
    FakeDemuxer demuxer;
    GopSeekScheduler scheduler = makeGopSeekScheduler(demuxer.asSeekFn(), Rational{1, 90000});
    RTX_CHECK(!gopSeekActive(scheduler));
    RTX_CHECK(gopSeekAccepting(scheduler, 0));
    RTX_CHECK(gopSeekAccepting(scheduler, -kSecond));

    const int64_t target = kSecond + kSecond / 2;
    RTX_REQUIRE(gopSeekTo(scheduler, target).has_value());
    RTX_CHECK(gopSeekActive(scheduler));
    RTX_CHECK_EQ(gopSeekTarget(scheduler), target);
    RTX_CHECK_EQ(demuxer.seek_calls, 1);
    RTX_CHECK_EQ(demuxer.last_seek_pts, 135000LL);

    FakeDemuxer ms_demuxer;
    GopSeekScheduler ms_scheduler = makeGopSeekScheduler(ms_demuxer.asSeekFn(), Rational{1, 1000});
    RTX_REQUIRE(gopSeekTo(ms_scheduler, target).has_value());
    RTX_CHECK_EQ(ms_demuxer.last_seek_pts, 1500LL);

    FakeDemuxer odd_demuxer;
    GopSeekScheduler odd_scheduler = makeGopSeekScheduler(odd_demuxer.asSeekFn(), Rational{1, 15360});
    RTX_REQUIRE(gopSeekTo(odd_scheduler, static_cast<int64_t>((kFlicksPerSecond + 15359ULL) / 15360ULL)).has_value());
    RTX_CHECK_EQ(odd_demuxer.last_seek_pts, 1LL);

    RTX_CHECK(!gopSeekAccepting(scheduler, 0));
    RTX_CHECK(!gopSeekAccepting(scheduler, kSecond / 2));
    RTX_CHECK(!gopSeekAccepting(scheduler, target - 1));
    RTX_CHECK_EQ(gopSeekPrerollSkipped(scheduler), 3ULL);
    RTX_CHECK(gopSeekAccepting(scheduler, target));
    RTX_CHECK(!gopSeekActive(scheduler));
    RTX_CHECK(gopSeekAccepting(scheduler, target + kSecond));
    RTX_CHECK_EQ(gopSeekPrerollSkipped(scheduler), 3ULL);

    RTX_REQUIRE(gopSeekTo(scheduler, 2 * kSecond).has_value());
    RTX_CHECK(!gopSeekAccepting(scheduler, 0));
    gopSeekCancel(scheduler);
    RTX_CHECK(!gopSeekActive(scheduler));
    RTX_CHECK_EQ(gopSeekPrerollSkipped(scheduler), 0ULL);
    RTX_CHECK(gopSeekAccepting(scheduler, 0));

    demuxer.fail_seek = true;
    const Result<void> failed = gopSeekTo(scheduler, 3 * kSecond);
    RTX_CHECK(!failed.has_value());
    RTX_CHECK_EQ(failed.error().code, ErrorCode::Io);
    RTX_CHECK(!gopSeekActive(scheduler));

    GopSeekScheduler broken = makeGopSeekScheduler(demuxer.asSeekFn(), Rational{1, 0});
    RTX_CHECK(!gopSeekTo(broken, kSecond).has_value());
}
RTX_TEST(playback_telemetry_seqlock) {
    AtomicTelemetryBus bus{};
    TelemetrySnapshot zero = telemetryRead(bus);
    RTX_CHECK_EQ(telemetryU64(zero, TelemetrySlot::FramesDecoded), 0ULL);
    RTX_CHECK_EQ(telemetryI64(zero, TelemetrySlot::PlayheadFlicks), 0LL);
    RTX_CHECK_EQ(telemetryU32(zero, TelemetrySlot::CurrentFpsX100), 0u);

    TelemetrySnapshot value{};
    telemetrySetU64(value, TelemetrySlot::FramesDecoded, 1234);
    telemetrySetU64(value, TelemetrySlot::FramesRendered, 1200);
    telemetrySetU64(value, TelemetrySlot::FramesDropped, 34);
    telemetrySetU32(value, TelemetrySlot::CurrentFpsX100, 5994);
    telemetrySetI64(value, TelemetrySlot::AvDriftUs, -12345);
    telemetrySetU64(value, TelemetrySlot::VramUsedBytes, 6ULL * 1024 * 1024 * 1024);
    telemetrySetU64(value, TelemetrySlot::VramBudgetBytes, 8ULL * 1024 * 1024 * 1024);
    telemetrySetI64(value, TelemetrySlot::PlayheadFlicks, 42 * kSecond);
    telemetrySetU64(value, TelemetrySlot::SequenceEpoch, 7);
    telemetryPublish(bus, value);
    const TelemetrySnapshot back = telemetryRead(bus);
    RTX_CHECK_EQ(telemetryU64(back, TelemetrySlot::FramesDecoded), 1234ULL);
    RTX_CHECK_EQ(telemetryU64(back, TelemetrySlot::FramesRendered), 1200ULL);
    RTX_CHECK_EQ(telemetryU64(back, TelemetrySlot::FramesDropped), 34ULL);
    RTX_CHECK_EQ(telemetryU32(back, TelemetrySlot::CurrentFpsX100), 5994u);
    RTX_CHECK_EQ(telemetryI64(back, TelemetrySlot::AvDriftUs), -12345LL);
    RTX_CHECK_EQ(telemetryU64(back, TelemetrySlot::VramUsedBytes), 6ULL * 1024 * 1024 * 1024);
    RTX_CHECK_EQ(telemetryU64(back, TelemetrySlot::VramBudgetBytes), 8ULL * 1024 * 1024 * 1024);
    RTX_CHECK_EQ(telemetryI64(back, TelemetrySlot::PlayheadFlicks), 42 * kSecond);
    RTX_CHECK_EQ(telemetryU64(back, TelemetrySlot::SequenceEpoch), 7ULL);

    TelemetrySnapshot consistent{};
    telemetryPublish(bus, consistent);
    std::atomic<bool> stop{false};
    std::atomic<uint64_t> reads{0};
    std::atomic<uint64_t> torn{0};
    std::thread writer([&] {
        for (uint64_t i = 1; !stop.load(std::memory_order_relaxed); ++i) {
            TelemetrySnapshot snapshot{};
            telemetrySetU64(snapshot, TelemetrySlot::FramesDecoded, i);
            telemetrySetU64(snapshot, TelemetrySlot::FramesRendered, i);
            telemetrySetU64(snapshot, TelemetrySlot::FramesDropped, 0);
            telemetrySetI64(snapshot, TelemetrySlot::PlayheadFlicks, static_cast<int64_t>(i) * (kSecond / 24));
            telemetrySetU64(snapshot, TelemetrySlot::SequenceEpoch, i);
            telemetrySetU32(snapshot, TelemetrySlot::CurrentFpsX100, 2400);
            telemetryPublish(bus, snapshot);
        }
    });
    std::thread reader([&] {
        while (!stop.load(std::memory_order_relaxed)) {
            const TelemetrySnapshot snapshot = telemetryRead(bus);
            const uint64_t dec = telemetryU64(snapshot, TelemetrySlot::FramesDecoded);
            if (dec != telemetryU64(snapshot, TelemetrySlot::FramesRendered) ||
                dec != telemetryU64(snapshot, TelemetrySlot::SequenceEpoch) ||
                telemetryI64(snapshot, TelemetrySlot::PlayheadFlicks) !=
                    static_cast<int64_t>(dec) * (kSecond / 24)) {
                torn.fetch_add(1, std::memory_order_relaxed);
            }
            reads.fetch_add(1, std::memory_order_relaxed);
        }
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(120));
    stop.store(true, std::memory_order_relaxed);
    writer.join();
    reader.join();
    RTX_CHECK(reads.load() > 100);
    RTX_CHECK_EQ(torn.load(), 0ULL);
    RTX_CHECK(telemetryU64(telemetryRead(bus), TelemetrySlot::FramesDecoded) > 0ULL);
}
RTX_TEST(playback_wasapi_shared_mode_master_clock) {
#if defined(_WIN32)
    Result<std::unique_ptr<WasapiAudioOutput>> created = WasapiAudioOutput::create();
    if (!created.has_value()) {
        RTX_SKIP("[SKIP-AUDIO] playback_wasapi_shared_mode_master_clock: no render endpoint (%s)\n",
                    created.error().message.c_str());
        return;
    }
    std::unique_ptr<WasapiAudioOutput> audio = std::move(created.value());
    const uint32_t rate = audio->sampleRate();
    const uint32_t channels = audio->channels();
    RTX_CHECK(rate >= 8000 && rate <= 384000);
    RTX_CHECK(channels >= 1 && channels <= 8);
    RTX_CHECK_EQ(audio->reconnects(), 0ULL);
    RTX_CHECK_EQ(audio->writtenFrames(), 0ULL);

    audio->anchor(3 * kSecond);
    RTX_CHECK_EQ(audio->masterFlicks(), 3 * kSecond);
    RTX_CHECK(!audio->running());

    const size_t frames = static_cast<size_t>(rate) / 10;
    // Phase 11.3-R: 写入 0.0f 全静音缓冲（-inf dB），完全消除单测执行时的 440 Hz 扬声器嘟嘟声
    std::vector<float> interleaved(frames * channels, 0.0f);
    audio->resume();
    RTX_CHECK(audio->running());
    uint32_t consumed = 0;
    RTX_REQUIRE(waitFor([&] {
        Result<uint32_t> written = audio->write(interleaved);
        if (!written.has_value()) {
            return false;
        }
        consumed += written.value();
        return consumed >= frames;
    }, 3000));
    RTX_CHECK(waitFor([&] {
        return audio->writtenFrames() >= static_cast<uint64_t>(consumed);
    }, 3000));

    RTX_CHECK(waitFor([&] { return audio->masterFlicks() > 3 * kSecond; }, 3000));
    const auto window_start = std::chrono::steady_clock::now();
    const int64_t first = audio->masterFlicks();
    while (std::chrono::steady_clock::now() - window_start < std::chrono::milliseconds(30)) {
        Result<uint32_t> more = audio->write(interleaved);
        if (more.has_value()) {
            consumed += more.value();
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    const int64_t second = audio->masterFlicks();
    RTX_CHECK(second > first);
    const int64_t delta = second - first;
    RTX_CHECK(delta > kSecond * 15 / 1000);
    RTX_CHECK(delta < kSecond * 80 / 1000);

    audio->pause();
    RTX_CHECK(!audio->running());
    const int64_t held = audio->masterFlicks();
    std::this_thread::sleep_for(std::chrono::milliseconds(25));
    RTX_CHECK_EQ(audio->masterFlicks(), held);
    audio->resume();
    RTX_CHECK(waitFor([&] {
        Result<uint32_t> more = audio->write(interleaved);
        if (more.has_value()) {
            consumed += more.value();
        }
        return audio->masterFlicks() > held;
    }, 3000));

    audio->flush();
    RTX_CHECK_EQ(audio->reconnects(), 0ULL);

    if (channels > 1) {
        std::vector<float> ragged(channels + 1, 0.0f);
        RTX_CHECK(!audio->write(ragged).has_value());
    }
#else
    RTX_SKIP("[SKIP-AUDIO] playback_wasapi_shared_mode_master_clock: WASAPI is Windows-only\n");
#endif
}
RTX_TEST(playback_session_native_decode_h264_hevc_av1) {
    const VideoCodec codecs[] = {VideoCodec::H264, VideoCodec::HEVC, VideoCodec::AV1};
    const char* names[] = {"h264", "hevc", "av1"};
    bool any_ran = false;

    for (size_t index = 0; index < 3; ++index) {
        auto bytes = readFixture(fixtureName(codecs[index]));
        RTX_REQUIRE(bytes.has_value());
        std::unique_ptr<FfmpegDemuxer> demuxer = makeMemoryDemuxer(std::move(*bytes));
        RTX_REQUIRE(demuxer != nullptr);
        Result<MediaInfo> opened = demuxer->open("fixture.mkv");
        RTX_REQUIRE(opened.has_value());
        RTX_CHECK(opened.value().codec == codecs[index]);
        RTX_CHECK_EQ(opened.value().width, 320);
        RTX_CHECK_EQ(opened.value().height, 240);
        RTX_CHECK_EQ(opened.value().frame_rate.num, 25);
        RTX_CHECK(opened.value().primary_audio_index >= 0);

        CountingSink sink;
        PlaybackOptions options{Rational{25, 1}, 1.0, 5u, 0, true, /*null_sink=*/true, /*audio_gain=*/0.0f};
        rtx::Logger logger = rtx::makeLogger();
        Result<std::unique_ptr<MediaPlaybackSession>> created =
            MediaPlaybackSession::create(logger, std::move(demuxer), opened.value(), sink.asSink(), options);
        if (!created.has_value()) {
            RTX_SKIP("[SKIP-GPU] %s: NVDEC session unavailable (%s)\n", names[index],
                        created.error().message.c_str());
            continue;
        }
        any_ran = true;
        std::unique_ptr<MediaPlaybackSession> session = std::move(created.value());
        RTX_CHECK(session->state() == PlaybackState::Idle);
        RTX_CHECK_EQ(session->playheadFlicks(), 0LL);

        RTX_REQUIRE(session->play().has_value());
        RTX_CHECK(waitFor([&] { return session->state() == PlaybackState::Ended; }, 15000));
        const TelemetrySnapshot done = session->telemetry();
        const uint64_t dec = telemetryU64(done, TelemetrySlot::FramesDecoded);
        const uint64_t ren = telemetryU64(done, TelemetrySlot::FramesRendered);
        const uint64_t drp = telemetryU64(done, TelemetrySlot::FramesDropped);
        const int64_t ph = telemetryI64(done, TelemetrySlot::PlayheadFlicks);
        std::printf("[PLAYBACK] %s decoded=%llu rendered=%llu dropped=%llu fps_x100=%u "
                    "playhead_flicks=%lld audio=%d\n",
                    names[index], static_cast<unsigned long long>(dec),
                    static_cast<unsigned long long>(ren),
                    static_cast<unsigned long long>(drp), telemetryU32(done, TelemetrySlot::CurrentFpsX100),
                    static_cast<long long>(ph),
                    session->audioActive() ? 1 : 0);
        RTX_CHECK(dec >= 25);
        RTX_CHECK(ren > 0);
        RTX_CHECK(ren + drp <= dec);
        RTX_CHECK(ph > 0);
        {
            std::lock_guard<std::mutex> lock(sink.mutex);
            RTX_CHECK(sink.presented == ren);
            RTX_CHECK(sink.last_fence > 0);
            RTX_CHECK(std::is_sorted(sink.deadlines.begin(), sink.deadlines.end()));
        }
        const uint64_t epoch_before_replay = telemetryU64(session->telemetry(), TelemetrySlot::SequenceEpoch);
        RTX_REQUIRE(session->play().has_value());
        RTX_CHECK(waitFor([&] {
            return telemetryU64(session->telemetry(), TelemetrySlot::SequenceEpoch) > epoch_before_replay &&
                   session->playheadFlicks() > 0;
        }, 5000));
        session->pause();
        RTX_CHECK(session->state() == PlaybackState::Paused);
        int64_t settled = session->playheadFlicks();
        RTX_CHECK(waitFor([&] {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            const int64_t current = session->playheadFlicks();
            const bool stable = current == settled;
            settled = current;
            return stable;
        }, 2000));
        const int64_t held = settled;
        std::this_thread::sleep_for(std::chrono::milliseconds(60));
        RTX_CHECK_EQ(session->playheadFlicks(), held);

        const int64_t target = kSecond * 3 / 5;
        const uint64_t decoded_before_seek = telemetryU64(session->telemetry(), TelemetrySlot::FramesDecoded);
        RTX_REQUIRE(session->seek(target).has_value());
        RTX_CHECK(session->playheadFlicks() >= target);
        RTX_CHECK(session->playheadFlicks() < target + kSecond / 25 + 1);
        RTX_CHECK(telemetryU64(session->telemetry(), TelemetrySlot::FramesDecoded) >= decoded_before_seek + 4);
        RTX_CHECK_EQ(session->playheadFlicks(), target);

        const int64_t frame_interval = kSecond / 25;
        const int64_t before_step = session->playheadFlicks();
        RTX_REQUIRE(session->stepFrame(1).has_value());
        RTX_CHECK_EQ(session->playheadFlicks(), before_step + frame_interval);
        RTX_REQUIRE(session->stepFrame(-1).has_value());
        RTX_CHECK_EQ(session->playheadFlicks(), before_step);

        std::atomic<int> interp_calls{0};
        session->setFrameInterpolation(3, [&interp_calls](const RtxFrameDesc& prev, const RtxFrameDesc&, uint32_t factor,
                                                          std::span<RtxFrameDesc> out) -> std::expected<uint32_t, FrameOutcome> {
            interp_calls.fetch_add(1);
            for (auto& frame : out) frame = prev;
            return factor;
        });
        RTX_REQUIRE(session->seek(target).has_value());
        RTX_CHECK_EQ(session->playheadFlicks(), before_step);
        const int calls_before_back = interp_calls.load();
        RTX_REQUIRE(session->stepFrame(-1).has_value());
        RTX_CHECK_EQ(interp_calls.load(), calls_before_back);
        RTX_REQUIRE(session->seek(target).has_value());
        RTX_REQUIRE(session->stepFrame(1).has_value());
        RTX_CHECK_EQ(session->playheadFlicks(), before_step + frame_interval / 3);
        RTX_REQUIRE(session->stepFrame(1).has_value());
        RTX_CHECK_EQ(session->playheadFlicks(), before_step + frame_interval * 2 / 3);
        RTX_REQUIRE(session->stepFrame(1).has_value());
        RTX_CHECK_EQ(session->playheadFlicks(), before_step + frame_interval);
        session->setFrameInterpolation(1, nullptr);

        const uint64_t epoch_before = telemetryU64(session->telemetry(), TelemetrySlot::SequenceEpoch);
        session->setSpeed(2.0);
        RTX_REQUIRE(session->play().has_value());
        RTX_CHECK(waitFor([&] { return session->playheadFlicks() > before_step; }, 5000));
        session->setSpeed(0.25);
        RTX_REQUIRE(session->seek(kSecond / 2).has_value());
        RTX_CHECK(telemetryU64(session->telemetry(), TelemetrySlot::SequenceEpoch) > epoch_before);
        session->pause();

        RTX_REQUIRE(session->seek(-5 * kSecond).has_value());
        RTX_CHECK(session->playheadFlicks() >= 0);
        RTX_REQUIRE(session->seek(100 * kSecond).has_value());
    }
    auto corrupted = readFixture(fixtureName(VideoCodec::H264));
    RTX_REQUIRE(corrupted.has_value());
    const size_t mid = corrupted->size() / 2;
    (*corrupted)[mid] = static_cast<uint8_t>((*corrupted)[mid] ^ 0xFF);
    (*corrupted)[mid + 7] = static_cast<uint8_t>((*corrupted)[mid + 7] ^ 0x5A);
    std::unique_ptr<FfmpegDemuxer> corrupt_demuxer = makeMemoryDemuxer(std::move(*corrupted));
    RTX_REQUIRE(corrupt_demuxer != nullptr);
    Result<MediaInfo> corrupt_opened = corrupt_demuxer->open("corrupt.mkv");
    if (!corrupt_opened.has_value()) {
        std::printf("[PLAYBACK] corrupt-h264 rejected by demuxer: %s\n",
                    corrupt_opened.error().toString().c_str());
        return;
    }
    PlaybackOptions corrupt_options{Rational{24, 1}, 1.0, 5u, 0, false, /*null_sink=*/true, /*audio_gain=*/0.0f};
    CountingSink corrupt_sink;
    rtx::Logger logger = rtx::makeLogger();
    Result<std::unique_ptr<MediaPlaybackSession>> corrupt_session = MediaPlaybackSession::create(
        logger, std::move(corrupt_demuxer), corrupt_opened.value(), corrupt_sink.asSink(), corrupt_options);
    if (!corrupt_session.has_value()) {
        RTX_SKIP("[SKIP-GPU] corruption injection: NVDEC session unavailable (%s)\n",
                    corrupt_session.error().message.c_str());
        return;
    }
    RTX_REQUIRE(corrupt_session.value()->play().has_value());
    RTX_CHECK(waitFor([&] {
        const PlaybackState state = corrupt_session.value()->state();
        return state == PlaybackState::Ended || state == PlaybackState::Failed;
    }, 15000));
    const Error corrupt_error = corrupt_session.value()->lastError();
    std::printf("[PLAYBACK] corrupt-h264 decoded=%llu rendered=%llu state=%d error=%s\n",
                static_cast<unsigned long long>(telemetryU64(corrupt_session.value()->telemetry(), TelemetrySlot::FramesDecoded)),
                static_cast<unsigned long long>(telemetryU64(corrupt_session.value()->telemetry(), TelemetrySlot::FramesRendered)),
                static_cast<int>(corrupt_session.value()->state()), corrupt_error.toString().c_str());
    // NVDEC tolerates this fixture's bit flips and a truncated container just reaches EOF, so the test cannot
    // force a decode error; what it can prove is that the two end states never mix: EOF carries Ok, failure Io.
    if (corrupt_session.value()->state() == PlaybackState::Failed) {
        RTX_CHECK(corrupt_error.code == ErrorCode::Io);
    } else {
        RTX_CHECK(corrupt_session.value()->state() == PlaybackState::Ended);
        RTX_CHECK(corrupt_error.code == ErrorCode::Ok);
    }

    if (!any_ran) {
        RTX_SKIP("[SKIP-GPU] playback_session_native_decode_h264_hevc_av1: no NVDEC host\n");
    }
}
RTX_TEST(playback_session_fence_gated_slot_retirement) {
    auto bytes = readFixture(fixtureName(VideoCodec::H264));
    RTX_REQUIRE(bytes.has_value());
    std::unique_ptr<FfmpegDemuxer> demuxer = makeMemoryDemuxer(std::move(*bytes));
    RTX_REQUIRE(demuxer != nullptr);
    Result<MediaInfo> opened = demuxer->open("fixture.mkv");
    RTX_REQUIRE(opened.has_value());

    GatedFenceSink sink;
    PlaybackOptions options{Rational{24, 1}, 1.0, 4u, 0, false, /*null_sink=*/true, /*audio_gain=*/0.0f};
    rtx::Logger logger = rtx::makeLogger();
    Result<std::unique_ptr<MediaPlaybackSession>> created =
        MediaPlaybackSession::create(logger, std::move(demuxer), opened.value(), sink.asSink(), options);
    if (!created.has_value()) {
        RTX_SKIP("[SKIP-GPU] fence retirement: NVDEC session unavailable (%s)\n",
                    created.error().message.c_str());
        return;
    }
    std::unique_ptr<MediaPlaybackSession> session = std::move(created.value());
    RTX_CHECK(!session->audioActive());
    RTX_REQUIRE(session->play().has_value());

    RTX_CHECK(waitFor([&] {
        std::lock_guard<std::mutex> lock(sink.mutex);
        return sink.presented >= 1;
    }, 10000));
    std::this_thread::sleep_for(std::chrono::milliseconds(120));
    {
        std::lock_guard<std::mutex> lock(sink.mutex);
        RTX_CHECK_EQ(sink.presented, 1ULL);
        RTX_CHECK_EQ(sink.issued, 1ULL);
    }
    RTX_CHECK_EQ(telemetryU64(session->telemetry(), TelemetrySlot::FramesRendered), 1ULL);

    RTX_CHECK(waitFor([&] {
        sink.release(sink.issued);
        std::lock_guard<std::mutex> lock(sink.mutex);
        return sink.presented >= 4;
    }, 10000));
    {
        std::lock_guard<std::mutex> lock(sink.mutex);
        RTX_CHECK(sink.issued >= 4);
    }
    RTX_CHECK(waitFor([&] {
        sink.release(sink.issued);
        return session->state() == PlaybackState::Ended;
    }, 20000));
    RTX_CHECK(telemetryU64(session->telemetry(), TelemetrySlot::FramesRendered) >= 4);
}

RTX_TEST(playback_fatal_present_enters_failed_and_stays) {
    auto bytes = readFixture(fixtureName(VideoCodec::H264));
    RTX_REQUIRE(bytes.has_value());
    std::unique_ptr<FfmpegDemuxer> demuxer = makeMemoryDemuxer(std::move(*bytes));
    RTX_REQUIRE(demuxer != nullptr);
    Result<MediaInfo> opened = demuxer->open("fixture.mkv");
    RTX_REQUIRE(opened.has_value());

    FatalSink sink;
    PlaybackOptions options{Rational{25, 1}, 1.0, 5u, 0, false, /*null_sink=*/true, /*audio_gain=*/0.0f};
    rtx::Logger logger = rtx::makeLogger();
    Result<std::unique_ptr<MediaPlaybackSession>> created =
        MediaPlaybackSession::create(logger, std::move(demuxer), opened.value(), sink.asSink(), options);
    if (!created.has_value()) {
        RTX_SKIP("[SKIP-GPU] fatal present: NVDEC session unavailable (%s)\n", created.error().message.c_str());
        return;
    }
    std::unique_ptr<MediaPlaybackSession> session = std::move(created.value());
    RTX_REQUIRE(session->play().has_value());
    RTX_CHECK(waitFor([&] { return session->state() == PlaybackState::Failed; }, 10000));
    RTX_CHECK(session->lastError().code == ErrorCode::DeviceLost);
    RTX_CHECK_EQ(telemetryU64(session->telemetry(), TelemetrySlot::FramesRendered), 0ull);
    // Failed is terminal: control commands neither clear the error nor move the state.
    RTX_CHECK(!session->play().has_value());
    RTX_CHECK(!session->seek(0).has_value());
    session->pause();
    RTX_CHECK(session->state() == PlaybackState::Failed);
    RTX_CHECK(session->lastError().code == ErrorCode::DeviceLost);
}

RTX_TEST(playback_io_present_enters_failed) {
    auto bytes = readFixture(fixtureName(VideoCodec::H264));
    RTX_REQUIRE(bytes.has_value());
    std::unique_ptr<FfmpegDemuxer> demuxer = makeMemoryDemuxer(std::move(*bytes));
    RTX_REQUIRE(demuxer != nullptr);
    Result<MediaInfo> opened = demuxer->open("fixture.mkv");
    RTX_REQUIRE(opened.has_value());

    FatalSink sink(ErrorCode::Io);
    PlaybackOptions options{Rational{25, 1}, 1.0, 5u, 0, false, /*null_sink=*/true, /*audio_gain=*/0.0f};
    rtx::Logger logger = rtx::makeLogger();
    Result<std::unique_ptr<MediaPlaybackSession>> created =
        MediaPlaybackSession::create(logger, std::move(demuxer), opened.value(), sink.asSink(), options);
    if (!created.has_value()) {
        RTX_SKIP("[SKIP-GPU] io present: NVDEC session unavailable (%s)\n", created.error().message.c_str());
        return;
    }
    std::unique_ptr<MediaPlaybackSession> session = std::move(created.value());
    RTX_REQUIRE(session->play().has_value());
    RTX_CHECK(waitFor([&] { return session->state() == PlaybackState::Failed; }, 10000));
    RTX_CHECK(session->lastError().code == ErrorCode::Io);
    RTX_CHECK_EQ(telemetryU64(session->telemetry(), TelemetrySlot::FramesRendered), 0ull);
}

RTX_TEST(playback_recoverable_present_drop_is_not_rendered) {
    auto bytes = readFixture(fixtureName(VideoCodec::H264));
    RTX_REQUIRE(bytes.has_value());
    std::unique_ptr<FfmpegDemuxer> demuxer = makeMemoryDemuxer(std::move(*bytes));
    RTX_REQUIRE(demuxer != nullptr);
    Result<MediaInfo> opened = demuxer->open("fixture.mkv");
    RTX_REQUIRE(opened.has_value());

    DroppingSink sink;
    PlaybackOptions options{Rational{25, 1}, 1.0, 5u, 0, false, /*null_sink=*/true, /*audio_gain=*/0.0f};
    rtx::Logger logger = rtx::makeLogger();
    Result<std::unique_ptr<MediaPlaybackSession>> created =
        MediaPlaybackSession::create(logger, std::move(demuxer), opened.value(), sink.asSink(), options);
    if (!created.has_value()) {
        RTX_SKIP("[SKIP-GPU] recoverable drop: NVDEC session unavailable (%s)\n", created.error().message.c_str());
        return;
    }
    std::unique_ptr<MediaPlaybackSession> session = std::move(created.value());
    RTX_REQUIRE(session->play().has_value());
    RTX_CHECK(waitFor([&] {
        return telemetryU64(session->telemetry(), TelemetrySlot::FramesPresentDropped) > 0;
    }, 10000));
    RTX_CHECK_EQ(telemetryU64(session->telemetry(), TelemetrySlot::FramesRendered), 0ull);
    RTX_CHECK_EQ(session->playheadFlicks(), 0LL);
    RTX_CHECK(session->state() != PlaybackState::Failed);
    RTX_CHECK(session->lastError().code == ErrorCode::Ok);
}

RTX_TEST(playback_interp_outcomes_are_counted_and_fatal_stops) {
    auto bytes = readFixture(fixtureName(VideoCodec::H264));
    RTX_REQUIRE(bytes.has_value());
    std::unique_ptr<FfmpegDemuxer> demuxer = makeMemoryDemuxer(std::move(*bytes));
    RTX_REQUIRE(demuxer != nullptr);
    Result<MediaInfo> opened = demuxer->open("fixture.mkv");
    RTX_REQUIRE(opened.has_value());

    CountingSink sink;
    PlaybackOptions options{Rational{25, 1}, 1.0, 5u, 0, false, /*null_sink=*/true, /*audio_gain=*/0.0f};
    rtx::Logger logger = rtx::makeLogger();
    Result<std::unique_ptr<MediaPlaybackSession>> created =
        MediaPlaybackSession::create(logger, std::move(demuxer), opened.value(), sink.asSink(), options);
    if (!created.has_value()) {
        RTX_SKIP("[SKIP-GPU] interp outcomes: NVDEC session unavailable (%s)\n", created.error().message.c_str());
        return;
    }
    std::unique_ptr<MediaPlaybackSession> session = std::move(created.value());
    RTX_REQUIRE(session->play().has_value());

    const auto install = [&](FrameOutcome outcome) {
        session->setFrameInterpolation(2, [outcome](const RtxFrameDesc&, const RtxFrameDesc&, uint32_t,
                                                    std::span<RtxFrameDesc>) -> std::expected<uint32_t, FrameOutcome> {
            return std::unexpected(outcome);
        });
    };
    const auto reached = [&](TelemetrySlot slot, uint64_t before) {
        return waitFor([&] { return telemetryU64(session->telemetry(), slot) > before; }, 10000);
    };
    install(FrameOutcome::SceneBoundary);
    RTX_CHECK(reached(TelemetrySlot::InterpSceneBoundary, 0));
    install(FrameOutcome::CapabilityBypass);
    RTX_CHECK(reached(TelemetrySlot::InterpCapabilityBypass, 0));
    install(FrameOutcome::RecoverableDrop);
    RTX_CHECK(reached(TelemetrySlot::InterpRecoverableDrop, 0));
    install(FrameOutcome::Fatal);
    RTX_CHECK(waitFor([&] { return session->state() == PlaybackState::Failed; }, 10000));
    RTX_CHECK(session->lastError().code == ErrorCode::DeviceLost);
}

RTX_TEST(playback_seek_completion_uses_latest_intent) {
    auto bytes = readFixture(fixtureName(VideoCodec::H264));
    RTX_REQUIRE(bytes.has_value());
    std::unique_ptr<FfmpegDemuxer> demuxer = makeMemoryDemuxer(std::move(*bytes));
    RTX_REQUIRE(demuxer != nullptr);
    Result<MediaInfo> opened = demuxer->open("fixture.mkv");
    RTX_REQUIRE(opened.has_value());

    BlockingSink sink;
    PlaybackOptions options{Rational{25, 1}, 1.0, 5u, 0, false, /*null_sink=*/true, /*audio_gain=*/0.0f};
    rtx::Logger logger = rtx::makeLogger();
    Result<std::unique_ptr<MediaPlaybackSession>> created =
        MediaPlaybackSession::create(logger, std::move(demuxer), opened.value(), sink.asSink(), options);
    if (!created.has_value()) {
        RTX_SKIP("[SKIP-GPU] latest intent: NVDEC session unavailable (%s)\n", created.error().message.c_str());
        return;
    }
    std::unique_ptr<MediaPlaybackSession> session = std::move(created.value());
    RTX_REQUIRE(session->play().has_value());
    RTX_REQUIRE(sink.waitInPresent(10000));

    // Pause during a seek: completion must restore the latest intent (Paused), not the dispatch snapshot.
    Result<void> first = err(ErrorCode::Internal, "not run");
    std::thread seeker([&] { first = session->seek(kSecond / 2); });
    RTX_REQUIRE(waitFor([&] { return session->state() == PlaybackState::Seeking; }, 2000));
    session->pause();
    sink.release();
    seeker.join();
    RTX_CHECK(first.has_value());
    RTX_CHECK(session->state() == PlaybackState::Paused);

    // Play during a seek: completion must end Playing.
    sink.close();
    RTX_REQUIRE(session->play().has_value());
    RTX_REQUIRE(sink.waitInPresent(10000));
    Result<void> second = err(ErrorCode::Internal, "not run");
    std::thread seeker2([&] { second = session->seek(0); });
    RTX_REQUIRE(waitFor([&] { return session->state() == PlaybackState::Seeking; }, 2000));
    RTX_REQUIRE(session->play().has_value());
    sink.release();
    seeker2.join();
    RTX_CHECK(second.has_value());
    RTX_CHECK(session->state() == PlaybackState::Playing);

    // Consecutive seeks: the older waiter is told it was superseded, and the newer completion restores
    // Playing instead of applying a stale resume snapshot captured while Seeking.
    sink.close();
    RTX_REQUIRE(sink.waitInPresent(10000));
    Result<void> third = err(ErrorCode::Internal, "not run");
    Result<void> fourth = err(ErrorCode::Internal, "not run");
    std::thread seeker3([&] { third = session->seek(kSecond / 3); });
    RTX_REQUIRE(waitFor([&] { return session->state() == PlaybackState::Seeking; }, 2000));
    std::thread seeker4([&] { fourth = session->seek(kSecond / 2); });
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    sink.release();
    seeker3.join();
    seeker4.join();
    RTX_CHECK(fourth.has_value());
    RTX_CHECK(!third.has_value());
    RTX_CHECK(third.error().code == ErrorCode::State);
    RTX_CHECK(session->state() == PlaybackState::Playing);
}

RTX_TEST(playback_session_paused_step_waits_for_fence) {
    auto bytes = readFixture(fixtureName(VideoCodec::H264));
    RTX_REQUIRE(bytes.has_value());
    std::unique_ptr<FfmpegDemuxer> demuxer = makeMemoryDemuxer(std::move(*bytes));
    RTX_REQUIRE(demuxer != nullptr);
    Result<MediaInfo> opened = demuxer->open("fixture.mkv");
    RTX_REQUIRE(opened.has_value());

    GatedFenceSink sink;
    PlaybackOptions options{Rational{24, 1}, 1.0, 4u, 0, false, /*null_sink=*/true, /*audio_gain=*/0.0f};
    rtx::Logger logger = rtx::makeLogger();
    Result<std::unique_ptr<MediaPlaybackSession>> created =
        MediaPlaybackSession::create(logger, std::move(demuxer), opened.value(), sink.asSink(), options);
    if (!created.has_value()) {
        RTX_SKIP("[SKIP-GPU] paused step fence wait: NVDEC session unavailable (%s)\n",
                    created.error().message.c_str());
        return;
    }
    std::unique_ptr<MediaPlaybackSession> session = std::move(created.value());
    RTX_REQUIRE(session->seek(kSecond / 2).has_value());
    session->setFrameInterpolation(2, [](const RtxFrameDesc& prev, const RtxFrameDesc&, uint32_t factor,
                                         std::span<RtxFrameDesc> out) -> std::expected<uint32_t, FrameOutcome> {
        for (auto& frame : out) frame = prev;
        return factor;
    });
    RTX_REQUIRE(session->stepFrame(1).has_value());
    const int64_t midpoint = session->playheadFlicks();
    uint64_t presented_before = 0;
    {
        std::lock_guard<std::mutex> lock(sink.mutex);
        presented_before = sink.presented;
    }

    // The source frame's fence stays closed until released, so the next step must wait for it, not drop.
    std::thread releaser([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(60));
        uint64_t latest = 0;
        {
            std::lock_guard<std::mutex> lock(sink.mutex);
            latest = sink.issued;
        }
        sink.release(latest);
    });
    const auto second_step = session->stepFrame(1);
    releaser.join();
    RTX_REQUIRE(second_step.has_value());
    RTX_CHECK(session->playheadFlicks() > midpoint);
    std::lock_guard<std::mutex> lock(sink.mutex);
    RTX_CHECK(sink.presented > presented_before);
}

RTX_TEST(preview_keepalive_requires_device_and_bridge) {
    // P3N-6/P3N-7: a cleared monitor and a missing device must both fail the borrow instead of
    // handing out a resource without a COM pin.
    NgxRemasterBridge loader;
    RTX_CHECK(loader.retainPreview(nullptr, nullptr) == nullptr);
    rtx::ActivePreviewMonitor monitor{};
    void* device = nullptr;
    void* resource = nullptr;
    uint32_t pitch = 0u;
    std::shared_ptr<void> keepalive;
    RTX_CHECK(!NgxRemasterBridge::borrowActivePreview(monitor, 0u, &device, &resource, &pitch));
    RTX_CHECK(!NgxRemasterBridge::borrowAndRetainActivePreview(monitor, 0u, &device, &resource,
                                                               &pitch, nullptr, &keepalive));
    RTX_CHECK(keepalive == nullptr);
}

RTX_TEST(playback_session_2d_preview_ring_integrity) {
    NvidiaShim shim;
    std::string shim_err;
    RtxDiagnostics diag{};
    if (!shim.open(&shim_err) || shim.probe(&diag) != RTX_OK) {
        RTX_SKIP("[SKIP-GPU] 2d_preview_ring_integrity: rtx_shim unavailable\n");
        return;
    }
    NgxRemasterBridge loader;
    std::string bridge_err;
    if (!loader.open(&bridge_err) || !loader.hasPlaybackPackApi() || !loader.hasBorrowPreviewApi()) {
        RTX_SKIP("[SKIP-GPU] 2d_preview_ring_integrity: rtx_ngx_bridge unavailable\n");
        return;
    }
    // Start with small 64x64 ring to verify Doc 47 Invariant 1 dynamic reallocation on 1920x1080 pack.
    RtxNgxBridgeConfig cfg{};
    std::memcpy(cfg.luid, diag.device.luid, sizeof(cfg.luid));
    cfg.luid_node_mask = diag.device.luid_node_mask;
    cfg.input_width = 64;
    cfg.input_height = 64;
    cfg.output_width = 64;
    cfg.output_height = 64;
    cfg.reserved[0] = 1u;
    RtxNgxBridge* bridge = nullptr;
    if (loader.create(&cfg, &bridge) != RTX_OK || bridge == nullptr) {
        RTX_SKIP("[SKIP-GPU] 2d_preview_ring_integrity: headless bridge create unavailable\n");
        return;
    }
    constexpr uint32_t kW = 1920u;
    constexpr uint32_t kH = 1080u;
    std::vector<uint8_t> y_host(static_cast<size_t>(kW) * kH, 180u);
    std::vector<uint8_t> uv_host(static_cast<size_t>(kW) * (kH / 2u), 128u);
    uint64_t y_dev = 0, uv_dev = 0;
    const RtxResult up = loader.uploadFrame(bridge, y_host.data(), uv_host.data(), kW, kW,
                                            static_cast<int32_t>(kW), static_cast<int32_t>(kH),
                                            &y_dev, &uv_dev);
    if (up != RTX_OK) {
        loader.releaseBridge(bridge);
        RTX_SKIP("[SKIP-GPU] 2d_preview_ring_integrity: uploadFrame unavailable\n");
        return;
    }
    const int32_t packed = loader.playbackPack(bridge, y_dev, uv_dev, kW, kW, kW, kH,
                                               RTX_PIXEL_NV12, 0, 0, 0u);
    RTX_CHECK_EQ(packed, static_cast<int32_t>(RTX_OK));
    void* d3d_dev = nullptr;
    void* d3d_res = nullptr;
    uint32_t out_pitch = 0u;
    RTX_CHECK_EQ(loader.borrowPreview(bridge, 0u, &d3d_dev, &d3d_res, &out_pitch),
                 static_cast<int32_t>(RTX_OK));
    RTX_CHECK(d3d_dev != nullptr && d3d_res != nullptr);
    RTX_CHECK(out_pitch >= kW * 4u);
    RTX_CHECK_EQ(out_pitch % 256u, 0u);
    std::vector<uint8_t> readback(static_cast<size_t>(out_pitch) * kH, 0u);
    RTX_CHECK_EQ(loader.downloadPreview(bridge, readback.data(), readback.size()), RTX_OK);
    const auto pixelAt = [&](uint32_t x, uint32_t y) -> uint32_t {
        uint32_t word = 0u;
        std::memcpy(&word, readback.data() + static_cast<size_t>(y) * out_pitch + static_cast<size_t>(x) * 4u, 4u);
        return word;
    };
    RTX_CHECK(pixelAt(0u, 0u) != 0u);
    RTX_CHECK(pixelAt(kW / 2u, kH / 2u) != 0u);
    RTX_CHECK(pixelAt(kW - 1u, kH - 1u) != 0u);
#if defined(_WIN32)
    // ISSUE-030: the retained pin must keep the ring resource alive after the bridge that owned it is released.
    auto keepalive = loader.retainPreview(d3d_dev, d3d_res);
    RTX_CHECK(keepalive != nullptr);
    // P-3n: the transcode borrow resolves the active bridge through the monitor owned by the
    // caller, so the same pin must be reachable from that path and must survive the bridge release.
    rtx::ActivePreviewMonitor monitor{};
    NgxRemasterBridge::publishActivePreviewBridge(monitor, loader, bridge);
    void* active_dev = nullptr;
    void* active_res = nullptr;
    uint32_t active_pitch = 0u;
    RTX_CHECK(NgxRemasterBridge::borrowActivePreview(monitor, 0u, &active_dev, &active_res, &active_pitch));
    RTX_CHECK(active_res != nullptr && active_pitch >= kW * 4u);
    auto active_keepalive = NgxRemasterBridge::retainActivePreview(monitor, active_dev, active_res);
    RTX_CHECK(active_keepalive != nullptr);
    NgxRemasterBridge::clearActivePreviewBridge(monitor, &loader);
    // P3N-6: after clear the loader's raw bridge pointer is retired too, so every borrow entry
    // point must fail instead of dereferencing the bridge that is about to be released.
    void* cleared_dev = nullptr;
    void* cleared_res = nullptr;
    uint32_t cleared_pitch = 0u;
    RTX_CHECK(!loader.borrowPreviewSlot(0u, &cleared_dev, &cleared_res, &cleared_pitch));
    std::shared_ptr<void> cleared_keepalive;
    RTX_CHECK(!NgxRemasterBridge::borrowAndRetainActivePreview(monitor, 0u, &cleared_dev, &cleared_res,
                                                               &cleared_pitch, nullptr, &cleared_keepalive));
    RTX_CHECK(cleared_keepalive == nullptr);
    loader.releaseBridge(bridge);
    auto* resource = static_cast<IUnknown*>(d3d_res);
    RTX_CHECK(resource->AddRef() >= 2u);
    resource->Release();
    keepalive.reset();
    auto* active_resource = static_cast<IUnknown*>(active_res);
    RTX_CHECK(active_resource->AddRef() >= 2u);
    active_resource->Release();
    active_keepalive.reset();
#else
    loader.releaseBridge(bridge);
#endif
    // ISSUE-031: the pack kernels are a process-wide cache. Releasing the only bridge dropped the last CUDA
    // primary-context reference, so a successor bridge must still pack with the cached kernels.
    RtxNgxBridge* successor = nullptr;
    if (loader.create(&cfg, &successor) != RTX_OK || successor == nullptr) {
        RTX_SKIP("[SKIP-GPU] 2d_preview_ring_integrity: successor bridge create unavailable\n");
        return;
    }
    uint64_t y_again = 0, uv_again = 0;
    if (loader.uploadFrame(successor, y_host.data(), uv_host.data(), kW, kW,
                           static_cast<int32_t>(kW), static_cast<int32_t>(kH), &y_again, &uv_again) != RTX_OK) {
        std::printf("[PLAYBACK] successor upload failed: %s\n", loader.lastError(successor));
        loader.releaseBridge(successor);
        RTX_CHECK(false);
        return;
    }
    const int32_t repacked = loader.playbackPack(successor, y_again, uv_again, kW, kW, kW, kH,
                                                 RTX_PIXEL_NV12, 0, 0, 1u);
    if (repacked != RTX_OK) std::printf("[PLAYBACK] successor pack failed: %s\n", loader.lastError(successor));
    RTX_CHECK_EQ(repacked, static_cast<int32_t>(RTX_OK));
    std::fill(readback.begin(), readback.end(), 0u);
    RTX_CHECK_EQ(loader.downloadPreview(successor, readback.data(), readback.size()), RTX_OK);
    RTX_CHECK(pixelAt(0u, 0u) != 0u);
    RTX_CHECK(pixelAt(kW / 2u, kH / 2u) != 0u);
    RTX_CHECK(pixelAt(kW - 1u, kH - 1u) != 0u);
    loader.releaseBridge(successor);
}

RTX_TEST(playback_shot_group_hint_policy) {
    // Mirrors the NVOFA branch in RemasterPipeline: the first pair of a shot drops
    // temporal hints, pairs inside it keep them, and a hard cut starts a new group
    // with the VSR temporal reset requested (SPEC §3.3 shot grouping).
    rtx::ShotGroupSegmenter segmenter = rtx::makeShotSegmenter();
    std::array<uint32_t, 64> identical{};
    std::array<uint32_t, 64> hard_cut{};
    // 8x8 block grid over 1920x1080 with maximal per-pixel difference.
    hard_cut.fill(static_cast<uint32_t>((1920u / 8u) * (1080u / 8u) * 255u));
    auto hint_for_next_pair = [&]() {
        const auto& [group, frames, ema] = segmenter;
        (void)group;
        (void)ema;
        return frames <= 1u ? 1 : 0;  // 1 = disable temporal hints
    };
    RTX_CHECK_EQ(hint_for_next_pair(), 1);
    const auto steady = rtx::evaluateShot(segmenter, identical, 1920, 1080);
    RTX_CHECK(!std::get<0>(steady));
    RTX_CHECK_EQ(hint_for_next_pair(), 1);
    (void)rtx::evaluateShot(segmenter, identical, 1920, 1080);
    RTX_CHECK_EQ(hint_for_next_pair(), 0);
    const auto cut = rtx::evaluateShot(segmenter, hard_cut, 1920, 1080);
    RTX_CHECK(std::get<0>(cut));
    RTX_CHECK(std::get<1>(cut));
    RTX_CHECK_EQ(hint_for_next_pair(), 1);
}

RTX_TEST(playback_output_records_fragmented_mp4) {
    // --play-output: the recorded file is a growing fragmented MP4 (empty moov + moof
    // fragments), so a browser can start playing it before the session ends.
    auto bytes = readFixture(fixtureName(VideoCodec::H264));
    RTX_REQUIRE(bytes.has_value());
    std::unique_ptr<FfmpegDemuxer> demuxer = makeMemoryDemuxer(std::move(*bytes));
    RTX_REQUIRE(demuxer != nullptr);
    Result<MediaInfo> opened = demuxer->open("fixture.mkv");
    RTX_REQUIRE(opened.has_value());
    rtx::PlayerEnhancement gears{};  // manual gears: no auto ladder, no VSR/HDR
    gears.target_fps = 0;
    rtx::Logger logger = rtx::makeLogger();
    Result<std::shared_ptr<PlaybackPipeline>> created =
        PlaybackPipeline::create(logger, opened.value(), {}, gears, false);
    if (!created.has_value()) {
        RTX_SKIP("[SKIP-GPU] play_output: pipeline unavailable (%s)\n", created.error().message.c_str());
        return;
    }
    std::shared_ptr<PlaybackPipeline> pipeline = std::move(created.value());
    const std::filesystem::path output = std::filesystem::temp_directory_path() /
        ("cinertx_play_output_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) +
         ".mp4");
    pipeline->setOutput(output);
    PlaybackOptions options{Rational{25, 1}, 1.0, 5u, 0, /*enable_audio=*/false, /*null_sink=*/true, 0.0f};
    Result<std::unique_ptr<MediaPlaybackSession>> session_result =
        MediaPlaybackSession::create(logger, std::move(demuxer), opened.value(), pipeline->sink(), options);
    if (!session_result.has_value()) {
        RTX_SKIP("[SKIP-GPU] play_output: NVDEC session unavailable (%s)\n",
                    session_result.error().message.c_str());
        return;
    }
    std::unique_ptr<MediaPlaybackSession> session = std::move(session_result.value());
    RTX_REQUIRE(session->play().has_value());
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(8);
    // One fragment per keyframe: cross at least two GOPs (the fixture loops like a playlist).
    while (pipeline->framesPresented() < 30u && std::chrono::steady_clock::now() < deadline) {
        if (session->state() == PlaybackState::Ended) {
            (void)session->play();
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    session->pause();
    session.reset();    // joins the workers
    pipeline.reset();   // finalises the muxer

    std::vector<char> recorded;
    {
        std::ifstream in(output, std::ios::binary);
        RTX_REQUIRE(in.good());
        recorded.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    std::error_code remove_ec;
    std::filesystem::remove(output, remove_ec);
    RTX_CHECK(recorded.size() > 0u);
    const std::string_view view(recorded.data(), recorded.size());
    // At least two fragments were written while the file grew.
    std::size_t fragments = 0;
    for (std::size_t pos = view.find("moof"); pos != std::string_view::npos; pos = view.find("moof", pos + 4)) {
        ++fragments;
    }
    RTX_CHECK(fragments >= 2u);
    // The moov box is the empty header (well below one fragment's payload).
    const std::size_t moov = view.find("moov");
    RTX_REQUIRE(moov != std::string_view::npos && moov >= 4u);
    const auto be32 = [&](std::size_t at) {
        return (static_cast<std::uint32_t>(static_cast<std::uint8_t>(view[at])) << 24) |
               (static_cast<std::uint32_t>(static_cast<std::uint8_t>(view[at + 1])) << 16) |
               (static_cast<std::uint32_t>(static_cast<std::uint8_t>(view[at + 2])) << 8) |
               static_cast<std::uint32_t>(static_cast<std::uint8_t>(view[at + 3]));
    };
    const std::uint32_t moov_size = be32(moov - 4u);
    RTX_CHECK(moov_size > 0u && moov_size < 1024u);
}

RTX_TEST(playback_pause_resume_does_not_trip_the_governor) {
    auto bytes = readFixture(fixtureName(VideoCodec::H264));
    RTX_REQUIRE(bytes.has_value());
    std::unique_ptr<FfmpegDemuxer> demuxer = makeMemoryDemuxer(std::move(*bytes));
    RTX_REQUIRE(demuxer != nullptr);
    Result<MediaInfo> opened = demuxer->open("fixture.mkv");
    RTX_REQUIRE(opened.has_value());
    PlayerEnhancement gears;  // auto gears: the 60 fps goal selects VSR, TrueHDR and interpolation
    gears.target_fps = 60;
    gears.truehdr = true;
    rtx::Logger logger = rtx::makeLogger();
    Result<std::shared_ptr<PlaybackPipeline>> created = PlaybackPipeline::create(logger, opened.value(), {}, gears, false);
    if (!created.has_value()) {
        RTX_SKIP("[SKIP-GPU] pause_resume_governor: pipeline unavailable (%s)\n",
                    created.error().message.c_str());
        return;
    }
    std::shared_ptr<PlaybackPipeline> pipeline = std::move(created.value());
    PlaybackOptions options{Rational{25, 1}, 1.0, 5u, 0, /*enable_audio=*/false, /*null_sink=*/true, 0.0f};
    Result<std::unique_ptr<MediaPlaybackSession>> session_result =
        MediaPlaybackSession::create(logger, std::move(demuxer), opened.value(), pipeline->sink(), options);
    if (!session_result.has_value()) {
        RTX_SKIP("[SKIP-GPU] pause_resume_governor: NVDEC session unavailable (%s)\n",
                    session_result.error().message.c_str());
        return;
    }
    std::unique_ptr<MediaPlaybackSession> session = std::move(session_result.value());
    std::atomic<int> holds{0};
    pipeline->setHold([&holds, player = session.get()](bool on) {
        if (on) holds.fetch_add(1);
        player->hold(on);
    });
    session->setFrameInterpolation(PlaybackPipeline::interpolationFactor(gears, opened.value()),
                                   pipeline->interpolator());
    std::atomic<uint64_t> shown{0};
    std::jthread ui = startUiBorrower(pipeline, shown);
    // The 1 s fixture loops like a playlist: an ended session restarts from the top.
    const auto restartAtEnd = [&] { if (session->state() == PlaybackState::Ended) (void)session->play(); };
    const auto playFor = [&](int milliseconds) {
        const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);
        while (std::chrono::steady_clock::now() < until) {
            restartAtEnd();
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    };
    const auto playUntil = [&](std::uint64_t target) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(8);
        while (pipeline->framesPresented() < target) {
            if (std::chrono::steady_clock::now() > deadline) return false;
            restartAtEnd();
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return true;
    };
    const auto describe = [](const PlayerEnhancement& gear) {
        return std::format("vsr={} q={} interp={} x{}", static_cast<int>(gear.vsr_scale), gear.vsr_quality,
                           static_cast<int>(gear.interp), gear.interp_factor);
    };
    const auto sameGear = [](const PlayerEnhancement& a, const PlayerEnhancement& b) {
        return a.vsr_scale == b.vsr_scale && a.vsr_quality == b.vsr_quality && a.interp == b.interp &&
               a.interp_factor == b.interp_factor;
    };
    RTX_REQUIRE(session->play().has_value());
    // Uninterrupted playback settles on the gears this machine sustains: a full governor window (2 s of media)
    // passes without another rebuild.
    int settled_holds = holds.load();
    int settled_ms = 0;
    for (int quiet = 0, i = 0; quiet < 2 && i < 24; ++i) {
        playFor(1300);
        settled_ms += 1300;
        quiet = holds.load() == settled_holds ? quiet + 1 : 0;
        settled_holds = holds.load();
    }
    const PlayerEnhancement settled = pipeline->applied();
    std::printf("[PLAYBACK] settled after %d ms: %s (holds=%d, interpolated=%llu)\n", settled_ms,
                describe(settled).c_str(), settled_holds,
                static_cast<unsigned long long>(pipeline->framesInterpolated()));
    // Pause and resume under a second: the governor must not read the pause as a drop in output rate.
    for (int cycle = 0; cycle < 3; ++cycle) {
        session->pause();
        std::this_thread::sleep_for(std::chrono::milliseconds(700));
        const uint64_t before = pipeline->framesPresented();
        const uint64_t shown_before = shown.load();
        RTX_REQUIRE(session->play().has_value());
        RTX_REQUIRE(playUntil(before + 10u));
        playFor(2000);
        const PlayerEnhancement now = pipeline->applied();
        std::printf("[PLAYBACK] cycle %d: %s holds=%d presented=%llu shown=%llu\n", cycle, describe(now).c_str(),
                    holds.load(), static_cast<unsigned long long>(pipeline->framesPresented()),
                    static_cast<unsigned long long>(shown.load()));
        RTX_CHECK(shown.load() > shown_before);
        RTX_CHECK(sameGear(settled, now));
        RTX_CHECK_EQ(holds.load(), settled_holds);
        RTX_CHECK(session->lastError().code == ErrorCode::Ok);
    }
}

// A2 decision table (doc 13 §2.5): every zero-FPS reason has one unique signature.
RTX_TEST(playback_stage_zero_reasons_are_distinct) {
    const std::array<std::string_view, 6> reasons{
        stageZeroReason(false, false, 2000.0, 5, 5, 0, 1, 0, false, 100, "pump.wait"),        // other_state
        stageZeroReason(true, false, 500.0, 5, 5, 0, 1, 0, false, 100, "pump.wait"),         // window_short
        stageZeroReason(true, false, 2000.0, 0, 0, 0, 0, 0, false, 100, "decoder.receive"),  // decoder_stalled
        stageZeroReason(true, false, 2000.0, 5, 0, 0, 2, 0, true, 100, "pump.wait"),         // output_not_consumed
        stageZeroReason(true, false, 2000.0, 5, 1, 0, 1, 0, false, 0, "pump.wait"),          // clock_stalled
        stageZeroReason(true, false, 2000.0, 0, 0, 0, 0, 0, false, 100, "pump.wait"),        // no_new_frames
    };
    const std::array<std::string_view, 6> expected{
        "other_state", "window_short", "decoder_stalled",
        "output_not_consumed", "clock_stalled", "no_new_frames"};
    for (std::size_t i = 0; i < reasons.size(); ++i) {
        RTX_CHECK_EQ(reasons[i], expected[i]);
        for (std::size_t j = i + 1; j < reasons.size(); ++j) RTX_CHECK(reasons[i] != reasons[j]);
    }
    // A held session is the "other state" case even while nominally playing.
    RTX_CHECK_EQ(stageZeroReason(true, true, 2000.0, 5, 5, 0, 1, 0, false, 100, "pump.wait"),
                 std::string_view("other_state"));
    // Frames flowing: no zero-FPS row applies (the caller writes "none" only when fps is not zero).
    RTX_CHECK_EQ(stageZeroReason(true, false, 2000.0, 5, 1, 0, 1, 0, false, 100, "pump.wait"),
                 std::string_view("nomatch"));
}

// A1/A3/A7/A8 (doc 13 §5.5): the pause -> seek -> rebuild -> resume chain carries the
// documented fields, every ev= line stays inside the 512-character budget, and the
// steady-state rate stays at or below 3 lines/s (one rebuild at or below 20 ev lines).
RTX_TEST(playback_event_chain_fields_and_log_budget) {
    auto bytes = readFixture(fixtureName(VideoCodec::H264));
    RTX_REQUIRE(bytes.has_value());
    std::unique_ptr<FfmpegDemuxer> demuxer = makeMemoryDemuxer(std::move(*bytes));
    RTX_REQUIRE(demuxer != nullptr);
    Result<MediaInfo> opened = demuxer->open("fixture.mkv");
    RTX_REQUIRE(opened.has_value());
    PlayerEnhancement gears;  // manual gears, plain bridge: no VSR, no TrueHDR, no interpolation
    gears.target_fps = 0;
    gears.truehdr = false;
    rtx::Logger logger = rtx::makeLogger();
    Result<std::shared_ptr<PlaybackPipeline>> created = PlaybackPipeline::create(logger, opened.value(), {}, gears, false);
    if (!created.has_value()) {
        RTX_SKIP("[SKIP-GPU] event_chain: pipeline unavailable (%s)\n", created.error().message.c_str());
        return;
    }
    std::shared_ptr<PlaybackPipeline> pipeline = std::move(created.value());
    PlaybackOptions options{Rational{25, 1}, 1.0, 5u, 0, /*enable_audio=*/false, /*null_sink=*/true, 0.0f};
    Result<std::unique_ptr<MediaPlaybackSession>> session_result =
        MediaPlaybackSession::create(logger, std::move(demuxer), opened.value(), pipeline->sink(), options);
    if (!session_result.has_value()) {
        RTX_SKIP("[SKIP-GPU] event_chain: NVDEC session unavailable (%s)\n", session_result.error().message.c_str());
        return;
    }
    std::unique_ptr<MediaPlaybackSession> session = std::move(session_result.value());
    pipeline->setHold([player = session.get()](bool on) { player->hold(on); });
    pipeline->setSessionId(session->sessionId());

    std::mutex log_mutex;
    std::vector<std::string> pending_lines;
    setLogCallback(logger, [&](LogLevel, std::string_view message) {
        std::lock_guard<std::mutex> lock(log_mutex);
        pending_lines.emplace_back(message);
    });
    std::vector<std::string> captured;
    const auto drain = [&] {
        std::lock_guard<std::mutex> lock(log_mutex);
        const std::size_t count = pending_lines.size();
        for (std::string& line : pending_lines) captured.push_back(std::move(line));
        pending_lines.clear();
        return count;
    };
    const auto restart_at_end = [&] { if (session->state() == PlaybackState::Ended) (void)session->play(); };
    const auto wait_for = [&](const std::function<bool()>& done, int milliseconds) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);
        while (!done()) {
            if (std::chrono::steady_clock::now() > deadline) return false;
            restart_at_end();
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return true;
    };
    RTX_REQUIRE(session->play().has_value());
    RTX_REQUIRE(wait_for([&] { return pipeline->framesPresented() >= 5u; }, 8000));

    // pause -> seek -> rebuild (gear change) -> resume
    session->pause();
    RTX_REQUIRE(session->seek(kSecond / 2).has_value());
    (void)drain();
    const std::size_t rebuild_mark = captured.size();
    PlayerEnhancement vsr = gears;
    vsr.vsr_scale = PlayerVsrScale::X1_5;
    vsr.vsr_quality = 1;
    pipeline->request(vsr);
    session->setFrameInterpolation(PlaybackPipeline::interpolationFactor(vsr, opened.value()),
                                   pipeline->interpolator());
    // The rebuild runs on the video worker at the next presented frame, so resume first.
    RTX_REQUIRE(session->play().has_value());
    RTX_REQUIRE(wait_for([&] { return pipeline->applied().vsr_scale == PlayerVsrScale::X1_5; }, 20000));
    RTX_REQUIRE(wait_for([&] { return pipeline->framesPresented() >= 10u; }, 8000));
    (void)drain();
    const std::size_t rebuild_ev_lines = static_cast<std::size_t>(std::count_if(
        captured.begin() + static_cast<std::ptrdiff_t>(rebuild_mark), captured.end(),
        [](const std::string& line) { return line.rfind("ev=", 0) == 0; }));
    RTX_CHECK(rebuild_ev_lines <= 20u);

    // Steady state at 0.25x speed from the top: the 1 s fixture lasts four seconds, so this
    // 2 s window has no rebuild and no restart.
    session->pause();
    RTX_REQUIRE(session->seek(0).has_value());
    session->setSpeed(0.25);
    (void)drain();
    RTX_REQUIRE(session->play().has_value());
    std::this_thread::sleep_for(std::chrono::seconds(2));
    const std::size_t steady_lines = drain();
    RTX_CHECK(steady_lines <= 6u);
    setLogCallback(logger, nullptr);

    // A1/A3/A7: parse every captured ev= line.
    std::size_t stage_lines = 0;
    std::size_t bridge_lines = 0;
    std::size_t gear_lines = 0;
    bool saw_seek_transition = false;
    bool saw_resume_transition = false;
    bool saw_build_begin = false;
    bool saw_build_end = false;
    bool saw_session_sid = false;
    int64_t last_bgen = -1;
    const std::string session_sid = std::to_string(session->sessionId());
    for (const std::string& line : captured) {
        if (line.rfind("ev=", 0) != 0) continue;
        RTX_CHECK(line.size() <= 512u);
        if (line.rfind("ev=playback.transition", 0) == 0) {
            RTX_CHECK(eventField(line, "from").has_value());
            RTX_CHECK(eventField(line, "to").has_value());
            RTX_CHECK(eventField(line, "reason").has_value());
            if (eventField(line, "from") == std::optional<std::string>("Paused") &&
                eventField(line, "to") == std::optional<std::string>("Seeking") &&
                eventField(line, "reason") == std::optional<std::string>("seek")) {
                saw_seek_transition = true;
            }
            if (eventField(line, "to") == std::optional<std::string>("Playing")) saw_resume_transition = true;
        } else if (line.rfind("ev=playback.bridge", 0) == 0) {
            ++bridge_lines;
            const auto bgen = eventNumber(line, "bgen");
            RTX_CHECK(bgen.has_value());
            if (bgen.has_value()) {
                RTX_CHECK(*bgen >= static_cast<double>(last_bgen));
                last_bgen = static_cast<int64_t>(*bgen);
            }
            if (eventField(line, "sid") == std::optional<std::string>(session_sid)) saw_session_sid = true;
            const bool end = eventField(line, "phase") == std::optional<std::string>("end");
            if (end) {
                const auto ms = eventNumber(line, "ms");
                RTX_CHECK(ms.has_value());
                if (ms.has_value()) RTX_CHECK(*ms >= 0.0);
            }
            if (eventField(line, "op") == std::optional<std::string>("build")) {
                if (end) saw_build_end = true;
                else saw_build_begin = true;
            }
        } else if (line.rfind("ev=playback.gear", 0) == 0) {
            ++gear_lines;
            RTX_CHECK(eventField(line, "req").has_value());
            RTX_CHECK(eventField(line, "app").has_value());
        } else if (line.rfind("ev=playback.fail", 0) == 0) {
            RTX_CHECK(eventField(line, "err").has_value());
        } else if (line.rfind("ev=playback.stage", 0) == 0) {
            ++stage_lines;
            const auto win_ms = eventNumber(line, "win_ms");
            RTX_CHECK(win_ms.has_value());
            if (win_ms.has_value()) {
                RTX_CHECK(*win_ms > 0.0);
                const double used = eventNumber(line, "dec_ms").value_or(0.0) +
                                    eventNumber(line, "pres_ms").value_or(0.0) +
                                    eventNumber(line, "interp_ms").value_or(0.0);
                RTX_CHECK(used <= *win_ms + 1.0);
            }
            for (const char* key : {"fps", "dec_n", "pres_n", "interp_n", "drop_n", "fail_n"}) {
                const auto value = eventNumber(line, key);
                RTX_CHECK(value.has_value());
                if (value.has_value()) RTX_CHECK(*value >= 0.0);
            }
            RTX_CHECK(eventField(line, "zero_reason").has_value());
        }
    }
    RTX_CHECK(stage_lines >= 2u);
    RTX_CHECK(bridge_lines >= 2u);
    RTX_CHECK(gear_lines >= 1u);
    RTX_CHECK(saw_seek_transition);
    RTX_CHECK(saw_resume_transition);
    RTX_CHECK(saw_build_begin);
    RTX_CHECK(saw_build_end);
    RTX_CHECK(saw_session_sid);
}
