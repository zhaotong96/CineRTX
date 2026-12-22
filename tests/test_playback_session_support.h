// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors

#pragma once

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
}  // namespace
