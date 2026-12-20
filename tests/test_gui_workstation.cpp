// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors
//
// Stage 2 (Track B) Win32 workstation unit tests: the viewport-driven dynamic
// VSR scaling function and the Flicks timebase math (spec gate W32.4.1).

#include "test_framework.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "file_association.h"
#include "workstation_canvas.h"
#include "rtx/geometry.h"
#include "rtx/json.h"
#include "rtx/string_utils.h"
#include "rtx/sys_dynload.h"
#include "rtx/ui_node.h"

using rtx::gui::computeViewportVsrTarget;
using rtx::gui::formatFlicksTimecode;

namespace {
constexpr const wchar_t* kOpenWithScratchRoot = L"Software\\CineRTX_Tests";

std::optional<std::wstring> readUserString(const std::wstring& subkey, const wchar_t* name) {
    DWORD bytes = 0;
    if (rtx::sys::regGetValueW(HKEY_CURRENT_USER, subkey.c_str(), name, RRF_RT_REG_SZ, nullptr, nullptr, &bytes) !=
        ERROR_SUCCESS) {
        return std::nullopt;
    }
    std::wstring value(bytes / sizeof(wchar_t), L'\0');
    if (rtx::sys::regGetValueW(HKEY_CURRENT_USER, subkey.c_str(), name, RRF_RT_REG_SZ, nullptr, value.data(),
                               &bytes) != ERROR_SUCCESS) {
        return std::nullopt;
    }
    value.resize(bytes / sizeof(wchar_t));
    while (!value.empty() && value.back() == L'\0') {
        value.pop_back();
    }
    return value;
}
}  // namespace

RTX_TEST(gui_open_with_registers_command_and_supported_types) {
    rtx::sys::regDeleteTreeW(HKEY_CURRENT_USER, kOpenWithScratchRoot);
    const auto defaultBefore = readUserString(L"Software\\Classes\\.mp4", nullptr);

    const std::wstring exe = L"C:\\Apps\\CineRTX.exe";
    const std::array<std::wstring_view, 2> exts{L".mp4", L".ivf"};
    const std::wstring applicationsRoot = std::wstring(kOpenWithScratchRoot) + L"\\Applications";
    RTX_CHECK(rtx::gui::registerOpenWithCandidates(applicationsRoot, exe, exts));

    const std::wstring appKey = applicationsRoot + L"\\CineRTX.exe";
    RTX_CHECK(readUserString(appKey + L"\\shell\\open\\command", nullptr) == std::wstring(L"\"C:\\Apps\\CineRTX.exe\" \"%1\""));
    RTX_CHECK(readUserString(appKey + L"\\SupportedTypes", L".mp4") == std::wstring());
    RTX_CHECK(readUserString(appKey + L"\\SupportedTypes", L".ivf") == std::wstring());
    RTX_CHECK(readUserString(L"Software\\Classes\\.mp4", nullptr) == defaultBefore);

    rtx::sys::regDeleteTreeW(HKEY_CURRENT_USER, kOpenWithScratchRoot);
}

RTX_TEST(gui_vsr_scale_2x) {
    const auto [tw, th, sc, act] = computeViewportVsrTarget(1920, 1080, 3840, 2160);
    RTX_CHECK(act);
    RTX_CHECK_EQ(sc, 2.0);
    RTX_CHECK_EQ(tw, 3840);
    RTX_CHECK_EQ(th, 2160);
}
RTX_TEST(gui_vsr_scale_portrait_1_6875) {
    const auto [tw, th, sc, act] = computeViewportVsrTarget(720, 1280, 3840, 2160);
    RTX_CHECK(act);
    RTX_CHECK_EQ(sc, 1.6875);
    RTX_CHECK_EQ(tw, 1216);
    RTX_CHECK_EQ(th, 2160);
}
RTX_TEST(gui_ui_node_two_phase_layout_multilingual_and_dpi) {
    using rtx::ui::UiNode;
    using rtx::ui::UiNodeKind;
    // Representative scripts: measurement must wrap instead of overflowing.
    constexpr std::wstring_view kEnglish = L"Inspector row label with a long English description that wraps";
    constexpr std::wstring_view kChinese = L"检查器行标签：这是一个很长的中文说明，应当在窄窗口下自动换行而不被裁切";
    constexpr std::wstring_view kJapanese = L"インスペクター行ラベル：これは長い日本語の説明です";
    constexpr std::wstring_view kArabic = L"عنوان الصف في المفتش مع وصف طويل باللغة العربية";

    const float single_line = rtx::ui::measureTextHeight(kEnglish, 4000.0f, 96u);
    RTX_CHECK(single_line > 0.0f);
    const float narrow = rtx::ui::measureTextHeight(kEnglish, 120.0f, 96u);
    RTX_CHECK(narrow > single_line);
    RTX_CHECK(rtx::ui::measureTextHeight(kEnglish, 240.0f, 96u) <= narrow);
    for (const std::wstring_view text : {kChinese, kJapanese, kArabic}) {
        const float narrow_h = rtx::ui::measureTextHeight(text, 100.0f, 96u);
        const float wide_h = rtx::ui::measureTextHeight(text, 4000.0f, 96u);
        RTX_CHECK(wide_h > 0.0f);
        RTX_CHECK(narrow_h >= wide_h);
    }
    // Larger DPI renders larger text, so the wrapped height cannot shrink.
    RTX_CHECK(rtx::ui::measureTextHeight(kEnglish, 120.0f, 192u) >= narrow);

    UiNode nodes[6];
    nodes[0].kind = UiNodeKind::Label;
    nodes[0].text = kChinese;
    nodes[1].kind = UiNodeKind::Label;
    nodes[1].text = kArabic;
    nodes[2].kind = UiNodeKind::ScrollContainer;
    nodes[2].child_count = 3u;
    nodes[2].min_height = 60.0f;
    nodes[2].scroll_offset = 1.0e6f;  // clamps to the real maximum
    nodes[3].kind = UiNodeKind::Label;
    nodes[3].text = kEnglish;
    nodes[4].kind = UiNodeKind::Toggle;
    nodes[4].min_height = 24.0f;
    nodes[5].kind = UiNodeKind::Slider;
    nodes[5].min_height = 24.0f;

    rtx::ui::layoutColumn(nodes, 160.0f, 96u);
    // Outer flow never overlaps and never exceeds the available width.
    RTX_CHECK(nodes[0].width <= 160.0f);
    RTX_CHECK(nodes[1].y >= nodes[0].y + nodes[0].height);
    RTX_CHECK(nodes[2].y >= nodes[1].y + nodes[1].height);
    // The scroll container aggregates its children and clamps the requested offset.
    RTX_CHECK(nodes[2].content_height == nodes[3].height + nodes[4].height + nodes[5].height);
    const float max_offset = nodes[2].content_height > nodes[2].height
                                 ? nodes[2].content_height - nodes[2].height
                                 : 0.0f;
    RTX_CHECK(nodes[2].scroll_offset <= max_offset);
    if (max_offset > 0.0f) {
        RTX_CHECK(nodes[2].scroll_offset == max_offset);
        // Scrolled to the bottom: the last child ends at the viewport bottom (float tolerance).
        const float bottom = nodes[2].y + nodes[2].height;
        RTX_CHECK(nodes[5].y + nodes[5].height <= bottom + 0.5f);
        RTX_CHECK(nodes[5].y + nodes[5].height >= bottom - 0.5f);
    }
    // A zero offset leaves the first child at the viewport top.
    nodes[2].scroll_offset = 0.0f;
    rtx::ui::layoutColumn(nodes, 160.0f, 96u);
    RTX_CHECK(nodes[3].y == nodes[2].y);
}

RTX_TEST(gui_control_font_scales_with_dpi) {
    using rtx::gui::uiFontHeightForDpi;
    RTX_CHECK_EQ(uiFontHeightForDpi(96), -14);
    RTX_CHECK_EQ(uiFontHeightForDpi(120), -18);
    RTX_CHECK_EQ(uiFontHeightForDpi(144), -21);
    RTX_CHECK_EQ(uiFontHeightForDpi(192), -28);
    RTX_CHECK_EQ(uiFontHeightForDpi(288), -42);
    // Win32 control text keeps the DirectWrite canvas text scale: both are proportional to the DPI,
    // so their ratio is constant across monitors, and the 26 px layout row still fits the font.
    for (const int dpi : {96, 120, 144, 168, 192, 288}) {
        const int gdi_px = -uiFontHeightForDpi(dpi);
        const int dwrite_px = MulDiv(10, dpi, 72);  // 10 pt canvas text
        RTX_CHECK(gdi_px >= dwrite_px);
        RTX_CHECK(gdi_px - dwrite_px <= MulDiv(2, dpi, 96) + 1);
        RTX_CHECK(MulDiv(26, dpi, 96) > gdi_px);
    }
}

RTX_TEST(gui_ui_node_d2d_text_draw) {
#if defined(_WIN32)
    HDC screen = rtx::sys::getDC(nullptr);
    RTX_REQUIRE(screen != nullptr);
    HDC memory = rtx::sys::createCompatibleDC(screen);
    RTX_REQUIRE(memory != nullptr);
    HBITMAP bitmap = rtx::sys::createCompatibleBitmap(screen, 96, 32);
    RTX_REQUIRE(bitmap != nullptr);
    HGDIOBJ previous = rtx::sys::selectObject(memory, bitmap);
    RECT area{0, 0, 96, 32};
    HBRUSH black = rtx::sys::createSolidBrush(0x00000000);
    rtx::sys::fillRect(memory, &area, black);
    rtx::sys::deleteObject(black);

    // Mixed-script text through the dynamically loaded D2D/DWrite layer.
    RTX_CHECK(rtx::ui::drawText(memory, 0, 0, 96, 32, L"CineRTX 汉", 96u, 0xFFFFFFu));
    int lit = 0;
    for (int y = 0; y < 32; ++y) {
        for (int x = 0; x < 96; ++x) {
            if (rtx::sys::getPixel(memory, x, y) != 0x00000000) {
                ++lit;
            }
        }
    }
    RTX_CHECK(lit > 0);

    rtx::sys::selectObject(memory, previous);
    rtx::sys::deleteObject(bitmap);
    rtx::sys::deleteDC(memory);
    rtx::sys::releaseDC(nullptr, screen);
#endif
}

RTX_TEST(gui_vsr_bypass_below_unity) {
    const auto [dw, dh, dsc, dact] = computeViewportVsrTarget(3840, 2160, 1920, 1080);
    RTX_CHECK(!dact);
    RTX_CHECK_EQ(dsc, 0.5);
    RTX_CHECK_EQ(dw, 3840);
    RTX_CHECK_EQ(dh, 2160);

    const auto [uw, uh, usc, uact] = computeViewportVsrTarget(1920, 1080, 1920, 1080);
    RTX_CHECK(!uact);
    RTX_CHECK_EQ(usc, 1.0);
    RTX_CHECK_EQ(uw, 1920);
    RTX_CHECK_EQ(uh, 1080);
}
RTX_TEST(gui_vsr_degenerate_inputs) {
    const auto [zw, zh, zsc, zact] = computeViewportVsrTarget(0, 0, 1920, 1080);
    (void)zw; (void)zh; (void)zsc;
    RTX_CHECK(!zact);
    const auto [nw, nh, nsc, nact] = computeViewportVsrTarget(1920, 1080, -1, 540);
    (void)nw; (void)nh; (void)nsc;
    RTX_CHECK(!nact);
}
RTX_TEST(gui_vsr_even_alignment) {
    for (int src_w = 637; src_w < 700; ++src_w) {
        for (int src_h = 359; src_h < 400; ++src_h) {
            const auto [tw, th, sc, act] = computeViewportVsrTarget(src_w, src_h, 3840, 2160);
            (void)sc;
            if (act) {
                RTX_CHECK_EQ(tw % 2, 0);
                RTX_CHECK_EQ(th % 2, 0);
            }
        }
    }
}
RTX_TEST(gui_flicks_timebase) {
    using namespace std::chrono;
    RTX_CHECK_EQ(duration_cast<rtx::Flicks>(milliseconds(1)).count(), 706305600LL);
    RTX_CHECK_EQ(duration_cast<rtx::Flicks>(milliseconds(1000)).count(), 706305600000LL);
    RTX_CHECK_EQ(duration_cast<rtx::Flicks>(milliseconds(0)).count(), 0LL);
}
RTX_TEST(gui_format_vsr_scale) {
    RTX_CHECK(rtx::gui::formatVsrScale(1.6875f) == std::wstring(L"1.6875x"));
    RTX_CHECK(rtx::gui::formatVsrScale(2.0f) == std::wstring(L"2.00x"));
    RTX_CHECK(rtx::gui::formatVsrScale(0.64f) == std::wstring(L"0.64x"));
    RTX_CHECK(rtx::gui::formatVsrScale(1.0f) == std::wstring(L"1.00x"));
    RTX_CHECK(rtx::gui::formatVsrScale(0.5f) == std::wstring(L"0.50x"));
}
RTX_TEST(gui_probe_media_file) {
    const auto [mw, mh, mdur, mok] = rtx::gui::probeMediaFile(
        std::filesystem::temp_directory_path() / "rtx_gui_probe_missing_media.mp4");
    RTX_CHECK(!mok);
    RTX_CHECK_EQ(mw, 1920);
    RTX_CHECK_EQ(mh, 1080);
    RTX_CHECK_EQ(mdur, rtx::gui::kDefaultTimelineSpan.count());

    const auto [ew, eh, edur, eok] = rtx::gui::probeMediaFile(std::filesystem::path{});
    (void)eh; (void)edur;
    RTX_CHECK(!eok);
    RTX_CHECK_EQ(ew, 1920);
}
RTX_TEST(gui_flicks_timecode_format) {
    using namespace std::chrono;
    const int64_t dur_flicks = duration_cast<rtx::Flicks>(seconds(30)).count();
    rtx::LanguageState lang_state = rtx::makeLanguageState();

    const std::wstring zero = formatFlicksTimecode(lang_state, 0, dur_flicks);
    RTX_CHECK(zero.find(L"SMPTE 00:00:00:00") != std::wstring::npos);
    RTX_CHECK(zero.find(L"0 Flicks") != std::wstring::npos);
    RTX_CHECK(zero.find(L"706,305,600,000 Hz") != std::wstring::npos);

    const int64_t mid_flicks = duration_cast<rtx::Flicks>(milliseconds(1500)).count();
    const std::wstring mid = formatFlicksTimecode(lang_state, mid_flicks, dur_flicks);
    RTX_CHECK(mid.find(L"SMPTE 00:00:01:12") != std::wstring::npos);
    RTX_CHECK(mid.find(L"1059458400000 Flicks") != std::wstring::npos);

    const int64_t past_flicks = duration_cast<rtx::Flicks>(milliseconds(99999)).count();
    const std::wstring past = formatFlicksTimecode(lang_state, past_flicks, dur_flicks);
    RTX_CHECK(past.find(L"SMPTE 00:00:30:00") != std::wstring::npos);
}
#include "rtx/job_queue.h"
#include <atomic>
#include <condition_variable>
// 1500 ms at 24 fps film base = 36 frames = 00:00:01:12.
#include <mutex>
#include <vector>

// Playhead clamps to the duration.
RTX_TEST(test_encoder_job_queue_heterogeneous_dynamic_mutation) {
    std::mutex mtx;
    std::condition_variable cv;
    bool job1_started = false;
    bool allow_job1_finish = false;

    struct ExecutedJob {
        std::string input;
        rtx::TranscodeProfile profile;
    };
    std::vector<ExecutedJob> executed;
    std::mutex exec_mtx;

    rtx::Logger logger = rtx::makeLogger();
    rtx::EncoderJobQueue queue(logger, [&](const rtx::HwTranscodeOptions& opts) -> rtx::Result<rtx::HwTranscodeReport> {
        {
            std::lock_guard<std::mutex> lk(exec_mtx);
            rtx::TranscodeProfile p{};
            p.input = opts.input_path.string();
            p.output = opts.output_path.string();
            p.codec = (opts.codec == rtx::VideoCodec::AV1) ? "av1" : "hevc";
            p.rate_control = opts.rate_control == 3 ? "cq" : (opts.rate_control == 4 ? "crf" : "vbr");
            p.qp = opts.qp;
            p.pipeline_order = opts.vsr_before_fg ? "vsr-first" : "fg-first";
            executed.push_back({opts.input_path.string(), p});
        }
        if (opts.input_path.string().find("job1") != std::string::npos) {
            {
                std::lock_guard<std::mutex> lk(mtx);
                job1_started = true;
            }
            cv.notify_all();
            std::unique_lock<std::mutex> lk(mtx);
            cv.wait(lk, [&] { return allow_job1_finish; });
        }
        rtx::HwTranscodeReport r{};
        r.frames_encoded = 10;
        return r;
    });

    rtx::TranscodeProfile p1{};
    p1.input = "job1.mp4";
    p1.output = "job1_out.mp4";
    p1.codec = "av1";
    p1.rate_control = "cq";
    p1.qp = 20;
    p1.pipeline_order = "vsr-first";

    rtx::TranscodeProfile p2{};
    p2.input = "job2.mp4";
    p2.output = "job2_out.mp4";
    p2.codec = "av1";
    p2.rate_control = "cq";
    p2.qp = 24;
    p2.pipeline_order = "vsr-first";

    rtx::TranscodeProfile p3{};
    p3.input = "job3.mp4";
    p3.output = "job3_out.mp4";
    p3.codec = "hevc";
    p3.rate_control = "vbr";
    p3.qp = 26;
    p3.pipeline_order = "fg-first";

    auto j1_res = queue.enqueueJob({std::filesystem::path("job1.mp4")}, p1);
    RTX_CHECK(j1_res.has_value());
    auto j1_id = j1_res.value();
    (void)j1_id;

    auto j2_res = queue.enqueueJob({std::filesystem::path("job2.mp4")}, p2);
    RTX_CHECK(j2_res.has_value());
    auto j2_id = j2_res.value();

    auto j3_res = queue.enqueueJob({std::filesystem::path("job3.mp4")}, p3);
    RTX_CHECK(j3_res.has_value());
    auto j3_id = j3_res.value();

    queue.startWorker();

    {
        std::unique_lock<std::mutex> lk(mtx);
        cv.wait(lk, [&] { return job1_started; });
    }
    auto m_res = queue.moveJob(j3_id, -1);
    RTX_CHECK(m_res.has_value());

    auto r_res = queue.removeJob(j2_id);
    RTX_CHECK(r_res.has_value());

    rtx::TranscodeProfile p4{};
    p4.input = "job4.mp4";
// Wait until Job 1 is actively running
    p4.output = "job4_out.mp4";
    p4.codec = "hevc";
    p4.rate_control = "cq";
    p4.qp = 28;
    p4.pipeline_order = "vsr-first";
// Dynamic queue mutations while Job 1 is running:
// 1. Move Job 3 before Job 2
    auto j4_res = queue.enqueueJob({std::filesystem::path("job4.mp4")}, p4);
    RTX_CHECK(j4_res.has_value());

// 2. Remove Job 2
    {
        std::lock_guard<std::mutex> lk(mtx);
        allow_job1_finish = true;
// 3. Enqueue Job 4
    }
    cv.notify_all();

    while (queue.isWorkerRunning()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    queue.stopQueue(true);

    std::lock_guard<std::mutex> lk(exec_mtx);
    RTX_CHECK_EQ(executed.size(), 3u);
// Unblock Job 1 to finish
    if (executed.size() == 3) {
        RTX_CHECK(executed[0].input.find("job1.mp4") != std::string::npos);
        RTX_CHECK_EQ(executed[0].profile.codec, "av1");
        RTX_CHECK_EQ(executed[0].profile.rate_control, "cq");
        RTX_CHECK_EQ(executed[0].profile.qp, 20);

// Wait for queue to process remaining jobs and become idle
        RTX_CHECK(executed[1].input.find("job3.mp4") != std::string::npos);
        RTX_CHECK_EQ(executed[1].profile.codec, "hevc");
        RTX_CHECK_EQ(executed[1].profile.rate_control, "vbr");
        RTX_CHECK_EQ(executed[1].profile.pipeline_order, "fg-first");

// Verify executions and order
        RTX_CHECK(executed[2].input.find("job4.mp4") != std::string::npos);
        RTX_CHECK_EQ(executed[2].profile.codec, "hevc");
        RTX_CHECK_EQ(executed[2].profile.rate_control, "cq");
        RTX_CHECK_EQ(executed[2].profile.qp, 28);
    }
}

// E-2 (ISSUE-034): the Win32 GUI leaves auto_output at its default (true) while
// the Output File field carries the user's choice. The job snapshot must freeze
// that path at enqueue time and the worker must not re-derive it.
RTX_TEST(gui_job_queue_explicit_output_survives_auto_output) {
    std::mutex exec_mtx;
    std::vector<std::filesystem::path> executed_outputs;
    rtx::Logger logger = rtx::makeLogger();
    rtx::EncoderJobQueue queue(logger,
        [&](const rtx::HwTranscodeOptions& opts) -> rtx::Result<rtx::HwTranscodeReport> {
            {
                std::lock_guard<std::mutex> lk(exec_mtx);
                executed_outputs.push_back(opts.output_path);
            }
            rtx::HwTranscodeReport report{};
            report.frames_encoded = 1;
            return report;
        });

    const std::filesystem::path input =
        std::filesystem::temp_directory_path() / "cinertx_e2_auto_in.mp4";
    const std::filesystem::path chosen =
        std::filesystem::temp_directory_path() / "cinertx_e2_chosen_out.mp4";
    rtx::TranscodeProfile profile{};
    profile.input = rtx::str::pathToUtf8(input);
    profile.output = rtx::str::pathToUtf8(chosen);
    profile.codec = "av1";
    RTX_CHECK(profile.auto_output);  // the GUI job path never clears the flag
    auto enq = queue.enqueueJob({input}, profile, input.parent_path());
    RTX_REQUIRE(enq.has_value());
    queue.startWorker();
    for (int i = 0; i < 600 && queue.isWorkerRunning(); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    queue.stopQueue(true);

    std::lock_guard<std::mutex> lk(exec_mtx);
    RTX_REQUIRE_EQ(executed_outputs.size(), 1u);
    RTX_CHECK_EQ(executed_outputs.front(), chosen);
}

// E-2: editing a Pending job's output must refresh the frozen snapshot path
// instead of keeping the stale one (the GUI syncs UI edits through updatePendingJob).
RTX_TEST(gui_job_queue_update_refreshes_frozen_output) {
    std::mutex exec_mtx;
    std::vector<std::filesystem::path> executed_outputs;
    rtx::Logger logger = rtx::makeLogger();
    rtx::EncoderJobQueue queue(logger,
        [&](const rtx::HwTranscodeOptions& opts) -> rtx::Result<rtx::HwTranscodeReport> {
            {
                std::lock_guard<std::mutex> lk(exec_mtx);
                executed_outputs.push_back(opts.output_path);
            }
            rtx::HwTranscodeReport report{};
            report.frames_encoded = 1;
            return report;
        });

    const std::filesystem::path input =
        std::filesystem::temp_directory_path() / "cinertx_e2_update_in.mp4";
    const std::filesystem::path first =
        std::filesystem::temp_directory_path() / "cinertx_e2_first_out.mp4";
    const std::filesystem::path second =
        std::filesystem::temp_directory_path() / "cinertx_e2_second_out.mp4";
    rtx::TranscodeProfile profile{};
    profile.input = rtx::str::pathToUtf8(input);
    profile.output = rtx::str::pathToUtf8(first);
    profile.codec = "av1";
    auto enq = queue.enqueueJob({input}, profile, input.parent_path());
    RTX_REQUIRE(enq.has_value());
    rtx::TranscodeProfile updated = profile;
    updated.output = rtx::str::pathToUtf8(second);
    RTX_REQUIRE(queue.updatePendingJob(*enq, updated).has_value());
    queue.startWorker();
    for (int i = 0; i < 600 && queue.isWorkerRunning(); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    queue.stopQueue(true);

    std::lock_guard<std::mutex> lk(exec_mtx);
    RTX_REQUIRE_EQ(executed_outputs.size(), 1u);
    RTX_CHECK_EQ(executed_outputs.front(), second);
}

// Non-regression: with no explicit output, the worker still derives the name
// from the input and places it in the job's output directory (WebUI auto path).
RTX_TEST(gui_job_queue_auto_output_still_derives_into_output_dir) {
    std::mutex exec_mtx;
    std::vector<std::filesystem::path> executed_outputs;
    rtx::Logger logger = rtx::makeLogger();
    rtx::EncoderJobQueue queue(logger,
        [&](const rtx::HwTranscodeOptions& opts) -> rtx::Result<rtx::HwTranscodeReport> {
            {
                std::lock_guard<std::mutex> lk(exec_mtx);
                executed_outputs.push_back(opts.output_path);
            }
            rtx::HwTranscodeReport report{};
            report.frames_encoded = 1;
            return report;
        });

    const std::filesystem::path input =
        std::filesystem::temp_directory_path() / "cinertx_e2_plain_in.mp4";
    const std::filesystem::path out_dir =
        std::filesystem::temp_directory_path() / "cinertx_e2_auto_out_dir";
    rtx::TranscodeProfile profile{};
    profile.input = rtx::str::pathToUtf8(input);
    profile.output.clear();
    profile.auto_output = true;
    profile.codec = "av1";
    auto enq = queue.enqueueJob({input}, profile, out_dir);
    RTX_REQUIRE(enq.has_value());
    queue.startWorker();
    for (int i = 0; i < 600 && queue.isWorkerRunning(); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    queue.stopQueue(true);

    std::lock_guard<std::mutex> lk(exec_mtx);
    RTX_REQUIRE_EQ(executed_outputs.size(), 1u);
    RTX_CHECK_EQ(executed_outputs.front(), out_dir / "cinertx_e2_plain_in_remaster_av1.mp4");
}

#if defined(_WIN32)
#include "preview_viewport.h"
#include "rtx/string_utils.h"
#include <array>
#include <chrono>
#include <d3d12.h>
#include <memory>
#include <thread>

RTX_TEST(gui_preview_viewport_composition_swapchain_live) {
    HMODULE d3d12_mod = LoadLibraryW(L"d3d12.dll");
    if (!d3d12_mod) return;
    using D3D12CreateDeviceFn = HRESULT(WINAPI*)(IUnknown*, D3D_FEATURE_LEVEL, REFIID, void**);
    auto create_dev = reinterpret_cast<D3D12CreateDeviceFn>(
        GetProcAddress(d3d12_mod, "D3D12CreateDevice"));
    if (!create_dev) { FreeLibrary(d3d12_mod); return; }
    ID3D12Device* raw_dev = nullptr;
    if (FAILED(create_dev(nullptr, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device),
                          reinterpret_cast<void**>(&raw_dev))) || !raw_dev) {
        FreeLibrary(d3d12_mod);
        return;
    }
    rtx::ComPtr<ID3D12Device> device(raw_dev);
    HWND host = CreateWindowExW(0, L"STATIC", L"CineRTXViewportTestHost",
                                WS_OVERLAPPEDWINDOW, 0, 0, 320, 180,
                                nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    RTX_REQUIRE(host != nullptr);
    {
        rtx::gui::DeferredRetirementPool deferred_pool{};
        rtx::Logger logger = rtx::makeLogger();
        auto vp_res = rtx::gui::PreviewViewport::create(logger, host, 320, 180, deferred_pool);
        RTX_REQUIRE(vp_res.has_value());
        D3D12_HEAP_PROPERTIES heap_props{};
        heap_props.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC buf_desc{};
        buf_desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        buf_desc.Width = 256ull * 256ull * 4ull;
        buf_desc.Height = 1;
        buf_desc.DepthOrArraySize = 1;
        buf_desc.MipLevels = 1;
        buf_desc.Format = DXGI_FORMAT_UNKNOWN;
        buf_desc.SampleDesc.Count = 1;
        buf_desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        ID3D12Resource* raw_buf = nullptr;
        RTX_REQUIRE(SUCCEEDED(device->CreateCommittedResource(
            &heap_props, D3D12_HEAP_FLAG_NONE, &buf_desc,
            D3D12_RESOURCE_STATE_COMMON, nullptr, __uuidof(ID3D12Resource),
            reinterpret_cast<void**>(&raw_buf))));
        rtx::ComPtr<ID3D12Resource> dummy_frame(raw_buf);
        auto flags = std::make_shared<std::array<std::atomic<std::uint32_t>, 3>>();
        (*flags)[0].store(1, std::memory_order_release);
        vp_res->presentShared(device.get(), dummy_frame.get(), 256u * 4u, 256u, 256u, 0u, 0u,
                              false, 100.0f, rtx::gui::PreviewSlotTicket{flags, 0u});
        RTX_CHECK(!vp_res->deviceLost());
        if (vp_res->lastPresentSkipped()) {
            // Session 0 / no DWM: CreateSwapChainForComposition is unavailable in this environment.
            RTX_SKIP("[SKIP-ENV] composition swap chain unavailable in this session; present assertions skipped\n");
        } else {
            RTX_CHECK(vp_res->waitForGpuIdle(2000).has_value());
            RTX_CHECK_EQ((*flags)[0].load(std::memory_order_acquire), 0u);
            // F-2: the teardown drain runs on another thread and waits for the submitted work.
            rtx::gui::ReleaseHook drain = vp_res->takeDrain();
            RTX_CHECK(drain != nullptr);
            if (drain) {
                drain();
                RTX_CHECK(vp_res->waitForGpuIdle(0).has_value());
            }
        }
    }
    DestroyWindow(host);
    FreeLibrary(d3d12_mod);
}

RTX_TEST(gui_job_queue_enqueue_and_worker_real_transcode) {
    wchar_t exe_buf[1024]{};
    const DWORD n = GetModuleFileNameW(nullptr, exe_buf, static_cast<DWORD>(std::size(exe_buf)));
    std::filesystem::path fixture =
        (n > 0) ? (std::filesystem::path(exe_buf).parent_path() / "fixtures" / "h264_25fps_gop12.mkv")
                : std::filesystem::path("fixtures/h264_25fps_gop12.mkv");
    if (!std::filesystem::exists(fixture)) return;
    const std::filesystem::path out_file =
        std::filesystem::temp_directory_path() / "cinertx_p13r2_e2e_out.mp4";
    std::error_code ec;
    std::filesystem::remove(out_file, ec);
    rtx::Logger logger = rtx::makeLogger();
    rtx::EncoderJobQueue queue(logger);
    rtx::TranscodeProfile profile{};
    profile.input = rtx::str::pathToUtf8(fixture);
    profile.output = rtx::str::pathToUtf8(out_file);
    profile.auto_output = false;
    profile.codec = "av1";
    profile.rate_control = "cq";
    profile.qp = 26;
    profile.preset = 5;
    profile.fps_mode = "original";
    profile.copy_audio = false;
    profile.frames = 10;
    auto enq = queue.enqueueJob({fixture}, profile, out_file.parent_path());
    RTX_REQUIRE(enq.has_value());
    queue.startWorker();
    for (int i = 0; i < 600 && queue.isWorkerRunning(); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    queue.stopQueue(true);
    auto job = queue.findJob(enq.value());
    RTX_REQUIRE(job.has_value());
    RTX_CHECK(rtx::encoderJobStatus(*job) == rtx::JobStatus::Completed);
    RTX_CHECK(std::filesystem::exists(out_file));
    RTX_CHECK(std::filesystem::file_size(out_file, ec) > 0u);
    std::filesystem::remove(out_file, ec);
}
#endif

RTX_TEST(gui_play_button_returns_to_play_at_eof) {
    using rtx::PlaybackState;
    RTX_CHECK(rtx::gui::playbackUiPlaying(true, PlaybackState::Playing));
    RTX_CHECK(rtx::gui::playbackUiPlaying(true, PlaybackState::Seeking));
    // EOF: the button returns to Play; the session stays alive with its last frame. A failed session also
    // returns to Play because the status poll stops it.
    RTX_CHECK(!rtx::gui::playbackUiPlaying(true, PlaybackState::Ended));
    RTX_CHECK(!rtx::gui::playbackUiPlaying(true, PlaybackState::Failed));
    RTX_CHECK(!rtx::gui::playbackUiPlaying(false, PlaybackState::Paused));
    RTX_CHECK(!rtx::gui::playbackUiPlaying(false, PlaybackState::Ended));
}

RTX_TEST(gui_auto_gears_show_in_player_combos) {
    // Combo order: VSR {off, 1.5x, 2x, 3x, 4x}, quality {1..4}, interpolation {off, nvofa, rife}, factor {2, 3, 4}.
    rtx::PlayerEnhancement gears;
    gears.vsr_scale = rtx::PlayerVsrScale::X1_5;
    gears.vsr_quality = 1;
    gears.interp = rtx::PlayerInterp::Nvofa;
    gears.interp_factor = 3;
    RTX_CHECK(rtx::gui::playerGearComboIndices(gears) == (std::array<int, 4>{1, 0, 1, 1}));
    gears.vsr_scale = rtx::PlayerVsrScale::X4;
    gears.vsr_quality = 4;
    gears.interp = rtx::PlayerInterp::Rife;
    gears.interp_factor = 4;
    RTX_CHECK(rtx::gui::playerGearComboIndices(gears) == (std::array<int, 4>{4, 3, 2, 2}));
    gears.vsr_scale = rtx::PlayerVsrScale::Off;
    gears.interp = rtx::PlayerInterp::Off;
    gears.interp_factor = 2;
    RTX_CHECK(rtx::gui::playerGearComboIndices(gears) == (std::array<int, 4>{0, 3, 0, 0}));
    // Whatever the ladder and the governor resolve for a 24 fps source stays inside the combo ranges.
    for (int32_t rung = 0; rung < rtx::kPlayerVsrRungCount; ++rung) {
        for (int32_t drop = 0; drop < 3; ++drop) {
            for (bool switched : {false, true}) {
                const rtx::PlayerEnhancement resolved =
                    rtx::resolvePlayerGears(gears, 24.0, rtx::PlayerAutoGear{rung, drop, switched});
                const auto [vsr, quality, interp, factor] = rtx::gui::playerGearComboIndices(resolved);
                RTX_CHECK(vsr >= 0 && vsr < 5 && quality >= 0 && quality < 4 && interp >= 0 && interp < 3 &&
                          factor >= 0 && factor < 3);
            }
        }
    }
}

RTX_TEST(gui_player_gears_editable_only_in_manual_mode) {
    RTX_CHECK(rtx::gui::playerGearsEditable(0));
    for (int index = 1; index <= 4; ++index) {
        RTX_CHECK(!rtx::gui::playerGearsEditable(index));
    }
}

RTX_TEST(gui_aspect_fit_draw_rect_and_dual_color_flags) {
    // Doc 44 Step 1.2: Exact aspect-fit drawRect verification across 16:9, 9:16, 21:9
    const auto r1 = rtx::gui::computeAspectFitDrawRect(1000, 700, 1920, 1080);
    RTX_CHECK_EQ(r1[0], 0);
    RTX_CHECK_EQ(r1[1], 68);
    RTX_CHECK_EQ(r1[2], 1000);
    RTX_CHECK_EQ(r1[3], 563);

    const auto r2 = rtx::gui::computeAspectFitDrawRect(1000, 700, 720, 1280);
    RTX_CHECK_EQ(r2[0], 303);
    RTX_CHECK_EQ(r2[1], 0);
    RTX_CHECK_EQ(r2[2], 394);
    RTX_CHECK_EQ(r2[3], 700);

    const auto r3 = rtx::gui::computeAspectFitDrawRect(960, 540, 2560, 1080);
    RTX_CHECK_EQ(r3[0], 0);
    RTX_CHECK_EQ(r3[1], 67);
    RTX_CHECK_EQ(r3[2], 960);
    RTX_CHECK_EQ(r3[3], 405);

    RTX_CHECK_EQ(rtx::gui::kPreviewLeftPq, 1u);
    RTX_CHECK_EQ(rtx::gui::kPreviewRightPq | rtx::gui::kPreviewRightBt2020, 40u);
}

RTX_TEST(gui_transcode_preview_dynamic_resolution_and_hdr10_flags) {
    // Phase 14 (P-1): active rectangle inside the fixed square preview envelope, mirroring the pack kernel.
    uint32_t ax = 0u, ay = 0u, aw = 0u, ah = 0u;
    rtx_preview_fit_rect(3840u, 2160u, &ax, &ay, &aw, &ah);
    RTX_CHECK_EQ(aw, 960u);
    RTX_CHECK_EQ(ah, 540u);
    RTX_CHECK_EQ(ax, 0u);
    RTX_CHECK_EQ(ay, 210u);
    rtx_preview_fit_rect(2160u, 3840u, &ax, &ay, &aw, &ah);
    RTX_CHECK_EQ(aw, 540u);
    RTX_CHECK_EQ(ah, 960u);
    RTX_CHECK_EQ(ax, 210u);
    RTX_CHECK_EQ(ay, 0u);
    rtx_preview_fit_rect(2560u, 2560u, &ax, &ay, &aw, &ah);
    RTX_CHECK_EQ(aw, 960u);
    RTX_CHECK_EQ(ah, 960u);
    rtx_preview_fit_rect(3440u, 1440u, &ax, &ay, &aw, &ah);
    RTX_CHECK_EQ(aw, 960u);
    RTX_CHECK_EQ(ay, (960u - ah) / 2u);
    RTX_CHECK(ah > 0u && ah < 960u);
    rtx_preview_fit_rect(0u, 0u, &ax, &ay, &aw, &ah);
    RTX_CHECK_EQ(aw, RTX_PREVIEW_ENVELOPE);
    RTX_CHECK_EQ(ah, RTX_PREVIEW_ENVELOPE);
    // The transcode preview follows the output canvas: portrait AutoDirect is 9:16, pillarbox is 16:9.
    {
        const auto [cw, ch, s1, s2, s3, s4, s5, s6, po] = rtx::calculateSmartGeometry(1080, 1920);
        (void)s1; (void)s2; (void)s3; (void)s4; (void)s5; (void)s6; (void)po;
        uint32_t fx = 0u, fy = 0u, fw = 0u, fh = 0u;
        rtx_preview_fit_rect(static_cast<uint32_t>(cw), static_cast<uint32_t>(ch), &fx, &fy, &fw, &fh);
        RTX_CHECK_EQ(fw, 540u);
        RTX_CHECK_EQ(fh, 960u);
        RTX_CHECK_EQ(fx, 210u);
    }
    {
        const auto [cw, ch, s1, s2, s3, s4, s5, s6, po] =
            rtx::calculateSmartGeometry(1080, 1920, rtx::GeometryTargetMode::Pillarbox, 3840, 2160);
        (void)s1; (void)s2; (void)s3; (void)s4; (void)s5; (void)s6; (void)po;
        uint32_t fx = 0u, fy = 0u, fw = 0u, fh = 0u;
        rtx_preview_fit_rect(static_cast<uint32_t>(cw), static_cast<uint32_t>(ch), &fx, &fy, &fw, &fh);
        RTX_CHECK_EQ(fw, 960u);
        RTX_CHECK_EQ(fh, 540u);
    }

    // Doc 48 Surgery 2: HDR10 (PQ) input -> dual-side PQ + BT.2020 flags & 1000 nits
    rtx::MediaInfo hdr10_info{};
    hdr10_info.color = {rtx::ColorPrimaries::BT2020, rtx::TransferFunction::SMPTE2084,
                        rtx::MatrixCoefficients::BT2020NC, rtx::ColorRange::Limited};
    hdr10_info.hdr.cll = {1000u, 400u};
    rtx::TranscodeProfile hdr_prof{};
    hdr_prof.peak_nits = 1000;
    const auto [f_hdr, l_hdr, r_hdr] = rtx::gui::computeTranscodePreviewColorParams(hdr10_info, hdr_prof, 1000.0f);
    RTX_CHECK((f_hdr & rtx::gui::kPreviewLeftPq) != 0u);
    RTX_CHECK((f_hdr & rtx::gui::kPreviewLeftBt2020) != 0u);
    RTX_CHECK((f_hdr & rtx::gui::kPreviewRightPq) != 0u);
    RTX_CHECK((f_hdr & rtx::gui::kPreviewRightBt2020) != 0u);
    RTX_CHECK_EQ(static_cast<int>(l_hdr), 1000);
    RTX_CHECK_EQ(static_cast<int>(r_hdr), 1000);

    // SDR input + TrueHDR (600 nits) output -> left SDR (100 nits), right PQ+BT.2020 (600 nits)
    rtx::MediaInfo sdr_info{};
    sdr_info.color = {rtx::ColorPrimaries::BT709, rtx::TransferFunction::BT709,
                      rtx::MatrixCoefficients::BT709, rtx::ColorRange::Limited};
    rtx::TranscodeProfile truehdr_prof{};
    truehdr_prof.peak_nits = 600;
    const auto [f_th, l_th, r_th] = rtx::gui::computeTranscodePreviewColorParams(sdr_info, truehdr_prof, 600.0f);
    RTX_CHECK((f_th & rtx::gui::kPreviewLeftPq) == 0u);
    RTX_CHECK((f_th & rtx::gui::kPreviewLeftHlg) == 0u);
    RTX_CHECK((f_th & rtx::gui::kPreviewRightPq) != 0u);
    RTX_CHECK((f_th & rtx::gui::kPreviewRightBt2020) != 0u);
    RTX_CHECK_EQ(static_cast<int>(l_th), 100);
    RTX_CHECK_EQ(static_cast<int>(r_th), 600);

    // HLG input -> left HLG + BT.2020 (1000 nits)
    rtx::MediaInfo hlg_info{};
    hlg_info.color = {rtx::ColorPrimaries::BT2020, rtx::TransferFunction::HLG,
                      rtx::MatrixCoefficients::BT2020NC, rtx::ColorRange::Limited};
    const auto [f_hlg, l_hlg, r_hlg] = rtx::gui::computeTranscodePreviewColorParams(hlg_info, hdr_prof, 1000.0f);
    RTX_CHECK((f_hlg & rtx::gui::kPreviewLeftHlg) != 0u);
    RTX_CHECK((f_hlg & rtx::gui::kPreviewLeftBt2020) != 0u);
    RTX_CHECK_EQ(static_cast<int>(l_hlg), 1000);
    RTX_CHECK_EQ(static_cast<int>(r_hlg), 1000);
}

RTX_TEST(gui_job_queue_concurrent_pool_and_vram_retry_gate) {
    // Phase 14 (P-2): a two-worker pool runs two jobs concurrently; each job keeps
    // its own options snapshot and cancel flag, and an out-of-memory result waits
    // for a running job to finish instead of failing the job outright.
    std::mutex seen_mutex;
    std::vector<std::pair<std::string, int>> seen;  // (input path, target fps)
    std::atomic<int> active{0};
    std::atomic<int> peak{0};
    std::atomic<int> calls{0};
    // Deterministic handshake: no polling sleeps.  Windows rounds sleep_for(1ms)
    // up to the ~15.6ms timer tick, which made the old spin last ~62s and miss
    // the peer's short runner window.
    std::mutex gate_mutex;
    std::condition_variable gate_cv;
    int ever_entered = 0;
    bool oom_returned = false;
    bool retry_entered = false;
    auto wait_gate = [&](auto predicate, std::chrono::milliseconds bound) {
        std::unique_lock<std::mutex> lock(gate_mutex);
        gate_cv.wait_for(lock, bound, predicate);
    };
    auto runner = [&](const rtx::HwTranscodeOptions& opts) -> rtx::Result<rtx::HwTranscodeReport> {
        const int call = calls.fetch_add(1);
        const int now = active.fetch_add(1) + 1;
        int prior = peak.load();
        while (now > prior && !peak.compare_exchange_weak(prior, now)) {
        }
        {
            std::lock_guard<std::mutex> lock(gate_mutex);
            ++ever_entered;
        }
        gate_cv.notify_all();
        if (call == 0) {
            // Hold the first job until the peer entered, the simulated OOM was
            // returned and the retry entered: the retry gate therefore always
            // observes a running peer.  The bounds are liveness guards only;
            // the assertions below still decide pass/fail.
            wait_gate([&] { return ever_entered >= 2; }, std::chrono::seconds(5));
            wait_gate([&] { return oom_returned; }, std::chrono::seconds(5));
            wait_gate([&] { return retry_entered; }, std::chrono::seconds(5));
        } else {
            if (call == 2) {
                {
                    std::lock_guard<std::mutex> lock(gate_mutex);
                    retry_entered = true;
                }
                gate_cv.notify_all();
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        {
            std::lock_guard<std::mutex> lock(seen_mutex);
            seen.emplace_back(opts.input_path.string(), static_cast<int>(opts.target_fps.num));
        }
        active.fetch_sub(1);
        if (call == 1) {
            {
                std::lock_guard<std::mutex> lock(gate_mutex);
                oom_returned = true;
            }
            gate_cv.notify_all();
            return std::unexpected(rtx::err(rtx::ErrorCode::OutOfMemory, "simulated vram exhaustion"));
        }
        return rtx::HwTranscodeReport{};
    };

    rtx::Logger logger = rtx::makeLogger();
    rtx::EncoderJobQueue queue(logger, runner);
    queue.setMaxConcurrentJobs(2u);
    rtx::TranscodeProfile profile_a{};
    profile_a.input = "clipA.mp4";
    profile_a.fps_mode = "120-rife";
    profile_a.rife_engine = "engine.engine";
    rtx::TranscodeProfile profile_b = profile_a;
    profile_b.input = "clipB.mp4";
    profile_b.fps_mode = "60-nvofa";
    RTX_REQUIRE(queue.enqueueJob({std::filesystem::path("clipA.mp4")}, profile_a).has_value());
    RTX_REQUIRE(queue.enqueueJob({std::filesystem::path("clipB.mp4")}, profile_b).has_value());
    queue.startWorker();
    const auto queue_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (queue.isWorkerRunning() && std::chrono::steady_clock::now() < queue_deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    RTX_CHECK(!queue.isWorkerRunning());
    RTX_CHECK_EQ(peak.load(), 2);

    const auto jobs = queue.snapshot();
    RTX_REQUIRE_EQ(jobs.size(), 2u);
    for (const auto& job : jobs) {
        RTX_CHECK(rtx::encoderJobStatus(job) == rtx::JobStatus::Completed);
    }
    // Each job ran with its own snapshot; exactly one job was retried after the
    // simulated out-of-memory result, and no profile crossed over.
    std::vector<std::pair<std::string, int>> seen_snapshot;
    {
        std::lock_guard<std::mutex> lock(seen_mutex);
        seen_snapshot = seen;
    }
    int runs_a = 0;
    int runs_b = 0;
    bool mixed = false;
    for (const auto& [input, fps] : seen_snapshot) {
        if (input == "clipA.mp4") {
            ++runs_a;
            mixed = mixed || fps != 120;
        } else if (input == "clipB.mp4") {
            ++runs_b;
            mixed = mixed || fps != 60;
        } else {
            mixed = true;
        }
    }
    RTX_CHECK(!mixed);
    RTX_CHECK_EQ(runs_a + runs_b, 3);
    RTX_CHECK_EQ(std::min(runs_a, runs_b), 1);
    RTX_CHECK_EQ(std::max(runs_a, runs_b), 2);

    // A single-slot pool serialises: two jobs never overlap.
    peak.store(0);
    active.store(0);
    rtx::EncoderJobQueue serial(logger, runner);
    serial.setMaxConcurrentJobs(1u);
    RTX_REQUIRE(serial.enqueueJob({std::filesystem::path("clipC.mp4")}, profile_a).has_value());
    RTX_REQUIRE(serial.enqueueJob({std::filesystem::path("clipD.mp4")}, profile_b).has_value());
    serial.startWorker();
    const auto serial_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (serial.isWorkerRunning() && std::chrono::steady_clock::now() < serial_deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    RTX_CHECK(!serial.isWorkerRunning());
    RTX_CHECK_EQ(peak.load(), 1);
}

RTX_TEST(gui_drop_then_switch_120rife_queue_isolation) {
    // Doc 59 Case 4: Drop-to-queue immediate Pending + activeSyncIds targeted 120-rife sync + multi-job isolation.
    RTX_CHECK_EQ(rtx::gui::fpsModeStringFromIndex(0), std::string_view("original"));
    RTX_CHECK_EQ(rtx::gui::fpsModeStringFromIndex(1), std::string_view("60-nvofa"));
    RTX_CHECK_EQ(rtx::gui::fpsModeStringFromIndex(2), std::string_view("120-nvofa"));
    RTX_CHECK_EQ(rtx::gui::fpsModeStringFromIndex(3), std::string_view("60-rife"));
    RTX_CHECK_EQ(rtx::gui::fpsModeStringFromIndex(4), std::string_view("120-rife"));
    RTX_CHECK_EQ(rtx::gui::fpsModeIndexFromString("120-rife"), 4);
    RTX_CHECK_EQ(rtx::gui::fpsModeIndexFromString("unknown"), 1);

    rtx::Logger logger = rtx::makeLogger();
    rtx::EncoderJobQueue queue(logger);
    rtx::TranscodeProfile default_prof{};
    default_prof.fps_mode = "60-nvofa";
    auto idA = queue.enqueueJob({std::filesystem::path("clipA.mp4")}, default_prof);
    RTX_REQUIRE(idA.has_value());
    // Phase 14 (P-2): the inspector targets exactly one job; no implicit multi-job broadcast.
    const uint64_t activeSyncId = idA.value();

    rtx::TranscodeProfile rife120_prof = default_prof;
    rife120_prof.fps_mode = std::string(rtx::gui::fpsModeStringFromIndex(4));
    RTX_REQUIRE(rtx::validateAndNormalizeProfile(rife120_prof, false).has_value());
    RTX_REQUIRE(queue.updatePendingJob(activeSyncId, rife120_prof).has_value());
    const rtx::HwTranscodeOptions optsA = rtx::profileToHwOptions(rife120_prof);
    RTX_CHECK(optsA.fruc_enabled);
    RTX_CHECK_EQ(optsA.target_fps.num, 120);
    RTX_CHECK_EQ(optsA.target_fps.den, 1);
    RTX_CHECK(!optsA.rife_engine_path.empty());

    auto idB = queue.enqueueJob({std::filesystem::path("clipB.mp4")}, default_prof);
    RTX_REQUIRE(idB.has_value());
    auto jobA = queue.findJob(idA.value());
    auto jobB = queue.findJob(idB.value());
    RTX_REQUIRE(jobA.has_value() && jobB.has_value());
    RTX_CHECK_EQ(std::get<5>(*jobA).fps_mode, std::string("120-rife"));
    RTX_CHECK_EQ(std::get<5>(*jobB).fps_mode, std::string("60-nvofa"));
}

RTX_TEST(test_merge_concat_homogeneity_classification) {
    const std::filesystem::path fix_dir = std::filesystem::current_path() / "fixtures";
    const std::filesystem::path h264 = fix_dir / "h264_25fps_gop12.mkv";
    const std::filesystem::path hevc = fix_dir / "hevc_25fps_gop12.mkv";
    if (!std::filesystem::exists(h264) || !std::filesystem::exists(hevc)) {
        const std::vector<std::filesystem::path> single_clip = {h264};
        RTX_CHECK(rtx::areConcatInputsHomogeneous(single_clip));
        return;
    }
    const std::vector<std::filesystem::path> homogeneous = {h264, h264};
    RTX_CHECK(rtx::areConcatInputsHomogeneous(homogeneous));

    const std::vector<std::filesystem::path> heterogeneous = {h264, hevc};
    RTX_CHECK(!rtx::areConcatInputsHomogeneous(heterogeneous));
}

RTX_TEST(dag_contract_validation_and_auto_tonemap) {
    using rtx::gui::DagColorContract;
    using rtx::gui::DagNodeContract;
    const DagNodeContract nvdec{1u, "NVDEC", DagColorContract::SdrBt709_8Bit, DagColorContract::SdrBt709_8Bit};
    const DagNodeContract truehdr{2u, "TrueHDR", DagColorContract::SdrBt709_8Bit, DagColorContract::HdrBt2020Pq_10Bit};
    const DagNodeContract vsr_sdr{3u, "VSR_SDR", DagColorContract::SdrBt709_8Bit, DagColorContract::SdrBt709_8Bit};

    const auto ok_edge = rtx::gui::validateDagEdge(nvdec, truehdr);
    RTX_CHECK(std::get<0>(ok_edge));
    RTX_CHECK(!std::get<1>(ok_edge));

    const auto hdr_to_sdr = rtx::gui::validateDagEdge(truehdr, vsr_sdr);
    RTX_CHECK(!std::get<0>(hdr_to_sdr));
    RTX_CHECK(std::get<1>(hdr_to_sdr));
    RTX_CHECK_EQ(std::string(std::get<2>(hdr_to_sdr)), std::string("VSR_SDR"));

    RTX_CHECK(rtx::gui::hitTestRect(10.0f, 20.0f, 100.0f, 40.0f, 50.0f, 35.0f));
    RTX_CHECK(!rtx::gui::hitTestRect(10.0f, 20.0f, 100.0f, 40.0f, 5.0f, 35.0f));
}

RTX_TEST(i18n_vformat_and_relayout_flag) {
    rtx::LanguageState lang_state = rtx::makeLanguageState();
    const rtx::Language orig = rtx::currentLanguage(lang_state);
    const rtx::Language toggled = (orig == rtx::Language::Zh) ? rtx::Language::En : rtx::Language::Zh;
    rtx::setLanguage(lang_state, toggled);
    RTX_CHECK(rtx::currentLanguage(lang_state) == toggled);
    const std::string title = rtx::formatI18n(lang_state, rtx::StrId::AppTitle);
    RTX_CHECK(!title.empty());
    rtx::setLanguage(lang_state, orig);
    RTX_CHECK(rtx::currentLanguage(lang_state) == orig);
}

RTX_TEST(pipeline_card_track_matches_engine_plan_topology) {
    rtx::TranscodeProfile profile{};
    profile.lut = "grade.cube";  // LUT enabled so the plan carries all six stages
    profile.peak_nits = 1000;
    profile.vsr_enabled = true;
    profile.fps_mode = "60-nvofa";
    for (const char* order : {"vsr-first", "fg-first"}) {
        profile.pipeline_order = order;
        const auto track = rtx::gui::pipelineTrackStages(profile);
        const auto plan =
            rtx::evaluatePipelinePlan(rtx::profileToHwOptions(profile), 1280, 720, 3840, 2160);
        const auto& stages = std::get<0>(plan);
        const std::size_t count = std::get<1>(plan);
        RTX_CHECK_EQ(count, track.size());
        for (std::size_t i = 0; i < count; ++i) {
            RTX_CHECK(track[i] == stages[i]);
        }
        std::string expected = "[Pipeline] Topology:";
        for (std::size_t i = 0; i < count; ++i) {
            expected += (i == 0) ? " " : " > ";
            expected += rtx::pipelineStageName(stages[i]);
        }
        RTX_CHECK_EQ(rtx::formatPipelineTopology(plan), expected);
    }
    // The requested order lives in the profile, not in the source geometry.
    profile.pipeline_order = "fg-first";
    RTX_CHECK(rtx::gui::pipelineTrackStages(profile)[1] == rtx::PipelineStage::Fruc);
}

RTX_TEST(effective_pipeline_plan_matches_executed_order) {
    rtx::TranscodeProfile profile{};
    profile.lut = "grade.cube";  // LUT enabled so the plan carries every stage
    profile.peak_nits = 1000;
    profile.vsr_enabled = true;
    profile.fps_mode = "60-nvofa";  // NVOFA: both AI branches are real
    const int src_w = 1280, src_h = 720, dst_w = 3840, dst_h = 2160;

    // VSR-first: the remaster (VSR, TrueHDR, LUT/pack) runs before interpolation.
    profile.pipeline_order = "vsr-first";
    {
        const auto plan = rtx::effectivePipelinePlan(rtx::profileToHwOptions(profile), false,
                                                    src_w, src_h, dst_w, dst_h);
        RTX_CHECK_EQ(std::get<3>(plan), true);
        RTX_CHECK_EQ(rtx::formatPipelineTopology(plan),
                     std::string("[Pipeline] Topology: decode > vsr > truehdr > lut3d > fruc > encode"));
    }
    // FG-first: interpolation runs first, then the remaster.
    profile.pipeline_order = "fg-first";
    {
        const auto plan = rtx::effectivePipelinePlan(rtx::profileToHwOptions(profile), false,
                                                    src_w, src_h, dst_w, dst_h);
        RTX_CHECK_EQ(std::get<3>(plan), false);
        RTX_CHECK_EQ(rtx::formatPipelineTopology(plan),
                     std::string("[Pipeline] Topology: decode > fruc > vsr > truehdr > lut3d > encode"));
    }
    // RIFE always interpolates source-resolution NV12 before the remaster, even when the
    // profile asks for VSR-first: the effective plan says FG-first (the request is only logged).
    profile.pipeline_order = "vsr-first";
    profile.fps_mode = "60-rife";
    {
        const auto plan = rtx::effectivePipelinePlan(rtx::profileToHwOptions(profile), true,
                                                    src_w, src_h, dst_w, dst_h);
        RTX_CHECK_EQ(std::get<3>(plan), false);
        RTX_CHECK_EQ(rtx::formatPipelineTopology(plan),
                     std::string("[Pipeline] Topology: decode > fruc > vsr > truehdr > lut3d > encode"));
    }
    // The card track still shows the request: PP-3 owns changing the UI.
    RTX_CHECK(rtx::gui::pipelineTrackStages(profile)[1] == rtx::PipelineStage::Vsr);
}

RTX_TEST(effective_pipeline_plan_table_covers_all_routing_combinations) {
    // 2^6 combinations: requested order x FRUC x VSR x TrueHDR x LUT x RIFE.
    for (int mask = 0; mask < 64; ++mask) {
        rtx::HwTranscodeOptions opts{};
        opts.vsr_before_fg = (mask & 1) != 0;
        opts.fruc_enabled = (mask & 2) != 0;
        opts.vsr_enabled = (mask & 4) != 0;
        opts.peak_nits = (mask & 8) != 0 ? 1000 : 0;
        opts.lut_path = (mask & 16) != 0 ? std::filesystem::path("grade.cube") : std::filesystem::path{};
        const bool rife = (mask & 32) != 0;
        const auto plan = rtx::effectivePipelinePlan(opts, rife, 1280, 720, 3840, 2160);
        const bool expected_vsr_first = opts.vsr_before_fg && !rife;

        // The plan's routing flag is exactly the branch the engine takes.
        RTX_CHECK_EQ(std::get<3>(plan), expected_vsr_first);

        const auto& stages = std::get<0>(plan);
        const std::size_t count = std::get<1>(plan);
        RTX_CHECK(count >= 2);
        RTX_CHECK(stages[0] == rtx::PipelineStage::Decode);
        RTX_CHECK(stages[count - 1] == rtx::PipelineStage::Encode);
        std::size_t vsr = count, fruc = count, truehdr = count, lut = count;
        for (std::size_t i = 0; i < count; ++i) {
            switch (stages[i]) {
                case rtx::PipelineStage::Vsr: vsr = i; break;
                case rtx::PipelineStage::Fruc: fruc = i; break;
                case rtx::PipelineStage::TrueHdr: truehdr = i; break;
                case rtx::PipelineStage::Lut3D: lut = i; break;
                default: break;
            }
        }
        // AI order in the plan equals the executed branch whenever both are present.
        if (vsr < count && fruc < count) RTX_CHECK_EQ(vsr < fruc, expected_vsr_first);
        // Colour stages sit at the remaster call point: after VSR, and on the
        // interpolation side the branch actually runs on.
        for (const std::size_t color : {truehdr, lut}) {
            if (color >= count) continue;
            if (vsr < count) RTX_CHECK(color > vsr);
            if (fruc < count) RTX_CHECK_EQ(color < fruc, expected_vsr_first);
        }
        // A RIFE request produces the same plan as an explicit FG-first request.
        if (rife) {
            rtx::HwTranscodeOptions fg = opts;
            fg.vsr_before_fg = false;
            RTX_CHECK_EQ(rtx::formatPipelineTopology(plan),
                         rtx::formatPipelineTopology(
                             rtx::effectivePipelinePlan(fg, false, 1280, 720, 3840, 2160)));
        }
    }
}

RTX_TEST(pipeline_plan_append_is_bounded) {
    // PP-2: the fixed six-stage array refuses a seventh stage instead of writing past it.
    std::array<rtx::PipelineStage, rtx::kPipelinePlanCapacity> stages{};
    stages.fill(rtx::PipelineStage::Encode);
    uint8_t count = 0;
    for (std::size_t i = 0; i < rtx::kPipelinePlanCapacity; ++i) {
        RTX_CHECK(rtx::appendPipelineStage(stages, count, static_cast<rtx::PipelineStage>(i)));
    }
    RTX_CHECK_EQ(count, rtx::kPipelinePlanCapacity);
    RTX_CHECK(!rtx::appendPipelineStage(stages, count, rtx::PipelineStage::Encode));
    RTX_CHECK_EQ(count, rtx::kPipelinePlanCapacity);
}

RTX_TEST(pipeline_order_structural_reason_rejects_bad_tracks) {
    using rtx::PipelineStage;
    const std::array<PipelineStage, 6> valid{
        PipelineStage::Decode, PipelineStage::Vsr, PipelineStage::Fruc,
        PipelineStage::TrueHdr, PipelineStage::Lut3D, PipelineStage::Encode};
    RTX_CHECK(rtx::pipelineOrderStructuralReason(valid).empty());

    auto bad = valid;
    bad[0] = PipelineStage::Vsr;
    RTX_CHECK_EQ(rtx::pipelineOrderStructuralReason(bad), rtx::kPipelineRejectEndpoints);
    bad = valid;
    bad[5] = PipelineStage::Lut3D;
    RTX_CHECK_EQ(rtx::pipelineOrderStructuralReason(bad), rtx::kPipelineRejectEndpoints);
    bad = valid;
    bad[1] = PipelineStage::Fruc;
    bad[2] = PipelineStage::Fruc;
    RTX_CHECK_EQ(rtx::pipelineOrderStructuralReason(bad), rtx::kPipelineRejectUnknownStage);
    bad = valid;
    bad[3] = static_cast<PipelineStage>(99);
    RTX_CHECK_EQ(rtx::pipelineOrderStructuralReason(bad), rtx::kPipelineRejectUnknownStage);

    const std::array<PipelineStage, 5> short_track{
        PipelineStage::Decode, PipelineStage::Vsr, PipelineStage::Fruc,
        PipelineStage::TrueHdr, PipelineStage::Encode};
    RTX_CHECK_EQ(rtx::pipelineOrderStructuralReason(short_track), rtx::kPipelineRejectEndpoints);
    RTX_CHECK_EQ(rtx::pipelineOrderStructuralReason({}), rtx::kPipelineRejectEndpoints);
}

RTX_TEST(pipeline_profile_gate_rejects_unknown_order_token) {
    rtx::TranscodeProfile profile{};
    profile.pipeline_order = "truehdr-first";
    RTX_CHECK(!rtx::gui::validateProfilePipeline(profile).empty());
    RTX_CHECK_EQ(rtx::gui::pipelineRejectStrId(rtx::gui::validateProfilePipeline(profile)),
                 rtx::StrId::PipelineRejectUnknownStage);
    profile.pipeline_order = "fg-first";
    RTX_CHECK(rtx::gui::validateProfilePipeline(profile).empty());
}

RTX_TEST(pipeline_card_rejects_truehdr_before_ai_with_reason) {
    rtx::TranscodeProfile profile{};
    const std::string original = profile.pipeline_order;
    auto candidate = rtx::gui::pipelineTrackStages(profile);
    std::swap(candidate[1], candidate[3]);  // TrueHDR card dragged in front of the AI stages
    const auto [applied, reason] = rtx::gui::applyPipelineCardDrop(profile, candidate);
    RTX_CHECK(!applied);
    RTX_CHECK_EQ(reason, rtx::kPipelineRejectColorAfterAi);
    RTX_CHECK_EQ(profile.pipeline_order, original);
    RTX_CHECK_EQ(rtx::gui::pipelineRejectStrId(reason), rtx::StrId::PipelineRejectColorAfterAi);
}

RTX_TEST(pipeline_card_drop_applies_only_after_validation) {
    rtx::TranscodeProfile profile{};
    auto candidate = rtx::gui::pipelineTrackStages(profile);
    std::swap(candidate[1], candidate[2]);
    const auto [applied, reason] = rtx::gui::applyPipelineCardDrop(profile, candidate);
    RTX_CHECK(applied);
    RTX_CHECK(reason.empty());
    RTX_CHECK_EQ(profile.pipeline_order, std::string("fg-first"));
    RTX_CHECK(rtx::gui::pipelineTrackStages(profile) == candidate);
    // Round trip back to VSR-first through the same validated path.
    std::swap(candidate[1], candidate[2]);
    const auto [back, back_reason] = rtx::gui::applyPipelineCardDrop(profile, candidate);
    RTX_CHECK(back);
    RTX_CHECK(back_reason.empty());
    RTX_CHECK_EQ(profile.pipeline_order, std::string("vsr-first"));
}

RTX_TEST(pipeline_card_drag_never_rebuilds_gpu_resources) {
    // The whole drag/drop path is `pipelineCardNodes` (labels) and
    // `applyPipelineCardDrop(profile, candidate)`: its interface reaches only the
    // TranscodeProfile, no GPU resource is constructible from it, so a drag cannot
    // rebuild the pipeline.  Asserted observables: the order field is the only
    // mutation, accepted drops are exactly the executable orders, rejected drops
    // leave the profile intact, and the rebuild counter does not move.
    rtx::gui::WorkstationApp app;
    app.profile.pipeline_order = "vsr-first";
    const std::uint64_t rebuilds = app.pipelineRebuilds;
    auto candidate = rtx::gui::pipelineTrackStages(app.profile);
    std::swap(candidate[1], candidate[2]);  // WM_LBUTTONDOWN + WM_MOUSEMOVE on the VSR/FG pair
    const auto cards = rtx::gui::pipelineCardNodes(app.language, candidate);
    RTX_CHECK(cards[0].kind == rtx::ui::UiNodeKind::PipelineCard);
    RTX_CHECK(!cards[0].draggable);
    RTX_CHECK(cards[1].draggable);
    RTX_CHECK(cards[2].draggable);
    RTX_CHECK(!cards[3].draggable);
    // WM_LBUTTONUP: the validated order is written; still no GPU rebuild.
    const auto [applied, reason] = rtx::gui::applyPipelineCardDrop(app.profile, candidate);
    RTX_CHECK(applied);
    RTX_CHECK(reason.empty());
    RTX_CHECK_EQ(app.pipelineRebuilds, rebuilds);
    RTX_CHECK_EQ(app.profile.pipeline_order, std::string("fg-first"));
    // A rejected drop (TrueHDR before the AI pair) changes nothing.
    auto illegal = candidate;
    std::swap(illegal[2], illegal[3]);
    const auto [rejected, reject_reason] = rtx::gui::applyPipelineCardDrop(app.profile, illegal);
    RTX_CHECK(!rejected);
    RTX_CHECK_EQ(reject_reason, rtx::kPipelineRejectColorAfterAi);
    RTX_CHECK_EQ(app.profile.pipeline_order, std::string("fg-first"));
    RTX_CHECK_EQ(app.pipelineRebuilds, rebuilds);
}

RTX_TEST(pipeline_card_schema_exports_shared_model) {
    const std::string schema = rtx::exportSchemaJson();
    const auto doc = rtx::json::parseJson(schema);
    RTX_REQUIRE(doc.has_value());
    RTX_REQUIRE((*doc).contains("pipeline"));
    const rtx::json::Json& pipeline = (*doc)["pipeline"];
    RTX_REQUIRE(pipeline.contains("cards"));
    RTX_REQUIRE(pipeline.contains("orders"));
    const std::vector<std::string> expected_stages{
        "decode", "vsr", "fruc", "truehdr", "lut3d", "encode"};
    std::vector<std::string> stages;
    for (const auto& card : pipeline["cards"]) {
        stages.push_back(card["stage"].get<std::string>());
    }
    RTX_CHECK_EQ(stages, expected_stages);
    RTX_CHECK_EQ(pipeline["cards"][1]["draggable"].get<bool>(), true);
    RTX_CHECK_EQ(pipeline["cards"][0]["draggable"].get<bool>(), false);
    RTX_CHECK_EQ(pipeline["orders"]["vsr-first"].get<std::vector<std::string>>(), expected_stages);
    RTX_CHECK_EQ(pipeline["orders"]["fg-first"].get<std::vector<std::string>>(),
                 (std::vector<std::string>{"decode", "fruc", "vsr", "truehdr", "lut3d", "encode"}));
}
