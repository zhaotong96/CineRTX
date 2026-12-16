# CineRTX 废弃、冗余与重复实现审计报告

独立静态审计，未构建、未运行程序。引用计数基于仓库内 `src/**`、`include/**`、`tests/**`、`cmake/**` 与 `CMakeLists.txt` 的交叉搜索；`third_party/**` 与 `cmake/cuda_headers/**` 作为外部依赖未纳入清理候选。`include/rtx/**` 与 `include/shim/**` 会安装为公开 API，相关条目标注 `[API复核]`，不可仅凭仓内零引用直接删除。置信度：高=代码/引用事实明确；中=删除前需确认公共契约或平台边界。

| 问题 | 文件 | 行号 |
|---|---|---|
| [高][死文件] `pq_to_srgb_cs.hlsl` 无引用且不在 CMake，已被 `preview_tone_map_cs.hlsl` 取代 → 删除 | `src/gui/shaders/pq_to_srgb_cs.hlsl`；`CMakeLists.txt` | 1；303-311 |
| [高][未引用] `evaluatePipelinePlan()`/`PipelinePlan` 无外部调用，仅定义与自引用 → 接线或删除 | `include/rtx/hw_transcode.h` | 165-198 |
| [中][API复核][未引用] `fastErr`、`formatI18nVFormat`、`parseInt`、`videoCodecFromName`、`Frame::hostSize/planeSpan`、`timestampGuardPrimed`、`currentLogLevel/logDebug` 零调用 → 弃用或删除 | `include/rtx/status.h`；`include/rtx/i18n.h`；`include/rtx/string_utils.h`；`include/rtx/types.h`；`include/rtx/timestamp_guard.h`；`include/rtx/logger.h` | 81-84；339-342；63-71；77-88,349-361；43-47；54,69-72 |
| [高][未引用] `extractParameterSets()` 无调用 → 删除 | `src/io/bitstream.cpp` | 426-449 |
| [高][未引用] `memoryAvioPosition()`、`memoryAvioSetSeekable()`、byte-span 重载 `makeMemoryAvioRead()` 无调用 → 删除 | `src/io/memory_avio.h`；`src/io/memory_avio.cpp` | 34,40,42；128,155-170 |
| [高][未引用] `syncControlStatesHwnd()` 仅转发且无调用 → 删除 | `src/gui/rtx_gui.cpp` | 722 |
| [高][未引用] `presentSlotToViewport()` 无调用，逻辑已被 `presentPlaybackFrame()`/`presentTranscodePreview()` 覆盖 → 删除 | `src/gui/workstation_canvas.cpp` | 1157-1178 |
| [高][未引用] `getWindowApp()`、`goldenPresetList()`、`PreviewViewport::hdrOutput()` 无调用 → 删除 | `src/gui/workstation_canvas.h`；`src/gui/preview_viewport.h` | 440-444,223；89 |
| [高][未引用] `kWorkspaceModeCount`、`kClrHdrGold`、`ChromeText::{PresetsTitle,QueueTitle,BinTitle,TimelineTitle}` 仅定义/switch，无消费者 → 删除 | `src/gui/workstation_canvas.h`；`src/gui/workstation_canvas.cpp` | 64,78；212,218,222,234 |
| [高][死UI] `IDC_LBL_VSR_OSD` 布局中永久隐藏，但仍创建、更新、写日志；`activeVsrTarget` 仅测试读取 → 删除隐藏 OSD 链或接入真实 VSR 状态 | `src/gui/rtx_gui.cpp`；`src/gui/workstation_canvas.h`；`src/gui/workstation_canvas.cpp` | 137,344-365；85-95,178,303；962 |
| [高][死参数] `hFontBold` 创建后作为 `font_bold` 传入但立即丢弃 → 删除粗体字体创建/参数 | `src/gui/rtx_gui.cpp`；`src/gui/workstation_canvas.cpp`；`src/gui/workstation_canvas.h` | 792,796；913-914；426 |
| [高][死参数] `paintOwnerDrawButton(..., hovered)` 唯一调用恒传 `false`，hover 分支不可达 → 删除参数/分支或接入真实 hover | `src/gui/workstation_canvas.cpp` | 315-316,337,344,910 |
| [高][重复状态] `WorkstationApp::playing` 与 `isPlaying` 同时维护同一播放状态 → 保留单一原子状态 | `src/gui/workstation_canvas.h`；`src/gui/workstation_canvas.cpp` | 391,397；240,1092-1093,1110-1116 |
| [高][重复初始化] `setWorkspace()` 直接赋值后又调用 `setActiveWorkspace()` 重复赋值；timeline 窗口类在 `wWinMain` 与控件创建中各注册一次 → 各保留一条路径 | `src/gui/rtx_gui.cpp`；`src/gui/workstation_canvas.cpp` | 284-285,1325；463-465,990 |
| [高][重复I/O] `applyProbedMedia()` 先 `demux->open()`，随后 `probeMediaFile()` 再次 open 同一文件 → 复用首个 `MediaInfo` | `src/gui/rtx_gui.cpp`；`src/gui/workstation_canvas.h` | 370-376；155-164 |
| [中][测试专用] `computeAspectFitDrawRect`、`createMappedUploadResource`、`hitTestRect`、`validateDagEdge` 仅测试调用；aspect-fit 还与 shader 逻辑重复 → 移入测试或接入生产 | `src/gui/preview_viewport.h`；`src/gui/d3d12_raii.h`；`src/gui/workstation_canvas.h`；`src/gui/shaders/preview_tone_map_cs.hlsl` | 39-51；201；571,588；129-142 |
| [高][未引用] `Fps23976Duration`、`Fps60000Duration` 类型别名无使用 → 删除 | `include/rtx/playback_session.h` | 271-272 |
| [中][测试专用/重复] `computeFractionalFramePhase()` 仅测试调用，生产漂移阈值内联重复 → 提取唯一分类器或删除测试专用副本 | `include/rtx/playback_session.h`；`src/core/playback_session_video.cpp`；`tests/test_gui_workstation.cpp` | 283-292；310-315；495-516 |
| [高][未引用] `encoderJobToJson()` 与 `formatEncoderJobSummary()` 仅互相调用，无外部消费者 → 成对删除 | `include/rtx/job_queue.h`；`src/core/job_queue.cpp` | 69-70；38-53 |
| [高][未引用] `EncoderJobQueue::start()`、`cancelCurrent()`、`enqueue()` 便捷别名无调用 → 删除别名，保留主 API | `include/rtx/job_queue.h` | 134-135,143-153 |
| [高][未接线] `retryJob()`、`setJobOutputMode()`、`addJobInputs()`、`removeJobInput()`、`moveJobInput()` 无生产/测试调用；MergeConcat 因默认 BatchSeparate 不可达 → 接线或删除 | `include/rtx/job_queue.h`；`src/core/job_queue.cpp` | 117-124；175,269,473-558 |
| [高][未引用] `setPreviewEnabled()` 无调用，`isPreviewEnabled()` 恒真 → 删除 setter 或将开关接入 UI | `include/rtx/job_queue.h` | 127-128 |
| [高][未引用] `NvidiaTranscodeSession::{audioStreamIndex,outputInfo,hdr,useCpuEncoder}` 无调用 → 删除 getter | `src/core/hw_transcode_internal.h` | 159,165,167,169 |
| [高][死字段] `PendingEncodeItem` 第五项 `pinned_slot` 写入后显式忽略，实际使用成员 `pinned_slot_` → 删除元组项 | `src/core/hw_transcode_internal.h`；`src/core/hw_transcode_stages.cpp` | 207-208；291-299 |
| [高][未引用] `RifeEngine` 的 `alignMod/reflectPadding/trtPeakAllocationBytes/variant/isBuiltinSynth/hasValidAlphaResponse` getter 无调用 → 删除 | `src/shim/ngx_bridge/rife_engine.h` | 83-89 |
| [高][未引用] `D3D12Interop::{diagnostics,fence_shared_handle,adapterRemovalDeclared,packStreamHighPriority}`、`NgxD3D12Bridge::diagnostics`、`NvofEngine::isLoaded`、`load_plugin_library()` 及 `queue_submitted_value_`/`pack_stream_priority_` 等只写状态无调用 → 删除 | `src/shim/ngx_bridge/d3d12_interop.h`；`src/shim/ngx_bridge/d3d12_interop.cpp`；`src/shim/ngx_bridge/ngx_d3d12_bridge.h`；`src/shim/ngx_bridge/ngx_d3d12_bridge.cpp`；`src/shim/ngx_bridge/nvof_engine.h` | 43,50,64,68,149；332-335,440,563,1163；51；305-306；193 |
| [高][未引用] `vramSetDxgiBudgetBytes()` 无调用 → 删除 | `include/rtx/vram_scheduler.h`；`src/core/vram_scheduler.cpp` | 38；57-61 |
| [高][未引用] `NgxRemasterBridge::{getRemasterStats,latestPreviewGeneration,hasInterpSlotApi}` 无调用 → 删除 wrapper/API | `include/rtx/ngx_remaster.h` | 52,80,90 |
| [高][未引用] bridge `nv_cuda::{ctxPushCurrent,ctxPopCurrent,getErrorName}` wrapper 无调用 → 删除 | `src/shim/ngx_bridge/nv_func_tables.cpp` | 121-122,134 |
| [高][未引用] `launchFusedRemaster()`、`launchInterpolateNv12()` 无调用；前者目标 kernel 不存在 → 删除 wrapper/加载项 | `src/shim/ngx_bridge/p010_pack_runtime.cpp` | 398-433,475-480 |
| [高][未引用] `trt_loader::isRuntimeLoaded()`、`isParserLoaded()` 无调用 → 删除 | `src/shim/ngx_bridge/trt_loader.cpp` | 76-77 |
| [高][未引用] `sys_dynload` 的 D2D/DWrite factory、`messageBoxA`、`setProcessDpiAwarenessContext` 无调用 → 删除或待 P-6 接线时再实现 | `include/rtx/sys_dynload.h` | 249-273,763-770,889-896 |
| [高][未接线] `ShotGroupSegmenter` 生产状态仅 reset；`evaluateShotTransition` 零调用，`evaluateShot`/`analyze_temporal_boundary` 仅测试 → 接入 NVOFA 或删除死状态/弃用未用实现 | `src/core/hw_transcode_internal.h`；`src/core/hw_transcode_stages.cpp`；`src/core/shot_segmenter.cpp` | 242；169；10-132 |
| [高][断链策略] `clock_state` 只写不读；`decodeAheadCapacity()` 仅测试，`create()` 实际硬编码 `min(4, opt_ahead)` → 接入策略或删除 | `src/core/playback_session_impl.h`；`src/core/playback_session_video.cpp`；`src/core/playback_session.cpp` | 88,133；313-315；51-62,108 |
| [高][忽略参数] RenderGraph 的 `audio_segments` 被编译、传递，但 `runRenderGraph` 显式丢弃 → 实现音频图消费或删除参数/编译调用 | `include/rtx/hw_transcode.h`；`src/core/hw_transcode_stages.cpp`；`src/gui/workstation_canvas.cpp` | 154-158；783-785,990-996；588,611 |
| [高][观测only] VRAM tier 仅记录日志，未改变 FRUC/VSR 行为；`VramUsedBytes` 遥测未填充 → 接入控制或删除伪调度 | `src/core/hw_transcode_stages.cpp`；`include/rtx/telemetry_bus.h`；`src/core/playback_session_video.cpp` | 582-585；27；299-317 |
| [高][死选项] `HwTranscodeOptions::verbose`、`PlaybackOptions::null_sink` 仅写入/解构，`cpu_preset` 仅赋值而 CPU 编码使用 `preset` → 实现语义或弃用 | `include/rtx/hw_transcode.h`；`src/cli/main.cpp`；`include/rtx/playback_session.h`；`src/core/playback_session.cpp`；`src/core/param_schema.cpp` | 46,80；503；223；96-97；358 |
| [高][写-only] Demuxer 音频时间投影状态只写不读；Muxer `warnings_`、audio stream/index/time-base 字段与 `hdr_` 只写或重置 → 删除死状态/计算 | `include/rtx/io.h`；`src/io/ffmpeg_io.cpp` | 110-114,146-150,157,165；557-561,1038-1042,1095-1099,1140,1435 |
| [高][死loader] `NvidiaShim::handle_` 无写入，`resolve/loadEmbedded` 仅声明；`NgxRemasterBridge::embedded_` 恒 false → 删除私有残留并简化 `loaded()` | `include/rtx/nvidia_shim.h`；`src/core/nvidia_shim.cpp`；`include/rtx/ngx_remaster.h`；`src/core/ngx_remaster.cpp` | 33,64,67,70；13-58；43,115；257,274 |
| [高][死loader] `dynLastError`、`resultName`、多个 `cudaCtx*`、`RtxBackend::{config,probed}`、decoder `flushed`、encoder `staging_bytes/driver_max_api_version` 等零调用或只写 → 删除 | `src/shim/loader/dyn_library.h`；`src/shim/loader/nv_func_tables.h`；`src/shim/loader/nv_func_tables.cpp`；`src/shim/loader/nv_cuda_context.h`；`src/shim/loader/nv_backend_shim.cpp`；`src/shim/loader/nv_decoder.cpp`；`src/shim/loader/nv_encoder.cpp` | 42；117,130,134,138,141,151,164,168,172,185,192；50-52,70,74,78,94,118；37,52,58-59；38,40,393；113,627；157,177,648,709 |
| [高][死分支] NVENC `frameIntervalP` 固定为 1，所有 B-frame/`zeroReorderDelay` 分支与 `kNvEncBFrameRefModeHierarchical` 不可达 → 简化为 IPP | `src/shim/loader/nv_encoder.cpp` | 117,272,338,367-369,392-399 |
| [高][死trace] `traceEnabled()` 恒 false，bridge `trace()` 为空实现；`RTX_SHIM_TRACE`/`RTX_BRIDGE_TRACE` 仅注释 → 实现统一环境开关或删除 trace 设施与调用点 | `src/shim/loader/nv_trace.h`；`src/shim/ngx_bridge/ngx_d3d12_bridge.cpp` | 19-31；68-69 |
| [高][未使用符号] `cuda_drv` 加载 `mem_alloc/mem_free/memcpy_htod/memcpy_dtoh_async/memcpy_dtod_async/memset_d32_async/stream_sync` 等指针但无调用 → 精简加载表 | `src/core/hw_transcode_internal.h`；`src/core/hw_transcode_stages.cpp` | 56-98；252-303 |
| [高][重复] JSON 转义存在 4 份实现 + 1 份转发，且 `hw_transcode.cpp` 双引号未转义 → 统一 UTF-8/ASCII 策略 | `include/rtx/string_utils.h`；`src/core/i18n.cpp`；`src/core/json_scanner.cpp`；`src/core/hw_transcode.cpp`；`src/cli/shim_probe.cpp` | 42-61；87-109；13-15；113-125；98-148 |
| [高][重复] UTF-8 ↔ UTF-16 转换至少 6 份，标志/边界处理不一致 → 统一到 `rtx::str` | `include/rtx/string_utils.h`；`src/gui/workstation_canvas.h`；`src/shim/loader/dyn_library_win32.cpp`；`src/core/ngx_remaster.cpp`；`src/cli/main.cpp`；`src/core/logger.cpp`；`src/core/i18n.cpp` | 81-95；115-130；21-49；33-46；699-712；36-64；47-85 |
| [高][重复] 整数解析 7 份，`stoi` 与 `from_chars` 语义不一，共享 `parseInt` 反而不使用 → 统一模板解析器 | `include/rtx/string_utils.h`；`src/cli/main.cpp`；`src/core/lut3d.cpp`；`src/core/nle_project.cpp`；`src/core/json_scanner.cpp`；`src/core/param_schema.cpp`；`src/core/rational.cpp` | 63-71；135-147；84-89；123-130；290-305；84-104；189-209 |
| [高][重复] `localizedMessage()` 两份完全相同 → 保留一份共享 helper | `src/cli/main.cpp`；`src/cli/shim_probe.cpp` | 87-92；151-156 |
| [高][重复] `pathToUtf8/utf8ToPath` 在 shim loader 与公共 header 各一份 → 统一公共实现 | `include/rtx/string_utils.h`；`src/shim/loader/nv_runtime.cpp` | 72-79；27-37 |
| [高][重复] `shimCodec(VideoCodec)` 两份完全相同 → 保留 internal 声明/定义 | `src/core/hw_transcode.cpp`；`src/core/playback_session.cpp`；`src/core/hw_transcode_internal.h` | 15-22；15-22；46 |
| [高][重复] `executableDirectory()` 三份，另有 RIFE/TRT 内联 GetModuleFileName 逻辑 → 提取单一 helper | `src/core/param_schema.cpp`；`src/core/ngx_remaster.cpp`；`src/shim/loader/nv_runtime.cpp`；`src/shim/ngx_bridge/rife_engine.cpp`；`src/shim/ngx_bridge/trt_loader.cpp` | 42-53；47-79；38-55；149-153；51-70 |
| [高][重复] `copyText()` 两份，shim 版保证 UTF-8 边界，bridge 版使用 `strncpy` → 合并到安全实现 | `src/shim/loader/nv_backend_shim.cpp`；`src/shim/ngx_bridge/bridge_exports.cpp` | 45-58；188-196 |
| [高][重复] `launchChecked()` 在 P010 与 RIFE runtime 两份完全相同 → 提取共享 launcher/error formatter | `src/shim/ngx_bridge/p010_pack_runtime.cpp`；`src/shim/ngx_bridge/rife_pack_runtime.cpp` | 111-120；115-124 |
| [高][重复] bridge 内 `nv_func_tables.cpp` 与 `d3d12_interop.cpp` 各加载一套 nvcuda；core 还有第三套 → 统一 bridge-owned CUDA 表 | `src/shim/ngx_bridge/nv_func_tables.cpp`；`src/shim/ngx_bridge/d3d12_interop.cpp`；`src/core/hw_transcode_internal.h` | 59-108；133-188；56-98 |
| [高][重复] probe 与 enumerate 各自填充 name/VRAM/compute/LUID/capabilities → 提取 `fillDeviceInfo()` | `src/shim/loader/nv_backend_shim.cpp` | 126-154,283-321 |
| [高][重复] preview ring 创建/填充在 `ensurePlaybackRing`、`ensurePreviewResources`、playback resize 三处重复 → 参数化 `ensureRing()` | `src/shim/ngx_bridge/bridge_exports.cpp` | 172-186,257-271,931-945 |
| [高][重复/ABI漂移] `rtx_nvof_warp_nv12` 在 `.ptx` 与 inline PTX 两份，参数顺序不同；`.ptx` 副本未绑定 → 保留唯一 kernel 并加 ABI 测试 | `src/shim/ngx_bridge/p010_pack.ptx`；`src/shim/ngx_bridge/p010_pack_runtime.cpp` | 3136-3150；122-140,460-469 |
| [中][重复] 动态库加载/符号解析分散在 `DynLibrary`、NGX loader、TRT loader、D3D12/CUDA loader → 按模块边界收敛 | `src/shim/loader/dyn_library_win32.cpp`；`src/core/ngx_remaster.cpp`；`src/shim/ngx_bridge/trt_loader.cpp`；`src/shim/ngx_bridge/d3d12_interop.cpp`；`src/shim/ngx_bridge/nv_func_tables.cpp` | 83-160；57-84；80-164；133-188；59-108 |
| [高][重复] `RtxResult` 名称 switch 三份；`CUresult` 错误名称/格式化三份 → 表驱动或共享 helper | `src/core/hw_transcode.cpp`；`src/shim/loader/nv_backend_shim.cpp`；`src/cli/shim_probe.cpp`；`src/shim/loader/nv_func_tables.cpp`；`src/shim/ngx_bridge/d3d12_interop.cpp`；`src/shim/ngx_bridge/nv_func_tables.cpp` | 48-66；229-261；158-190；118-141；190-194；136-143 |
| [中][重复] `VideoCodec` → shim/FFmpeg/CPU encoder 名称映射多份，别名集易漂 → 分层共享映射 | `include/rtx/types.h`；`src/core/hw_transcode.cpp`；`src/core/playback_session.cpp`；`src/io/ffmpeg_io.cpp`；`src/io/cpu_video_encoder.cpp`；`src/shim/loader/nv_decoder.cpp` | 60-88；15-29；15-22；285-311；57-62；47-57 |
| [高][重复] RIFE 四桶文件名在 C++ header、EnsureRifeEngine、CMake staging 三份 → 单一来源生成/共享 | `include/rtx/rife_bucket.h`；`cmake/EnsureRifeEngine.cmake`；`CMakeLists.txt` | 35-38；86-89；401,636 |
| [中][可合并] `formatI18n()` 重复 `formatI18nVFormat()` 主体；`strIdName()` 重复 `strIdNameView()` 边界逻辑 → 委托复用 | `include/rtx/i18n.h`；`src/core/i18n.cpp` | 339-347；148-154,174-177 |
| [高][死分支] `use_fg_first = true` 使 `vsr_before_fg` 仅被未调用的 planner 读取，用户 pipeline order 实际无效 → 接线或删除选项/planner | `src/core/hw_transcode_stages.cpp`；`include/rtx/hw_transcode.h`；`src/core/param_schema.cpp` | 186；52,177-198；323,364 |
| [高][废弃设计] `derivePreviewDimensions()` 与 960×540 硬编码仍用于转码预览，违背任意画幅/方形包络目标 → 删除反推几何并迁移元数据 | `src/gui/workstation_canvas.h`；`src/gui/workstation_canvas.cpp`；`src/shim/ngx_bridge/bridge_exports.cpp` | 460-474；1227-1233；262,506-507,646 |
| [高][死分支] CPU encoder 仅支持 AV1，但 `pix_fmt` H264 分支与 HEVC/x265/else 配置不可达 → 简化为 SVT-AV1 路径 | `src/io/cpu_video_encoder.cpp` | 57-62,143,153-166 |
| [高][冗余CLI] 空 `if (target_fps_set...)`、`jsonText()` 破坏性替换引号/反斜杠、`session/pipeline` 显式 reset 重复析构顺序 → 删除/替换 | `src/cli/main.cpp`；`src/cli/playback_cli.cpp` | 349-350；64-68,178-180 |
| [高][重复构建] Zig archiver 三个变量在顶层与 toolchain 重复定义 → toolchain 单一所有者 | `CMakeLists.txt`；`cmake/toolchain-zig.cmake` | 42-49；181-186 |
| [高][重复构建] PTX header 在 configure 与 custom command 各生成一次 → 保留一条生成路径 | `CMakeLists.txt` | 242-286 |
| [高][重复构建] NGX feature DLL 在 `CineRTX` POST_BUILD 与 `rtx_stage_ngx_plugin` 各复制一次 → staging target 单一所有者 | `CMakeLists.txt` | 648-691 |
| [高][陈旧构建] CMake RIFE 列表仍用 landscape/portrait，而 runtime 使用 ultra/wide/square/tall → 统一四桶文件名 | `CMakeLists.txt`；`cmake/EnsureRifeEngine.cmake`；`include/rtx/rife_bucket.h` | 401,636；86-89；35-38 |
| [高][未引用脚本] `VerifyStagedFiles.cmake` 只有自身用法注释，功能与 `VerifyNgxStaging.cmake` 重叠 → 删除或接入并去重 | `cmake/VerifyStagedFiles.cmake`；`cmake/VerifyNgxStaging.cmake` | 9；16-21 |
| [高][重复构建] FFmpeg 工具下载/校验/解压 `_rtx_provision_tool` 与共享 `rtx_provision_tool` 重复 → 复用共享实现 | `cmake/RtxFfmpegStatic.cmake`；`cmake/RtxProvision.cmake` | 42-124；18-136 |
| [高][平台死逻辑] Linux preset/CI 分支不可链接：无 POSIX `DynLibrary` 实现，且非 Windows bridge 未编译 `d3d12_interop.cpp` 却引用 `D3D12Interop` → 声明 Windows-only 或补齐实现 | `CMakeLists.txt`；`src/shim/loader/dyn_library_win32.cpp`；`src/shim/ngx_bridge/bridge_exports.cpp` | 207,424-442；12,166；36,351 |
| [高][审计缺口] `AuditSloc`/`AuditTypes` 只扫 `.h/.hpp/.cpp`，不扫 `.cu/.ptx/.hlsl` → 补齐范围或收窄“全仓”表述 | `cmake/AuditSloc.cmake`；`cmake/AuditTypes.cmake` | 19-40；34-39 |
| [高][死kernel] `rtx_nvof_warp_p010` 与 `rtx_p010_guided_interp` 已嵌入 PTX/.cu，但无绑定或启动 → 删除或接线 | `src/shim/ngx_bridge/p010_pack.ptx`；`src/shim/ngx_bridge/p010_pack.cu`；`src/shim/ngx_bridge/rife_pack.ptx`；`src/shim/ngx_bridge/rife_pack.cu` | 3352；599；794；318 |
| [高][死fallback] RIFE loader 探测的 fallback/separate-input kernel 不在 embedded PTX，MultiTensor3Input 路径无法预处理 → 删除不可达路径或补 kernel/测试 | `src/shim/ngx_bridge/rife_pack_runtime.cpp`；`src/shim/ngx_bridge/rife_pack.ptx`；`src/shim/ngx_bridge/rife_engine.cpp` | 92-103,180-207；15,374,648,688,728,794；317-324,625-632 |
| [高][未使用编译] `shot_segmenter.cpp` 仍编入 MIT NGX bridge，但 bridge 无引用 → 从 bridge target 移除 | `CMakeLists.txt`；`src/shim/ngx_bridge/rife_engine.cpp` | 441；5-7 |
| [中][API复核][冗余公开头] `include/shim/dynlink_nvEncodeAPI.h` 零 include，typedef 与 upstream 重复 → 改为 upstream alias 或弃用删除 | `include/shim/dynlink_nvEncodeAPI.h`；`third_party/nv-codec-headers/include/ffnvcodec/dynlink_loader.h`；`CMakeLists.txt` | 23-30；294-299；782-783 |
| [高][幽灵配置] `RTX_NVIDIA_DIR` 仅注释/错误文本，`RTX_HAVE_SYSTEM_CUDA_HEADER` 仅注释，无 CMake/getenv/编译接线 → 删除陈旧契约或实现 | `src/shim/loader/nv_func_tables.h`；`src/shim/loader/nv_runtime.cpp` | 9,23-24；64-79 |
| [高][构建掩盖] 非 MSVC 全局及 core/shim target 使用 `-Wno-unused-function`，内部死函数不会告警 → 移除或改为逐文件白名单 | `CMakeLists.txt` | 105-106,190,220 |

## 补充说明

- `src/core/*.cpp` 全部仍在 `RTX_CORE_SOURCES` 中，未发现整份 core 源文件可直接删除；核心问题集中在函数、状态字段、策略接线与跨层重复。
- Win32 消息处理、动态加载 ABI 表、平台条件编译、外部安装 API 不应仅凭“仓内引用少”删除；表中已用 `[API复核]` 或描述中的边界条件标注。
- 优先处理高收益项：隐藏 OSD/重复播放状态、双次 demux、`use_fg_first=true`、JSON/UTF/整数解析重复、两套 bridge CUDA loader、PTX 双生成、RIFE legacy 文件名、不可达 B-frame/CPU encoder 分支与缺失 kernel fallback。
