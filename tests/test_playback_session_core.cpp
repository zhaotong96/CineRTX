// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors

#include "test_playback_session_support.h"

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

RTX_TEST(playback_bridge_peak_nits_uses_requested_or_display) {
    // A user-entered peak wins in every mode: manual gears (target fps N/A) run at it...
    rtx::PlayerEnhancement manual;
    manual.target_fps = 0;
    manual.peak_nits = 400.0;
    RTX_CHECK_EQ(rtx::playerBridgePeakNits(manual, std::nullopt), 400);
    manual.peak_nits = 1600.0;
    RTX_CHECK_EQ(rtx::playerBridgePeakNits(manual, std::optional<double>(1000.0)), 1600);
    // ...and auto gears (target fps set) never override it with the detected value.
    rtx::PlayerEnhancement automatic;
    automatic.target_fps = 60;
    automatic.peak_nits = 400.0;
    RTX_CHECK_EQ(rtx::playerBridgePeakNits(automatic, std::optional<double>(1400.0)), 400);
    // Without user input the detected value is the default, or 1000 when detection fails.
    automatic.peak_nits = std::nullopt;
    RTX_CHECK_EQ(rtx::playerBridgePeakNits(automatic, std::optional<double>(1400.0)), 1400);
    RTX_CHECK_EQ(rtx::playerBridgePeakNits(automatic, std::nullopt), 1000);
    RTX_CHECK_EQ(rtx::playerBridgePeakNits(rtx::PlayerEnhancement{}, std::optional<double>(1400.0)), 1400);
    // The shared 400..4000 range clamps user values.
    manual.peak_nits = 100.0;
    RTX_CHECK_EQ(rtx::playerBridgePeakNits(manual, std::nullopt), rtx::kPlayerPeakNitsMin);
    manual.peak_nits = 9000.0;
    RTX_CHECK_EQ(rtx::playerBridgePeakNits(manual, std::nullopt), rtx::kPlayerPeakNitsMax);
}

RTX_TEST(playback_heartbeat_stall_predicate) {
    RTX_CHECK(rtx::playbackHeartbeatStalled(10'000, 6'000, true, false, 3'000));
    RTX_CHECK(!rtx::playbackHeartbeatStalled(10'000, 6'000, false, false, 3'000));
    RTX_CHECK(!rtx::playbackHeartbeatStalled(10'000, 6'000, true, true, 3'000));
    RTX_CHECK(!rtx::playbackHeartbeatStalled(8'000, 6'000, true, false, 3'000));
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
