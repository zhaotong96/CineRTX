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

// D15: the progress callback's per-file frame counts reach the JobProgress event.
RTX_TEST(gui_job_queue_progress_event_carries_frame_counts) {
    std::mutex mtx;
    bool saw_progress = false;
    rtx::EncoderJob first_progress{};
    rtx::Logger logger = rtx::makeLogger();
    rtx::EncoderJobQueue queue(logger,
        [](const rtx::HwTranscodeOptions& opts) -> rtx::Result<rtx::HwTranscodeReport> {
            if (opts.progress) opts.progress(rtx::HwTranscodeProgress{10, 123, 456, 1000.0});
            rtx::HwTranscodeReport report{};
            report.frames_encoded = 123;
            return report;
        });
    (void)queue.addEventCallback([&](const rtx::JobQueueEvent& evt) {
        if (std::get<0>(evt) != rtx::JobQueueEventKind::JobProgress) return;
        std::lock_guard<std::mutex> lk(mtx);
        if (!saw_progress) {
            saw_progress = true;
            first_progress = std::get<2>(evt);
        }
    });
    rtx::TranscodeProfile profile{};
    profile.input = "progress.mp4";
    profile.codec = "av1";
    RTX_REQUIRE(queue.enqueueJob({std::filesystem::path("progress.mp4")}, profile).has_value());
    queue.startWorker();
    for (int i = 0; i < 600 && queue.isWorkerRunning(); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    queue.stopQueue(true);
    std::lock_guard<std::mutex> lk(mtx);
    RTX_REQUIRE(saw_progress);
    RTX_CHECK_EQ(std::get<14>(first_progress), 123u);
    RTX_CHECK_EQ(std::get<15>(first_progress), 456u);
}

// P19-C7: a multi-file job reports task-level frames/total, never per-file resets.
RTX_TEST(gui_job_queue_progress_counts_are_task_level) {
    std::mutex mtx;
    std::vector<std::tuple<uint64_t, uint64_t>> seen;
    rtx::Logger logger = rtx::makeLogger();
    rtx::EncoderJobQueue queue(logger,
        [](const rtx::HwTranscodeOptions& opts) -> rtx::Result<rtx::HwTranscodeReport> {
            const bool first = opts.input_path.string().find("task_a") != std::string::npos;
            const int64_t total = first ? 100 : 200;
            if (opts.progress) opts.progress(rtx::HwTranscodeProgress{total / 2, total / 2, total, 1000.0});
            rtx::HwTranscodeReport report{};
            report.frames_encoded = total;
            return report;
        });
    (void)queue.addEventCallback([&](const rtx::JobQueueEvent& evt) {
        if (std::get<0>(evt) != rtx::JobQueueEventKind::JobProgress) return;
        const rtx::EncoderJob& job = std::get<2>(evt);
        std::lock_guard<std::mutex> lk(mtx);
        seen.emplace_back(std::get<14>(job), std::get<15>(job));
    });
    rtx::TranscodeProfile profile{};
    profile.input = "task_a.mp4";
    profile.codec = "av1";
    RTX_REQUIRE(queue.enqueueJob({std::filesystem::path("task_a.mp4"),
                                  std::filesystem::path("task_b.mp4")}, profile).has_value());
    queue.startWorker();
    for (int i = 0; i < 600 && queue.isWorkerRunning(); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    queue.stopQueue(true);
    std::lock_guard<std::mutex> lk(mtx);
    RTX_REQUIRE_EQ(seen.size(), 4u);
    RTX_CHECK_EQ(std::get<0>(seen[0]), 50u);
    RTX_CHECK_EQ(std::get<1>(seen[0]), 100u);
    RTX_CHECK_EQ(std::get<0>(seen[1]), 100u);
    RTX_CHECK_EQ(std::get<1>(seen[1]), 100u);
    RTX_CHECK_EQ(std::get<0>(seen[2]), 200u);
    RTX_CHECK_EQ(std::get<1>(seen[2]), 300u);
    RTX_CHECK_EQ(std::get<0>(seen[3]), 300u);
    RTX_CHECK_EQ(std::get<1>(seen[3]), 300u);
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
