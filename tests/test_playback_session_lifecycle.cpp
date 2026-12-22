// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors

#include "test_playback_session_support.h"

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

