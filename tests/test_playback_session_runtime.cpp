// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors

#include "test_playback_session_support.h"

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
