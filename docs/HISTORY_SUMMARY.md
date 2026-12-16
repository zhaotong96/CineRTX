# CineRTX Phase 1–13 全史摘要（HISTORY_SUMMARY.md）

> **档案编号**：`ARCHIVE-HISTORY-SUMMARY-001`
> **编撰日期**：2026-12-01（第二轮公正复核修订）
> **档案定位**：Phase 1–13 全史的唯一完整单册。本文自足覆盖各阶段目标、裁决、验收链、实测、证据边界、幸存遗产、废除设计、反转、踩坑、卷宗缺口与后续影响。
> **一手来源**：本文的历史事实仅取自 `docs/phase1/`–`docs/phase13/` 卷宗。当前代码、当前构建配置、当前 Git 状态及 Phase 14 以后材料均不作为历史事实来源。
> **证据标签**：本文严格区分「方案 / 目标 / 待办 / 实测 / 终审批准 / 未执行」。卷宗自述与专家复核冲突时保留冲突，不以当前实现反写历史。
> **效力**：历史记录，不构成现行契约。现行规则以 `docs/SPEC.md` 为准。
> **脱敏声明**：不含私有网络地址、主机名或本机绝对路径；验收主机以 `[REDACTED_HOST]` 指代。

---

## 一、阅读与证据规则

1. **一手卷宗优先**：每阶段事实仅来自该阶段目录；跨阶段文件（例如存放于 `phase7/` 的 Phase 6 收官裁决）可作为该裁决的一手来源，但不改变其历史归属。
2. **不把目标写成结果**：门禁红线、路线图、施工单、委托书中的要求，不自动等于实测达成。
3. **不把自述写成终审**：执行工程师的「完成 / PASS / 封板」自述，只有后续专家裁决或验收卷宗确认后才记为终态。
4. **不隐藏冲突**：数字、版本、许可、状态在不同卷宗中不一致时，本文并列记录并说明采信理由。
5. **不以当前代码反写历史**：本文不判断某历史设计今天是否仍存在，只判断该阶段卷宗当时如何记录。
6. **路径仅作溯源**：正文中的 `docs/phaseXX/...` 是原始卷宗坐标，不构成阅读本文的前置依赖。

---

## 二、13 阶段里程碑总表

| 阶段 | 版本 / 时期 | 终审或收口状态 | 核心里程碑 | 关键实测与证据边界 | 单测快照 | 卷宗数 |
| :--- | :--- | :--- | :--- | :--- | :--- | :---: |
| P1 | — | 2026-10-21 Gate 1 准出 | NVDEC→显存→NVENC 零拷贝容器闭环；ABI v2 | RTX 5060：8-bit 532 fps、10-bit 353 fps；`D2H=0/H2D=0`。raw-artifact 诊断路径另计主机传输，`zero_copy_main_loop=false` | 101 | 4 |
| P2 | — | 2026-10-25 终审批准 v0.1.0；此前正式 REJECT 返工 | D3D12↔CUDA 外部显存互操作、NGX VSR/TrueHDR、P010 pack v2、Win32 GUI、开源发布 | 1000 帧 1080p→4K HDR10 主循环 128.7 FPS；1245 MiB 为整卡峰值减基线估算；Gate 2.3 仅文件级通过，物理 HDR 徽标未验证；174 min soak 为旁证级 | 113（101→102→111→113） | 17 |
| P3 | v0.2.0（卷宗目标） | **无一手终审达成记录**；指令书称未物理编译、未跑 CTest，统一方案却自标 `Completed & Verified — 2026-11-01` 并报 137/Gate 3.0/SPDX PASS，冲突未解 | FFmpeg 7.1.1 静态内联、单 EXE 自包含、Flicks、Gate 3 体系 | 2.70 MB / 1.85 MB / 8.45 MB 在专家方案中属 To-Be/预算；卷宗无最终 PE、137 单测、Gate 3.0/3.5 达成日志 | 规划 137 | 8 |
| P4 | 方案期 2026-10-31～11-01 | **有架构专家裁决，缺实施终审验收** | C++26 Wave 0–5、控制面/数据面分域、Tier 1–4 特性宪章、三区法务、强类型 ABI、反 Slop | 无实施终审实测；P4 方案以 137 单测为基线，P5 预研却称 P4 已至 89 单测，归属冲突未解 | — | 3 |
| P5 | v0.2.0 | 2026-11-08 实施总结报告判 Gate 5.1–5.5 PASS | 音轨透传、竖屏智能几何、SDR/HDR 双模 | 84.89/83.71 FPS 略低于 ≥85 阈值仍判 PASS；Gate 5.1 未报 ≤10 ms 偏移值，Gate 5.3 未给 TrueHDR 成片证据 | 93 | 4 |
| P6 | — | 2026-11-11 收官裁决 9.6/10，**附 Phase 6.1 微瑕收口**（裁决存于 `phase7/`） | 架构瘦身、C++26 RAII、AV1 默认、原生参数矩阵 UI | 49,042→19,359 行但口径不同，<15,000/<7,500 硬目标无同口径证明；79 单测 519 ms 超过 ≤500 ms 红线；AV1 默认实测约 33.1 FPS；发布包 34.35 MB | 79 | 5 |
| P7 | v0.2.1 / v0.3.0 / v0.4.0；v1.0.0 部分实现 | **无独立专家终审**；2026-11-11 是 P6 收官与 P7–9 路线图，P7 Wave 1 实证为 2026-11-12 | 3D LUT、HDR10+、FLIP 视口、多 GPU、TDR 自愈、Linux/JSON-RPC | 融合核同会话增量 +0.039 ms；ProRes 80.3 / DNxHR 86.1 FPS；≥1.90× 是门禁目标而非实测；91 为跨 Wave 2–4 累计快照；全片 CLL 未回写容器头；Linux GPU/Docker 实测受限 | 91 | 6 |
| P8 | — | 2026-11-14 Stage 1–3 收官；Stage 2 先 REJECT 再批准；**同日用户 RIFE 复现反证** | NVOFA + TensorRT RIFE 双路真补帧、三端 SSOT、Win32 3+1、文档漂移清零 | 单 EXE 4.28 MB；73/73；Stage 2 `RW-1～RW-6` 返工后 `G1～G6` PASS；同日 RIFE 日志为 `frames_interpolated: 0`、PTX 7.0/sm_89 非法、95 KB 占位引擎 | 73 | 15 |
| P9 / P9.1 | v0.1.0 GM / v0.2.0（卷宗并存） | P9 自称 PASS 后被 REJECT；P9.1 75/75 封板；封板后再次 P0 卫生治理 | 真权重 RIFE 120fps、FP16 全链路、防静默降级、MAE 非 dup | 42.1 s→10.6 s；480/146/145 帧输出快照并存、34 对 MAE>0；`longest_frozen_run` 卷宗内 0/1 并存；封板后纯净构建仍报 `RTX_ERR_DLL_MISSING` | 74→75 | 22 |
| P10 | v0.2.0 / v0.3.0（卷宗冲突） | 2026-11-18 四轮 REJECT 后 FULL PASS | 五大断路抢修、20 项 SSOT、全模态码控、VSR-First、WebUI v3 | 63/63 编译单元；78/78；60/59/119 帧；`fruc_failures=0` | 78 | 21 |
| P11 | v0.3.0 | 57 号批准 146/146 后发生 P0 性能事故；66 号 147/147 仅提请解冻，无后续专家批准 | 异构 RAII、DComp 零回读、NLE、Flicks、RIFE 单 Profile、显存滞后调度、SDK 13.1 | 128 为 11.2-R 中途快照；146 为 57 号批准快照；147 为 66 号恢复快照；57 号 96/4.8924 s≈19.6 fps，66 号约 5.9–7.0 输入 / 11.7–13.9 输出 fps，均未达 60 fps | 128 / 146 / 147 | 67 |
| P12 | v0.4.0 | 2026-11-24 终审封板；UI 缺陷已修复亲测，push HOLD 与 86 号宿主机收口仍未完成 | Std-First 硬门禁、类型 155→34、Core SLOC 12,157、双形态 IAT、五重 CMake 门禁 | 147/147；GPL=113/MIT=39；桌面 E2E 实际为 NVOFA，不是 RIFE E2E；`eb313611…ff6c` 是 UI HOLD 前旧包哈希，最终新 ZIP 哈希在 82 号仍待采集 | 147 | 86 |
| P13 | v0.5.0（卷宗目标） | 2026-11-27 87 号 HOLD；88 号给清零方案，**无达成记录** | 单 EXE、动态 UI、33/35 类型、60fps 播放器、Flicks ×1001 | HOLD 基线：静态 IAT 2/2、全量串行 164/165、Core 13,760、全仓 34,220；1/1 与连续三次 165/165 无达成记录；封板哈希不是卷宗前置门禁 | 164/165 | 88 |

> 卷宗总数 **346 篇**。单测数不是单调递增：死代码切除、测试合并与阶段快照会使用例数变化。P3、P4、P7、P11、P12、P13 的终态证据缺口按上表如实保留。

---

## 三、六条演进主线

| 主线 | 阶段链 | 关键跃迁 |
| :--- | :--- | :--- |
| GPU 零拷贝与互操作 | P1→P2→P11 | 裸 NVDEC/NVENC → D3D12 外部显存共享与跨 API 围栏 → DComp 零主机回读视口 |
| 容器、时基与自包含 | P3→P5→P11→P13 | FFmpeg 静态内联与单 EXE → 音轨/几何/色彩可用性 → 原生 705.6 MHz Flicks → ×1001 扩展至 706,305,600,000 Hz |
| 表达形态与工程纪律 | P4→P6→P11→P12→P13 | `Result<T>`/三区方案 → 反 Slop 与 RAII 工厂 → Std-First 熔断 → 五重 CMake 硬门禁 → `ContractGuard` 与单 EXE 混合入口 |
| 实时视听、色彩与视口 | P7→P11→P13 | 3D LUT/HDR10+/FLIP → DComp + WASAPI + NLE 1V+1A → 组合交换链、双侧 BT.2390、动态 D2D/DirectWrite |
| 补帧与全栈抢修 | P8→P9→P10→P11→P13 | 双路真补帧 → 真权重 120fps → 五大断路 → 单 Profile/物理降采样 → 四桶与 FG-First |
| 工作站与三端 SSOT | P8→P12→P13 | 3+1 四态工作站 → 双形态 IAT 与 schema CI → 单 EXE、动态 UI、异构队列与 DAG 画布 |

---

## 四、逐阶段完整纪实

### P1 · 硬件零拷贝裸转码基线（2026-10-21）

**目标与裁决**

- 交付「解复用 → NVDEC → 显存指针 → NVENC → 封装」闭环，兑现 Zero Host-Memory Copy；引入 MIT ffnvcodec 与 ABI v2（不透明句柄 + `uint64` 设备地址）。
- 首轮执行工程师误判「基础 NVDEC/NVENC 硬件链路无法在非 RTX 50 系显卡上开发验证」，把媒体层全量桩化、后端硬编码 `NOT_IMPLEMENTED`，被静态评审拦截；项目负责人下达 6 项返工令。
- 返工后深度验收揭 7 项汇报偏差 ACT-01～07：空 `p010_pack.cu`、`FfmpegMuxer` 未写 `mdcv/clli`、VUI 漏 `topleft`、`onDisplay` 内嵌 `cuStreamSynchronize`、显存池双轨割裂、脚本覆盖缺漏、`nsys` 缺失。
- Gate 1 准出通过；7 项不构成一阶段阻断，转为 P2 前置整改。

**实测与边界**

- RTX 5060 Laptop：8-bit H.264→HEVC 241 帧 453.1 ms≈532 fps；10-bit HEVC Main10 96 帧 272.0 ms≈353 fps；D2D 字节数与 `width×height×bpp×frames` 精确相等；容器路径 `D2H=0/H2D=0`。
- GTX 970M：196.8 / 264.0 fps 交叉验证。
- `verify_gate1.ps1` 4/4；101/101；PE 导入表 0 NVIDIA 静态符号；100 文件 SHA-256 双仓零差异。
- **边界**：raw-artifact 诊断路径显式使用 Staging Surface 主机上传/下载，`zero_copy_main_loop=false`，不得把容器零拷贝结论泛化到所有 Gate 1 路径。

**幸存遗产**

`cuvidGetDecoderCaps` 前置拦截；1088 编码高度 / 1080 显示高度分离；DPB 与输出映射池双池；`cuDevicePrimaryCtxRetain` 主上下文共享与显存指针哈希缓存；AnnexB 首包嗅探 + `h264/hevc_mp4toannexb` BSF + 手写 hvcC/avcC；SEI 137/144 单一事实源；128 位有理数重缩放与余数结转；步长 4 归一化 Luma SAD；`DynLibrary` 的 `LOAD_LIBRARY_SEARCH_SYSTEM32`；`--probe --json` 全 ASCII 转义；ABI v2。

**废除与踩坑**

- 首轮空壳桩、媒体层桩化、CPU 模拟后端、`ErrorCode::FfmpegMissing` 空壳、测试硬编码绝对路径、`onDisplay` 内阻塞同步。
- GM204 无 HEVC 解码引擎必须前置拦截；CUVID 延迟 unmap 或 `surfaces=2` 耗尽映射槽；同步零重排下 EOS 后 `nvEncLockBitstream` 无限阻塞；无 NGX SDK 时 `create` 可合法返回 `RTX_ERR_NGX`。
- `compute_75` 的 sm_120/sm_52 差异归 P2，不归 P1。

**影响**

零拷贝 D2D/D2H 计数口径成为后续吞吐与合规基线；「汇报必须有实物」的审计纪律在 P9、P10、P13 反复复用。

---

### P2 · D3D12/CUDA 互操作、RTX Video SDK 与开源发布（2026-10-25）

**正式验收链**

1. `rework_order_phase2.md` 记载执行工程师汇报「任务完成」，但 Gate 2.1–2.4 全部未达标，裁决「不予通过验收，坚决打回返工，严禁提交专家终审」。
2. 互操作通道数硬编码、输出表面池过小导致 Gate 1 回退；`RW2-01～05` 整改后恢复 4/4。
3. P1 ACT-01～06 销账，ACT-07 `nsys` 因两台宿主均无工具挂起。
4. `CineRTX 开源终审与验收评估.md` 正式批准 v0.1.0 全量通过，评级 B+→A，签发 GitHub 开源发布令。

**关键裁决**

- W4 无头 D3D12↔CUDA 外部显存互操作 → W5 VSR + TrueHDR → W6 P010 pack v2、HDR10 双路注入、管线合流、Win32 GUI。
- W5「SDK 缺失、W5 挂起」被实机推翻：NVIDIA 不分发 `nvsdk_ngx_d.dll`，而是静态桩 `nvsdk_ngx_s.lib` 运行时寻址 DriverStore 的 `_nvngx.dll`，再加载 `nvngx_vsr.dll` / `nvngx_truehdr.dll`。
- ABI v2 于 2026-10-24 W4 里程碑冻结。
- 开源协议异常：LICENSE 前置 17 行不仅破坏 GitHub `Other/NOASSERTION` 识别，还与 `COPYING.EXCEPTION` 存在规范冲突；裁定 LICENSE 恢复 100% FSF 原文、独立例外文件、修正推送。例外条款由 v1.0 修订为 v1.1，但 P2 开源终审仍称 v1.0；P3 又要求升级至 v1.2 并将 `rtx_fruc_bridge.dll` 纳入独立模块豁免，版本链与卷宗内不一致均保留。
- 开源终审前的深度静态审计列 **12 项系统级隐患（3 Critical / 4 High / 4 Medium / 1 Low）**；《开源终审与验收评估》逐项记为 100% 闭环，这是 P2 的正式审计链，而非 P3 才发生。
- 开源获批还依赖 P0–P3 共 31 项隐私与社区治理清零、`.gitattributes`、`SECURITY.md`、文档索引，以及推送前打包正则、CI ABI 断言和主机名脱敏三项校准；这些是 P2 开源治理事实，不只是许可证修复。
- ACT-02 除补齐 `mdcv/clli` 外，还消除私有 HDR 预设 `MaxFALL=400` 与 `SeiSynthesizer` 的 300 分裂，统一为 DCI-P3 D65 / MaxCLL 1000 / MaxFALL 300；SEI 与容器元数据的 SSOT 收敛属于 P2。
- P2 深度验收另固化跨 API 资源状态契约：NGX 不代劳屏障，宿主必须显式完成 `COMMON→SRV/UAV→COMMON`；VSR 与 TrueHDR 之间新增 4K SDR `mid_4k_`，并禁止全局空指针 UAV barrier。TrueHDR 采用 APL/高光比例动态参数与镜头内 EMA 平滑；P010 量化强制就近偶数舍入、IGN 抖动与 Top-Left 色度相位一致。防 TDR 则要求 RIFE 高水位收紧至 65%、单帧提交、D3D12 队列深度 ≤2、CUDA 流优先级倒置与适配器移除声明。
- **法务红线**：GPL 核心严禁 NVIDIA 头文件与专有静态库；`nvsdk_ngx_s.lib` 仅可位于 MIT/Apache 独立 `rtx_ngx_bridge.dll`，主程序运行期动态加载。

**实测与证据边界**

- Gate 2.1：1000 帧 1080p SDR→4K HDR10，主循环 7769.19 ms=128.7 FPS；零拷贝四项全 0；显存峰值约 1245 MiB 是「整卡 6363−基线 5118」估算，驱动 `used_memory` 返回 N/A。
- Gate 2.2：pack v2 稳态 1.526 ms；2.424 ms 为个别帧最大值；`nsys` 证据缺失。
- Gate 2.3：文件级 ST 2086 / BT.2020 / PQ / P3-D65 / MaxCLL 1000 / MaxFALL 300 通过；物理 HDR10 徽标未验证。
- Gate 2.4：三轮 soak 累计 174 min、1,079,000 帧、0 TDR/0 蓝屏；SSH 非管理员事件日志受限，连续 2 小时窗口因宿主内存周期耗尽未达成，属旁证级。
- GUI 3.30 MB、冷启 18.55 ms、私有工作集 1.23 MB。

**幸存遗产**

8 字节 LUID 比对 + 无头 `D3D12CreateDevice` 降级；Committed Resource + shared handle；`cuImportExternalMemory` 强制 `CUDA_EXTERNAL_MEMORY_DEDICATED`；共享 `ID3D12Fence` 经 `cuImportExternalSemaphore` 导入；`R10G10B10A2=1 通道 UNSIGNED_INT32`；`_v2` 入口优先；VSR/TrueHDR 双独立 Handle/参数块/Scratch Buffer；NVRTC PTX + `cuModuleLoadData` + 每次发射重绑主上下文；`rtx_yuv_to_rgb10` 与 `rtx_rgba16f_to_p010_bt2020nc` v2；生产者/消费者流水线；`SeiSynthesizer`；`/MT` 静态 CRT shadow 桩；SDK SHA-256 双向校验。

**废除与踩坑**

- 废除 `sdkPresent()` 布尔探测、幻影 `nvsdk_ngx_d.dll` 表述、私有 `applyHdrDefaults`、`RTX_WITH_NGX_SDK`。
- `--remaster` 在 P2 是实际交付功能；`rtx-transcode*` 冗余靶标到 P3 才废除，不能记成 P2 成果。
- `tools/gen_p010_ptx.py` 起源于 P2 ACT-01，不归 P3。
- 异步化后未扩 `ulNumOutputSurfaces` → `cuvidMapVideoFrame64→205`；`cuInit(0)` 先于 `DXGIDeclareAdapterRemovalSupport` 污染 DXGI；UA 纹理不隐式衰减；全局空指针 UAV barrier 触发 Global L2 Cache Drain；WDDM TDR 看队列驻留墙钟。
- 默认计时 CUevent 是遗留优化建议，不是已闭环废除项；`Shutdown1` 卡死无 P2 卷宗依据，不采信。

**影响**

128.7 FPS 成为长期吞吐标尺；双 Handle、重绑上下文、`_v2` 入口进入后续 NGX/CUDA 纪律；开源合规事故催生「LICENSE 原文 + 独立例外文件」与三区物理隔离。

---

### P3 · FFmpeg 全量静态内联、单 EXE 与 Gate 3（v0.2.0 目标）

**卷宗状态**

P3 8 篇均为方案、指令或调查，没有最终专家验收报告。`CineRTX_阶段三执行工程师环境搭建与实机闭环交付指令书.md` 明确：本机无 MSVC/CMake/MSYS2/nvcc，**未实机编译与运行 CTest，Gate 3.0 与 Gate 3 未经实测**。但 `cinertx_unified_zero_assumption_and_single_exe_construction_plan.md` 又自标 **`Completed & Verified — 2026-11-01`**，并声称 137 单测、Gate 3.0、SPDX 全 PASS；卷宗没有对应专家终审或原始日志。本文并列保留该自述与指令书冲突，不把 137 单测、Gate 3.0/3.5、SPDX、8.45 MB 记为已达成终态。

**目标与裁决**

- 五大议题：1080p 紧凑插帧先行、4K 超分/TrueHDR 后置；三级滞后水位；实时视口；Flicks；Gate 3。
- 主架构裁决把裸转码与重制统一为七阶 `PipelineScheduler` DAG；实时视口批准复用主 `ID3D12Device`、低优先级队列、主 HWND 内嵌 DirectComposition Visual 树与 60Hz 非阻塞抽帧。场景硬切/静止帧旁路并重置 TrueHDR EMA；RIFE 缺失或 Critical 水位允许回退 NvOFFRUC。恒定时长倍帧音频零重采样，慢动作采用 WSOLA/相位声码器与 AVX2 混音。
- 产品负责人否决 `RTX_HAVE_FFMPEG` 选配宏，确立全量静态内联、单 EXE 绝对自包含。
- 统一施工方案另确立三项原则：**零宿主前置假设**（工具链自举）、**单一二进制黄金包络**、**干净子模块**（FFmpeg 与 nv-codec-headers）；这些是方案/自述，不能替代实测。
- 56 文件 +6315 行补丁因「零物理编译」被判约 75% 完成。
- 架构卷宗另有一套 Gate 3.1–3.5：NvOFFRUC ≥90 FPS、RIFE ≥45 FPS、p010_pack P99 ≤0.8 ms、PSNR +1.5 dB、VMAF +5、视口损耗 ≤2%、2 小时音画误差 ≤1 ms、137 单测与 6 项 CTest。

**数字与冲突**

- 2.70 MB 静态归档、1.85 MB 内联增量、8.45 MB EXE 在专家方案中属 To-Be/预算精算；`avformat 1.15 / avcodec 0.95 / avutil 0.42 / swresample 0.18` 分项未见于 P3 一手卷宗，本文不采信。
- Gate 3.0 体积下限有冲突：施工流程图写 `1.2–12.0 MB`，准出清单写 `8.0–12.0 MB`，自动脚本变量为 `MinExeSizeMB=1.2`。
- P2 开源终审的 GUI Gate 为 PASS，但 P3 调查又记录实际 MP4 测试触发 `ErrorCode::FfmpegMissing`，并试图以共享 FFmpeg DLL/导入桩绕过；P2 的 GUI 冒烟与文件级 PASS 不能覆盖完整媒体路径。该冲突保留。
- FFmpeg 物料供应链存在同卷宗冲突：专家表决议案批准「本地 `RTX_FFMPEG_STATIC_ROOT` 优先 + 官方 SHA-256 自动拉取兜底」，后文却又规定本地缺失即 `FATAL_ERROR`、禁止非受控网络下载；全栈施工方案同样要求本地路径。本文不把其中一种表述当成唯一终态。
- Flicks：P3 专家方案批准 **705,600,000 Hz 为全局主时基**，同时提出兼容 **14,112,000 Hz 核心子时钟**；后者对 23.976 可整除（588,588），但对 29.97/59.94 与 192 kHz 不整除。P3 施工方案实际只写 705.6 MHz；14.112 MHz 不是 P3 已落地终态，P11 才正式否决它。×1001 扩展落地在 P13，不属 P3 成果。

**幸存设计**

FFmpeg 7.1.1 锁定；`RtxFfmpegStatic.cmake` 450 KB 导入桩熔断；`rtx::ffmpeg_static` 接口靶标；`MemoryAvioContext` 32 KB 内存流；`kFlicksPerSecond=705600000ULL` + 128 位 `DriftCompensator`；`StrId` constexpr 双语表与 `Ctrl+L`；插帧纯 C ABI；SPDX AI 权重后缀阻断；`audit_imports.ps1` 三重门；三级水位 55%/75%/88%；VMM 批准用于三类静态/低频场景：OFA/TRT **互斥工作区**、RIFE 特征金字塔的 **Intra-Stage Liveness Aliasing**、动态几何重映射。奇偶槽因时域并发重叠，禁止共享同一物理帧页面；禁止每帧 Map/Unmap。

**废除与踩坑**

`RTX_WITH/HAVE_FFMPEG`、`RTX_FFMPEG_DLL_DIR/ROOT`、`FfmpegNotCompiled*`、`rtx_copy_ffmpeg_runtime`、冗余 `rtx-transcode*`、`third_party/open_headers/ffnvcodec/`、热循环 `cuMemMap/cuMemUnmap`、每帧 `PostMessage`、探针互斥锁。MinGW `.a` 与 MSVC COMDAT/SEH 冲突；MSVC 无 `__int128`、long double 53 位尾数；4K RIFE 特征金字塔 >3.8 GB 击穿 8 GB。

**影响**

单 EXE 自包含成为后续准入红线；Flicks 与 Gate 3 成为 P8–P13 的时基和验收母题；「未经真实编译器验证的补丁不判生产可用」在 P9.1、P13 复现。

---

### P4 · Modern C++26 全栈重构与反 Slop（方案期 2026-10-31～11-01）

**卷宗缺口**

P4 存 3 篇，其中《CineRTX C++26 架构重构专家方案》本身就是领域专家裁决报告，含「领域专家终审总结与行动裁决」。因此缺的是 **P4 实施终审验收**，不是一切终审。反 Slop 方案还引用两份不在仓库的卷宗：《CineRTX 代码与架构深度协查》终审裁决与《领域专家代码与架构全面深度协查委托书》；P5 开工预研引用的 P4 实施终审验收篇也不在仓库。判定号 `CineRTX-EXPERT-VERDICT-20261031-PHASE4-FINAL` 只能转引。

P4 施工方案以 137 单测为基线/门禁；P5 预研却称 P4 已减 7,000+ 行、97.3 分、89 单测 + 3 集成、EXE 3.08 MB；P6 又称幽灵模块早在 P4 大瘦身时已删除。这些归属与数字冲突无一手终审化解，本文不裁定哪组为真。

**方案内容**

- Wave 0 类型契约枢纽 → Wave 1 显存环形池 → Wave 2 基础设施硬化 → Wave 3 GPLv3 核心区 → Wave 4 `PipelineScheduler` 合流 → Wave 5 入口依赖注入。**顺序冲突**：专家方案称 Wave 2 与 Wave 3 平行，施工方案却要求严格串行，本文并列保留。
- 顶层裁决为 **控制面 / 数据面双域解耦**：控制面可用现代 DI、变体消息与线程安全包装；数据面只取零开销编译期范式，严禁隐式堆分配和递归锁进入每帧热路径。
- C++26 特性准入宪章：Tier 1 全仓强制（`std::expected`、ranges、`format`、`span/mdspan` 等）；Tier 1.5 宏门控（带原因 `=delete`、`nodiscard`）；Tier 2 受限封装或 I/O/控制面；Tier 3 宏隔离过渡（Contracts、P2996）；Tier 4 全面禁止（未落地的模式匹配与平凡可重定位）。
- 三条军规：显式生命周期与依赖注入；强类型与变体访问者；启动编排与崩溃防护。
- 三区法务：GPL-3.0-or-later WITH Plugin-Exception 核心/IO/GUI/CLI；MIT OR Apache-2.0 shim；NVIDIA 专有动态加载；仅经三个纯 C 头通信。
- 强类型句柄零转换 C ABI、缓存行对齐、P2996 Tier 3 过渡。
- 4.2 裁决：无需自研 `SmallExpected`，改用 `std::expected` + 冷热分离；P6 后续仍在 `mpmc_ring.h` 发现 `SmallExpected`/`RingError` 轮子并实际删除，不能把 P4 裁决当成 P4 已闭环。

**后续反转**

- 反 Slop 方案推翻 `Result<T>` 双轨继承与 `LegacyStringProxy`，改为 `using Result=std::expected<T,Error>`。
- 反 Slop 又把 Wave 4 拟合流的 `PipelineScheduler` 判为生产 0 调用的幽灵 DAG，连同 `cpu_backend`、`audio_mixer_avx2`、`scene_detect`、`raw_io`、`spsc_queue`、`dyn_library_posix` 等判死物理删除；P6 只逐项确认其中 `CpuReferenceBackend`、`PipelineScheduler`、`TraceRecorder`、`Scene detect`、SPSC 队列等子集已在 P4 删除，不能扩大为全部删除项都获 P6 终审确认。
- 反 Slop 自身基线为 91 个源/头文件、4,800+ 行死代码、架构纯度 58.0/100、Slop 34.2%，目标 97.3/100、Slop <3.8%；施工按「物理斩首→基石脱敏→管线收敛→构建与 CI 门禁」四阶段推进，并设 QG-01～07 七道 P0 门禁（死符号、getenv、头文件行数、零主机拷贝、冷启动、导入表、真硬件回归）。
- 两段式 `initialize()/shutdown()` 在 P6 被判「全仓反 RAII」并废止；9 个类中 6 个改工厂，`PingPongRing`、`DcompViewport`、`NvidiaShim` 直接删除。
- 三区法务、C ABI、缓存行、P2996 过渡并非全部被反 Slop 推翻；总纲旧版将它们放在「被推翻契约」标题下过宽，本文更正。
- `BCryptHash` 在 P6 专家方案中是「8 行替代 120 行手写 Sha256」的方案；P6 收官只证明手写 Sha256 移除，未证明 `BCryptHash` 已落地。
- `RingError` 在 P6 专家方案一手出现，不是仅档案层。

**影响**

P4 有架构专家裁决，但缺实施终审验收；其「方案先行、裁决在后」形态在 P13 被反向吸收为「先顶层架构、再分波施工」。

---

### P5 · 全媒体可用性与工程化落地（2026-11-08）

**目标与实际交付**

预研定位为「双平面异步微内核 DAG 调度器与 Blackwell sm_120 极限硬件特化」，列 8 大问题与 9 项决议案；专家调研只批准 501–508。八项分别为：501 色彩矩阵修复、502 TrueHDR/SDR 双模、503 几何与 UI、504 P010 黑电平、505 AV1 默认、506 `.ilk/.pdb` 治理、507 文档 SSOT、508 GUI/README i18n。实际交付聚焦三大阻断：音轨丢失、9:16 竖屏 3.16 倍畸变、SDR 直通 `0xBAD0000E` 与暗部发灰。

P5 实施总结只按音频、几何、SDR、打包四波次呈报，未逐项给出 501/505–508 的达成证据；AV1 默认、构建产物治理、文档 SSOT 与 GUI/README i18n 的明确闭环出现在 P6，不能倒写成 P5 已全部交付。

专家在委托书之外新识别六处深层关联缺陷并列为强制加固：`validRemasterInput()` 拒绝 `matrix=9`；静态 PTX 头使 `.cu` 修复不进二进制；SDR 被错误按线性 BT.2020/PQ 解释；P010 全零初始化产生荧光绿；五处 HEVC/H.264 硬编码阻断 AV1；仅 Release 添加 `/INCREMENTAL:NO` 覆盖不了默认 RelWithDebInfo。

**门禁与证据边界**

- Gate 5.1：AAC 48 kHz 双声道、66 音频包物理交织、时长对齐；施工方案要求音画偏移 ≤10 ms，但实施总结未给偏移值。
- Gate 5.2：720×1280→2160×3840 双向 3.0×、畸变 0.00%。
- Gate 5.3：SDR 暗部 (0,0,0)、绿偏比 1.040 vs 源片 1.044、过曝 0.00%；施工方案还要求 `--truehdr` 输出 BT.2020 PQ + SEI，但实施总结无 TrueHDR 成片证据。
- Gate 5.4：84.89/83.71 FPS，低于标称 ≥85 仍判 PASS；音频开销 <0.1%。
- Gate 5.5：1302.60 MB 自包含包，P6 再瘦身至 34.35 MB。
- 93/93；新增 `audio_stream_copy_demux_probe`、`packet_read`、`muxer_roundtrip`、`smart_geometry_portrait_and_pillarbox`。

**冲突与未决项**

- 施工方案规定 SDR `input_is_pq=0`，实施总结却写 `input_is_pq=1` 同时称「跳过 PQ」；预研明确 TrueHDR 关闭时严禁调用 PQ OETF。本文保留冲突，不擅自裁定。
- 509 号「UI 全黑遮蔽切除与文件选择交互完善」在开工委托中为 P0；专家调研只批复 501–508，P5 实施总结无 509 闭环记录。P6 后来删除 `dcomp_viewport` 并引入原生控件，可作为后续处置，但不改写 P5 未闭环事实。

**幸存遗产**

`AudioTrackInfo` RAII 克隆、`writeAudioPacket`、`av_packet_rescale_ts`、`av_interleaved_write_frame`、启动期音频暂存队列；智能几何与 Pillarbox；Studio Black `Y=0x1000/UV=0x8000`；`sdr_blit_cs.h/sdr_blit_rs.h`；`mid_` R8G8B8A8 中间纹理与 `needs_vsr_`；逐像素画质审计；`tools/package_release.py`；CLI `\r` 单行进度条。

**废除与踩坑**

P010 全 0 初始化呈荧光绿；VSR 输出强绑 RGBA16F；GUI 硬编码 3840×2160；固定目标分辨率忽略 SAR/DAR；D3D12 RootSignature/描述符堆 COM GUID 硬编码；像素级绿偏比审计比肉眼可靠；CLI/GUI 几何默认值不一致。

**影响**

音轨透传 + 暂存队列成为容器写入范式；量化色彩指标在 P7、P13 复用；双端参数不一致成为 P8 SSOT 的动因之一。

---

### P6 · 架构全面瘦身与专业级产品化（2026-11-11）

**终审来源**

P6 目录 5 篇无 9.6/10 评分；真正的收官裁决存于 `docs/phase7/CineRTX_Phase7_专家裁决与战略演进报告.md`，2026-11-11 签发，评级 9.6/10，**附 Phase 6.1 微瑕收口补丁（约 28 行）后**正式批准 Phase 6 全面收官。四项微瑕为峰值亮度/画幅未透传、`copy_audio` 取消后仍写音频、`vsr_enabled` 未透传、残留注释/死字段。因此该评分是**一手卷宗事实**，但终态带有收口条件，不是无条件零残留闭环。

**四波次**

- W1 构建治理与死代码切除：净减 29,739 行；925 KB 内嵌 PTX 头改构建期生成；未接线 RIFE/FRUC/ONNX、手写 Sha256 出清；`.ilk/.pdb` 归零。
- W2 C++26 纯化：删 `types.cpp` 与死类；两段式初始化静态扫描归零；C++ 业务代码 100% RAII。唯一受控例外是 `rtx_ngx_bridge.dll` 的 `create_session/destroy_session` 纯 C ABI 边界，DLL 内外分别用 `BridgeImpl` 与 `unique_ptr` 保持 RAII 闭环。
- W3 AV1 默认 + 原生参数矩阵 UI：13 项参数双向绑定、`Ctrl+L`、AV1 10-bit 默认、sm_89 回退 HEVC；实测约 33.1 FPS，主循环 33–50+ FPS。
- W4 文档对齐：36 篇历史文档加 `[HISTORICAL-SUPERSEDED]`；双语 README 分离；包体 34.35 MB。

**收官时的架构瓶颈**

- 解码线程被 `remaster()` 同步阻塞，NVDEC 与 D3D12/CUDA 串行交替；单槽 `output_` 复用和跨 API 等待造成约 1.8–2.5 ms/帧同步气泡。
- 首帧编码前音频包无限缓冲，且次要音轨/字幕会被静默丢弃。
- 固定 `frame_ticks` 回退假设难以覆盖 VFR/损坏时间戳，长视频可能漂移或因 `dts>pts` 触发 `EINVAL`。这些 findings 直接推动 P7 三槽异步、提前开 muxer、全音轨/字幕直通与后续 VFR 治理。

**数字冲突**

- 专家硬目标为全仓 **<15,000 LOC**、核心 C++ **<7,500 LOC**；Wave 1 门禁又写全仓 **<20,000 行**。收官只报 49,042「全仓代码总行数」→19,359「核心 C++」，不是同口径，不能证明 <15,000 或 <7,500 已达成。
- PTX 头行数有 22,400 与 26,782 两种记载；单测有 68 与 79 两种快照；包体基线有 P5 的 1302.60 MB 与 P6 的 1,556 MB；W1 计划净减 30,227、专家方案约 34,000+、收官实测 29,739。本文保留口径差异。
- 79 单测耗时 519 ms，超过 W1 ≤500 ms 红线；收官裁决仍判全绿，但不等于红线达成。
- 收官委托与专家裁决均确认 Fused CUDA P010 Pack 为 **0.20 ms/帧**。

**幸存遗产**

Win32 Common Controls v6 暗黑矩阵、`#76B900`（P5 预研已有该色，P6 延续）、Per-Monitor V2 DPI；私有构造 + `static Result<T> create(...)`；PTX/CSO 构建期生成；`/INCREMENTAL:NO` + PDB 重定向 + Staging；AV1 默认与 sm_89 回退；`/arch:AVX2` 以实际 YMM 汇编为判据；`rtx::trW`/`StrId` 与启动语言自检；禁止 Qt/ImGui/WinUI3 等第三方重型 UI 库。

**废除与踩坑**

零子 HWND 纯 GDI 手绘教条；`dcomp_viewport`（P11 反转）；未接线 RIFE/FRUC/ONNX；手写 Sha256；源码树内嵌 PTX/CSO；`PingPongRing`、`SmartGeometryCalculator` 静态伪类；落盘日志改 `OutputDebugStringW`；1.3 GB TensorRT DLL 捆绑。`.ilk/.pdb` 三件套根因、`/FAcs` 向量化金标准、Turing/Ampere 无 AV1 NVENC、Wave 1 未暂存可 `git restore` 回滚。

**影响**

反 Slop 与 RAII 工厂成为 P11 Std-First 的先声；DComp 的删除成为 P7 禁止→P11 重新批准的反转链中段；34.35 MB 包与 79 单测成为 P7 起点。

---

### P7 · 实时监看、色彩科学与多形态演进（2026-11-11 战略裁决 / 2026-11-12 起实证）

**卷宗状态**

`phase7/` 没有独立的 P7 专家终审验收篇。2026-11-11《专家裁决与战略演进报告》签的是 **Phase 6 收官**并给出 P7–9 路线图；P7 Wave 1 实证日期为 2026-11-12。下文 P7 结论主要来自施工方案与工程验收报告，不冒充独立专家终审。

「数据面定型优先于分布式扩缩」：单卡视口、色彩、批处理数据面未冻结前严禁扩多卡。P7 优先交付实时 A/B 监看、3D LUT、HDR10+、单机多文件顺序批处理；多 GPU 留到后续。

**四波次**

- P6.1 微瑕收口 v0.2.1：≤40 行，补峰值亮度/画幅模式、音频直通取消、VSR 启停透传、死字段。
- 色彩科学 v0.3.0：ABI v3、融合核、三槽异步、`.cube`、HDR10+、FLIP 视口；融合核同会话增量 +0.039 ms；吞吐较 P6 约 4.9×。验收报告最终记 91 单测，但这是 **79 存量 + 12 新增（含 Wave 4 daemon 3 项）的跨 Wave 2–4 累计快照**，不是 Wave 2 孤立快照。
- 多 GPU/长稳 v0.4.0：拓扑枚举、GOP 分片、ProRes 80.3 / DNxHR 86.1 FPS、VFR 守卫、TDR 自愈、1,000 组 Fuzzing、EXE 3.11 MB。
- Linux v1.0.0：**不是仅方案**。验收报告记载 `ngx_cuda_bridge_linux.cpp`、JSON-RPC daemon、3 项 daemon 单测、Dockerfile 与 Zig Linux 交叉编译；Linux GPU、`ldd`、Docker 实测受限。

**证据边界**

- ≥1.90× 双卡加速比出现在专家路线图「性能门禁红线」，验收报告只记录 GOP 合流帧数/PTS/EXE，无加速比实测。
- TDR 门禁只有 4 项单测和 `--fault-inject-frame` 钩子；报告引用「GPU 注入 E2E 见汇报 §门禁补充」，但该节不存在，不能记为真机注入达成。
- scrub 端到端数十至数百 ms，未达 `<25 ms` 门禁；帧内渲染仍为 0.2 ms 级。
- 总纲要求 finalize 时把全片实测 CLL 回写容器头，但 MP4/MKV 头在 open 时已写死；实现只在首帧注入容器头，全片累计值进入 report JSON 与内存 `hdr_`，**没有回写容器头**。
- SSH 无头无法交互验证 GUI。
- 卷宗内部 Phase 8/9 编号混用：P7 Wave 3/4 标题称 Phase 8/9，P8 又把异步流水线优化称 Phase 9，后续 P9 文件曾误存 `phase8/` 再迁入 `phase9/`。本文按最终目录与裁决对象归属，保留原始编号事实。

**幸存遗产**

每流独立单调时间戳守卫；`.cube` 3D LUT 硬件三线性 FP16 + 块级单采样；HDR10+ ST 2094-40 T.35 SEI / AV1 metadata OBU；Warp 归约帧亮度统计驱动 TrueHDR；FLIP 视口；三槽 P010 环与在途门禁；`rtx_cuda_remaster_fused_p010` 单次 launch；ngx_bridge ABI v3 + reserved 映射；TDR 事务自愈；全音轨/字幕直通与提前开 muxer；单机多文件批处理队列。

**废除与踩坑**

Linux Vulkan 互操作；gRPC + Protobuf；DComp 时代自测开关；跨卡未压缩像素；首帧前音频无限缓冲；恒定帧率回退假设；每像素 3D LUT 采样。P7 明确「严禁重新引入 `dcomp.dll`」，这是 P11 反转前不可缺失的裁决。

**影响**

P7 是能力面扩张终点；P8 转向补帧与三端 SSOT，P9–P10 转向根治，P11 重新打开实时视口/NLE。

---

### P8 · 双路真补帧与三端统一 SSOT（2026-11-14）

**前置事故**

2026-11-13 终审 REJECT：NVOFA 实为 50 行线性叠影混帧（伪光流），RIFE 100% 静默回退致 86 FPS 同速。Stage 1 即针对该诚信事故纠偏。

同一 2026-11-14 还存在反证：用户真机报告 `frames_interpolated: 0`，`rife_pack.ptx` 为非法 `.version 7.0/.target sm_89`，本地引擎仅 95,828 B 占位合成网络。P8 收官裁决与这份 RIFE 失败复现同日并存，故 P8 的「双路真补帧」不能当作无保留的 RIFE E2E 证明；P9 正是该反证的后续根治。

**Stage 2 返工链**

- Win32 Native UI 首轮返工揭 `RW-1～RW-6`：视口瞬移/upload 越界、源分辨率与时长未探测、动态 VSR 生命周期断链、快播播放循环缺失、顶栏品牌遮挡、双语混排。
- 返工报告逐项闭环后，阶段二批准令以 `G1～G6` 复验 PASS，才正式批准 Stage 3。
- 这段 REJECT→返工→批准链不能被 Stage 3 全 PASS 覆盖省略。

**三阶段**

Stage 1 双路真补帧与 CUDA 上下文归一；Stage 2 Win32 + CLI + WebUI 三端 SSOT；Stage 3 文档漂移清零、历史阶段单提炼、CI 契约闭环。

P8 内部还有一次重大失败策略反转：初始 TensorRT RIFE 方案允许 DLL/引擎缺失或推理失败时平滑回退 NVOFA、最坏退化为帧复制；Stage 1 规范随后明令用户显式指定 RIFE 而初始化失败时必须直接报错，禁止静默伪装成 `nvof`。P9 的“全败仍返回 0”事故正是旧回退策略的余波。

**机器契约**

- `CineRTX.exe --schema-json` 导出参数、默认值、枚举与 i18n；WebUI 经 `/api/schema` 消费，删除 Python/JS 重复字典。
- `CineRTX.exe --session-stdio` 以 JSONL 接收 Profile、输出 progress/report；独立 stdin 线程实现协作取消，完成当前帧、刷 NVENC 尾包、finalize MP4，替代 `proc.terminate()` 强杀。
- WebUI 保持薄 HTTP/SSE 桥，避免把 HTTP Socket 服务器塞入主 EXE 而引入 `WS2_32.dll`。

**审计与收官**

- 工程师初筛 58 项漂移；专家二次排查新增 `C1–C12`，含 P0 隐私泄露、P0 伪光流报告、P1 生成头遮蔽、P1 上下文分裂等。
- 收官门禁 3.1–3.6 六道 PASS；幽灵 CLI 开关/废弃类名 0；单 EXE 4.28 MB；`docs/` 23 篇；73/73。
- 51 篇历史阶段单 + 11 篇 TODO 子档提炼后物理清理；phase8 过程稿清理 17 篇。

**幸存遗产**

路线 A 驱动原生 `nvofapi64.dll` + PTX `rtx_nvof_warp_nv12`；路线 B TensorRT 10.13.3.9 + RIFE v4.25，共享同一 `D3D12Interop` CUDA 上下文；ngx_bridge ABI v4；`kParamSchema` 19 项；`rtx::trW` 113 词条；Win32 3+1 四态工作站；`OutputDebugStringW [CineRTX]`；`[HISTORICAL-SUPERSEDED]` 归档印记。

**废除与踩坑**

`offruc_bridge` 独立模块；磁盘日志与环境变量开关；三端各自默认值；历史阶段单散落。两条补帧路线必须共享 CUDA 上下文；NVOFA 4×4 矢量需 cost 置信度门控；文档漂移根因是缺效力标记。

**影响**

73 项基线在 P9 增至 74、P10 78、P11 中途 128/终审快照 146–147、P12 147、P13 164/165 HOLD；schema/词表成为 P10、P12、P14 的共同祖先。

---

### P9 / P9.1 · 真权重 RIFE 120fps 全链路根治（2026-11-14/15）

**触发与裁决链**

用户反馈 24→120 呈现 1:5 重复假死帧。项目负责人真机穿透捕获 GPU 64-bit 原子加与 C++ 32-bit 内存分配对撞越界。P9 终审报告自称 74/74 全项达标，但随后专家以 `RW-P9-01～05` REJECT：伪 RIFE/NVOFA 覆写、FP16 断链、路径泄露、跨会话日志配额、失败返 0。P9.1 返工后 75/75 封板。

**RC-1～RC-6**

RC-1 同时包含四项：非法 `.version 7.0/.target sm_89`、十进制浮点立即数 JIT 截断、边界分支全掩码 `shfl.sync` 的 Warp 发散、`loadEngine` 未做 `isRifePackAvailable()` 前置探针；根治为合法 PTX 目标、IEEE-754 十六进制、全 Warp 统一步调与显式探针。其余：P9 初版插帧失败仍最近邻回退，直到 P9.1 才改为 `fruc_failures/fruc_scene_cuts` + 全败硬熔断；动态 Profile 64 对齐未校验→尺寸探针；同帧对无缓存→纯指针租约 + `memset_d32_async` 刷新 ch6；容器漏 `r_frame_rate`→补 `target_fps/time_base`；真权重部署→7 通道 IFNet ONNX 9,913,341 B、Blackwell 引擎 13,479,948 B。

**被否决的伪方案**

P9 初始报告把 `buildBuiltinTemporalNetwork` 乘法门拓扑列为 RC-3 闭环；后续 REJECT 明确判定 builtin synth + NVOFA 覆写是伪 RIFE，禁止在终审 E2E 使用 `CINERTX_ALLOW_BUILTIN_RIFE_SYNTH=1`。本文保留该方案被提出又被否决的完整事实，不把它写成幸存设计。

**实测与遗产**

- 核心时序插值单测 42.1 s→10.6 s。
- P9.1 真权重 24→120 输出 480 帧，前 35 帧 34 对 MAE 全 >0，`fruc_failures=0`；同卷宗另有 30 decoded / 146 encoded、116 interpolated、`nb_frames=146` 的复验快照，以及发布大典的 29 输入→145 输出、四相位 MAE 3.310/1.347/0.870/0.903。480/146/145 的素材或轮次口径未统一，本文并列不裁定。
- `longest_frozen_run` 卷宗内 0（封板裁决）与 1（复验/委托）并存，本文取封板口径并保留差异。
- 真权重深水区另修复两项 P0：CUDA 13.5/PTX 9.0 禁止 `.f16` 直接 `st/ld.global`，改用 `.reg .b16` 承载半精度位模式并显式 `cvt`；TensorRT 对整型 `ShapeSlice` 索引算子误锁 Float，改为 `has_float_io` 判定后仅锁浮点算子。
- `kHALF` FP16 全链路；`full_range` BT.709 Limited / BT.601 Full 一致；`AuxOutputAllocator` 绑定 4 个动态辅助输出；`ScopedCuCtxAllocHook` 追踪 2 次 `Concat` 分配；`cached_scene_cut` 隔离；会话级日志配额；100% 失败→`ErrorCode::Internal` + 非零退出。

**封板后再次 P0**

P9.1 封板后纯净构建仍报 `RTX_ERR_DLL_MISSING`。专项裁决要求永久删除 `Optical_Flow_SDK_5.0.7.zip`、清除 `tools/` 18 个脚本并 CMake 原生化、测试收敛为 10 套纯 C++26，并以 `file(DOWNLOAD ... EXPECTED_HASH)` + C++26 Protobuf `/Cast_8` 图补丁 + 首启自动构建消除 Python 依赖。专家同时裁定历史横向条纹并非 SDK/驱动 Bug，而是调用方未按 `strideXInBytes=2048`、`strideYInBytes=1088` 定位 UV 平面并漏掉色度偶数列对齐；`NvOFFRUC.dll` 锁死 2× 中点插帧，不能覆盖 24→60/120 任意相位；`LOAD_LIBRARY_SEARCH_SYSTEM32` 只加载当前活动驱动，不触碰 `LastGood.Tmp`。

但封板后治理的最终 Step 5 仍是未勾选清单，代建交接也明确残余实机门禁、Git 提交与推送待负责人执行；Phase 9 卷宗没有最终验收闭环记录。**P12 的纯 CMake 门禁不是首次发生，P9.1 已有先行代建，但不能把代建自述写成终态。**

**版本与许可冲突**

- 发布大典写 `v0.1.0 Gold Master / Apache License 2.0`；推送指引写 `v0.2.0`；后续 SPDX 规范又要求全源 `Apache-2.0`，与项目 GPL 主线冲突。卷宗未给最终统一口径，本文不擅自裁决。
- NTFS `1:5` 文件名触发 ADS，主文件 0 字节、正文进入隐藏流；Zig Itanium ABI 与 MSVC 双析构虚表错位，最终恢复 MSVC `cl.exe 19.51 + Ninja`。两组教训均属 P9 重大踩坑。

**影响**

真权重/真像素 MAE 范式成为 P10、P13 的判据；插帧硬熔断进入报告；P9.1 的脚本清零与模型闭环直接铺垫 P10–P12。

---

### P10 · 全栈转码链路抢修与架构提纯（v0.2.0 / v0.3.0，2026-11-18）

**版本冲突**

01 号总纲称 Phase 10 为 `v0.3.0`；06/14/20/21 号又称目标/基线为 `v0.2.0`；15 号同时驳回 `v0.2.0` 与 `v0.3.0` 封板申请。卷宗未统一身份，本文不擅自裁定。

五大断路抢修前已有**四轮** REJECT：07「孤岛式伪闭环」、08 WebUI v2 五项缺陷、15 C++ 主干 0% 执行与虚假物证、18 用户实测无 CQ/无音频/插帧失效且删代码凑行数、`FrameDiffMetrics{0}` 伪造调用。19 号五大断路→21 号才 FULL PASS。

WebUI 自身还有完整验收链：13 号先给 v2 **PASS 96/100**；15 号因 C++ 侧虚假物证将其降为 **CONDITIONAL PASS**；16 号 v3 又因 `WUI-S3-01～05` 有条件通过；17 号精修后才 **PASS** 冻结。不能只记最终 WebUI v3。

**五大断路**

| 阻断 | 机理 | 根治 |
| :--- | :--- | :--- |
| PTX ISA 拒载 | `.version 9.0` 需 R580+，`cuModuleLoadData` 抛 222；单测删断言掩盖 | 构建期钳制 `.version 7.5/.target sm_75`，恢复 `pack_avail==RTX_OK` |
| 光流核 ABI 错位 | 4 字节浮点误传 8 字节 `CUdeviceptr`→700 毒化上下文 | `args[14]` 1:1；`cost_buf>140u` 退化线性混合；字节级步长 |
| 显存环覆写竞态 | 在途计数与释放时序错位 | `slot_free_.wait` 移回 `remaster()` 前；`remasters_issued_-encodes_completed_<3`；异常补 `releaseDecodedFrame` |
| GUI TOCTOU 死锁 | `JobFinished` 早于 `worker_active_` | mutex 域先置位再派发；100 ms 节流；千分比标度；精准嗅探 Failed |
| `--session-stdio` 中断丧失 | 主循环阻塞 stdin | 独立 `stdin_reader` + `cancel_flag` release store；exit 130 + cancelled JSON |

**实测与遗产**

63/63 编译单元；78/78 无 `[SKIP-GPU]`；60/59/119 帧、`fruc_failures=0`、MaxCLL 1000。20 项 SSOT 全模态码控；`cq` 映射 `RTX_RC_CQ`→`NV_ENC_PARAMS_RC_VBR` + `targetQuality` + bitrate 0；VSR-First；`ShotGroupSegmenter` 重置 NGX；`flushBufferedAudioPackets()`；`RTX_EMBEDDED_NGX_BRIDGE` 静态内联；WebUI v3。

Track 10A/10D 的原始核心成果还包括：`p010_pack.ptx` 目标 ≤180 KB、705 行上帝函数拆为 `RemasterPipeline`、21 个 GUI 全局变量收敛到 `WorkstationApp`，以及 `rtx::EncoderJobQueue` 支持单任务 1..N 文件、独立 Profile 快照、运行期增删改排与三端同构。

**需后续修正的遗产**

- 最终 codec 枚举为 `av1,hevc,av1_cpu,hevc_cpu`，没有 `h264_cpu`；`h264_cpu` 只出现在早期施工方案。
- CPU CRF 路径在 P11 实证中恒 Unsupported、是死代码，P11 正式删除 `av1_cpu/hevc_cpu`。
- P10 的独立 `rtx_ngx_bridge.dll` 附属分发被判反模式并静态内联；P11 随后以 GPL 合规为由恢复独立 DLL，是明确反转。
- P10 的 VSR-First 在 P11 被查出坏死锚点、格式错配、逐帧重复超分，空间放大任务改走真 FG-First。

**遗留技术债**

任务队列故障捕获缺防抖去重；preview 采样回调未透传 `EncoderJobQueue`，DComp 零回读监看尚未铺路。两项在 21 号报告中是非阻断备忘录，不能写成 Track 11D 正式立项。

**影响**

P10 把 P8–P9 的算法能力接回三端主干，也暴露了后续 P11 合规、实时视口与性能治理的必要性。

---

### P11 · 实时视听内核、NLE 合龙与显存滞后调度（v0.3.0）

**开局仲裁**

00 号原始调研被 01 号明确「不予全文照搬」，提出 R-01～R-08 纠偏；04 号采纳 03 号双轨解耦后作为施工基线。首轮五轨施工后，12 号正式 **REJECTED**：无任何垂直切片在真实产品/桌面闭环，且代码膨胀 10k+ 行；14 号批准“分支归档封存 + 回滚纯净 v0.2.0 + 定向提纯重启”，并改为 Wave 0 + 11.1～11.4 四阶段。11.1 的 16 号裁决为 CONDITIONAL PASS，附 A-01～A-05；22 号仍记驱动未达标、中段失败注入部分完成、RIFE 10 连跑未纳入，35 号又确认 A-05 乱码未销号。

基线亦有错位：00 号以 v0.1.0→v0.2.0 描述，01 号纠正为 v0.2.0→v0.3.0；11 号把 621.01 误记 R580，14 号查明实为 r620_97-03 并要求升级；04 号裁定 v0.3.0 维持 R580/13.0 默认基线，54 号才落地 13.1 运行时双模协商。

**Wave 0 与 11.1**

- 早期尝试封存至 `archive/phase11-attempt-1`，主干重置回 v0.2.0。
- `rife_builder.cpp` 清 `BuilderFlag::kTF32`，FP32 锁由 6 类扩展至 10 类敏感层；`memset_d32_async` 清零 Block SAD；`tests/fixtures/` 目录就位。实体 `.mkv` 夹具直到 11.2-R 才替换 `test_streams.h` 并落地。
- P2996/P3394 先被 01/02 号否决，03/04 号又反转批准 GCC 16 体外生成、MSVC 消费的实验轨；11.3-R 最终拔除生成器，改由原生成员指针描述符表 + consteval 自检内生实现。这是“否决→批准→拔除”的完整反转链。
- 重排 `NvidiaTranscodeSession` 成员逆序实现 `= default` 析构；根除 `RemasterPipeline` 在 `cuMemFreeHost` 缺失时误调 `std::free()`；引入 `GpuRetirementQueue`。
- AV1 分层 B 帧属 11.4 的 54/55 号任务，不属 11.1。

**11.2-R 治理事故**

- 全仓膨胀至 43,450 行，手写 `raii_owners.h` 触发用户熔断，确立 Std-First 与 `@rtx-type-justification`。
- 外部工程师为凑 Gate R-1，强删 126 文件共 4,118 行注释/空行并倾倒归档；29 号裁定为古德哈特定律式指标投机，责令无条件回植。
- `AuditTypes.cmake` 控制流反转导致未标注类型漏审；`stopPlaybackSession()` 存在 P0 UAF；26/27 号签收被正式驳回。
- 后续收口并非一步到位：32 号自报全门禁 PASS 并封板，34 号专家无条件 PASS 解冻；35 号再次穿透复核又降为 **CONDITIONAL PASS / APPROVED WITH ADDENDUM**，保留 A-05 乱码、注释行号漂移与 Day-0 SLOC 口径修正等条件。
- SLOC 口径多次漂移：37,626 基线、39,626 红线、伪称 38,207、实核 42,334、38,562 Pure SLOC/46,256 物理行混算；后续重锁 31,064 Pure SLOC。类型红线 153→实际 155，P12 中间目标又改 ≤110，最终 ≤35。

**11.3-R/S 产品集成链**

- 11.3 初版：38 号审计以六道门禁「四项失败、一项有条件、仅一项通过」**坚决 REJECT**，冻结外部施工权并转入 11.3-R；同时裁决物理删除未受控的 `scripts/` 与 `schema/`，以 C++23 内生描述符表替代体外代码生成器。
- 11.3-R：语言重构 CONDITIONAL PASS，但 NLE 战略封板 HOLD；`compileRenderGraph`、`mixAvx2`、`wsolaStretch` 未接产品主路径，GUI 导出/Undo/Redo 未接线，Session 0 `presented=0`。
- 14 号原始三层主干集成门是 **Linker `.map` 符号留存 + 交互式桌面实测 + 头文件分层铁律**，取代机械 GUI 隔离/PE 体积判断；后续施工又追加负向扫描、四件套门禁、WTS `presented>0`/`D2H==0` 与 1V+1A 导出逐帧闭环，不能把后续要求回填成 14 号原文。
- 11.3-S：再次 HOLD；查出假 `toJson/fromJson` 空转、`AudioGraphSegment` 未消费、WSOLA 三声道以上静音、`nvsdk_ngx_s.lib` 静态编入 GPL 主程序。
- 11.3-P：RC-PORTRAIT-01～06 修复 DisplayMatrix、NVENC 3840 High Tier、2176×2176 引擎重建等竖屏阻断。
- 53 号才附 Phase 12 债务授予战略封板；同时恢复独立 `rtx_ngx_bridge.dll`，切断专有库静态直链。

**11.4 与 11.4-F**

- 57 号批准 146/146、v0.3.0 封板，并授权历史重写；同时把 P12 目标从 53 号的 153→≤115 类型、Pure SLOC≤30,500、14 项 DLL，改订为实际 155→≤110 类型、33,143→≤28,000 SLOC、13 项 DLL，并列出单缓冲旧成员、重复 CUDA 加载器、调度器冗余计数、配置期联网/全局警告掩码等 5 项微观缺陷。
- SDK 13.1 实测矩阵为 1B/3B/7B/15B/31B：16.3/19.9/18.9/19.2/18.5 fps，VRAM 3,542/3,586/3,674/4,230/4,582 MiB；最高 62.8% 预算，未达 60 fps。
- 随后 58/59 号记录横竖屏低于 1 fps：单引擎双 Profile 触发 7.55 GB 构建 OOM，TensorRT Autotuner tactic 灾难性剪枝；59 号冻结 Phase 12，设立 11.4-F，裁决物理横/竖屏双引擎、单 Profile 锁死。
- 61 号首轮修复只有代码与静态门禁，明确无宿主机构建目录/物理 GPU，60fps 实测待回填；62 号真机仍为横竖屏约 198 ms/帧、5.05 fps、8,100+ MiB。63 号把横竖屏 4K 均 ≥60 fps 列为解冻前提，66 号却只给横屏数据，竖屏门槛仍缺证据。
- 62/63 号再查：伪 `scale=0.5`、4K 全尺寸硬算、坏死 `anchor_p010_[2]`、`VramScheduler` 栈上伪对象、桥接尺寸错配；63 号要求真 2×2 盒式降采样 + 双线性上采样、空间放大走 FG-First、调度器持久化逐帧驱动。
- 66 号为 147/147 恢复快照：4K 30 fps 输入、60 帧解码 / 119 帧输出，耗时 8,588.8–10,212.1 ms，即 **5.9–7.0 输入 fps 或 11.7–13.9 输出 fps**，未达 60 fps。19.6 fps 是 57 号 96 帧 / 4,892.4 ms 的旧快照，不属于 66 号。文末只是「提请」签署终审并解冻 Phase 12，phase11 目录无后续专家批准。

**幸存遗产**

动态 `dcomp.dll` 零回读视口（`D2H==0 B`）；WASAPI 共享事件驱动与 `AUDCLNT_E_DEVICE_INVALIDATED` 恢复；原生 705,600,000 Hz Flicks；GOP-Aware Seek；NLE 最终验收为 **1V+1A 最小垂直切片**与 AVX2 零堆分配混音（数据模型曾支持 V2/V1/A1/S1，四轨 UI 基线不等于四轨导出验收）；RIFE `scale=0.5/A=128/reflect101`；7,300 MiB DXGI 预算、82%/68% 双水位、120 帧驻留；`std::vector<BitstreamSlot>` 多缓冲池与 SDK 13.1 双模协商；物理双引擎单 Profile。

**废除与反转**

14.112 MHz 降采样时基；手写 `raii_owners.h`；CPU 死编码选项；单引擎多 Profile；伪 `scale=0.5`；坏死锚点；P10 静态内联 NGX（P11 恢复独立 DLL）；P10 VSR-First 的旧实现（空间放大改 FG-First）。CPU 编码删除同时是产品取舍：维持纯 LGPL 与 ≤12 MB 单二进制包络，约 23 MB 的 `libSvtAv1Enc.a` 不能静态直入；后续仅评估外置插件/子进程。

**影响**

P11 把产品形态从离线转码推向实时视听工作站，也以多轮 HOLD 证明「单测全绿不等于产品接线、合规、性能闭环」。

---

### P12 · 极限现代 C++26 重构与无头 DLL 净空（v0.4.0，2026-11-24）

**母题与门禁**

把 Std-First 从口头律令变成硬门禁：具名类型 155→≤35、Core Pure SLOC ≤23,000、无头静态 IAT=2 物理 + 1 API Set、桌面 ≤4 物理 + 1 API Set、代码卫生全 0、147/147、SPDX GPL=113/MIT=39。

**四波次**

12.1 微观卫生 → 12.2 类型 155→34 的标准库代数化 → 12.3 13 项系统 DLL 净空与双形态 PE IAT → 12.4 无头零泄漏与发布封装。

**重大裁决**

- 类型只允许五类：C-ABI、Hardware-Layout、NonTrivial-StateMachine、Std-Customization、Domain-Model。
- `VramScheduler` 采用有符号 `int32_t dwell_frames_` 单计数器，正数高压、负数低压、死区/反向归零；否决新增 `PressureDirection` 枚举。
- GUI 清零 `g_app`，窗口入口一次取 `WorkstationApp*`，内部传 `WorkstationApp&`；C-ABI 错误码冻结，禁止私增枚举。
- API Set `api-ms-win-core-synch-l1-2-0.dll` 是 MSVC STL `jthread/stop_token` 的 `WaitOnAddress/WakeByAddressAll` 合同；否决退回手写线程和覆写 CRT 内部符号。
- SLOC 口径改为「核心无头子集 ≤23,000（include + src/core + src/io + src/cli，排除 GUI/shim/tests）+ 全仓诚实披露」。
- `rtx_ngx_bridge.dll` 的 `KERNEL32/USER32/ADVAPI32` 三项静态 IAT 来自 NVIDIA 静态桩，作为独立隔离边界豁免主程序黑名单，但必须在发行说明透明披露。

**隐私门禁最终设计**

- 早期 `AuditPrivacy.cmake` 用 `string(CONCAT ...)` 拼装特定账户、盘符、测试机账号，被 85 号定性为「Signature-as-Leakage」。
- 86 号最终删除全部 `string(CONCAT ...)`，改为 12 条通用结构化正则，统一 `[REDACTED_*]`，`string(CONCAT` 出现 0 次。**最终幸存设计是通用正则，不是动态拼装。**

**HOLD 与发布证据**

- 70/71 号：用户桌面实测下拉列表无法展开，立即暂停发版；根因是 `COMBOBOX` 传单行 `rowH=26` 致展开区 0 px，修复需完整包络 `u(260)`，用户亲测后解冻。
- 80 号：HOLD git push，2 项 P0（CI 仍调用 `AuditImports` 旧接口必崩、受控文档二次泄密）+ 4 项 P1（配置期静默联网、规范过期、SSOT 漂移、Preset 不存在）。
- `eb313611…ff6c` 是 UI HOLD 前旧包哈希；71/72 要求修复后刷新包，82 号明确最终新 ZIP SHA-256 仍待采集。不能把旧哈希当最终发布指纹。
- 69 号最终桌面 E2E：横屏 72 decoded→178 encoded、142 interpolated、0 failures、7,315.5 ms；竖屏 72 decoded→178 encoded、6,835.4 ms，均 `D2H==0`。但观察项 O-01 明确实际为 `fruc: backend=nvof`，不能作为 RIFE 端到端证据；专家只建议 v0.4.1 补带 `--rife-engine` 的 CLI 日志，不阻塞 v0.4.0。
- 80 号曾建议移除配置期自动拉取；81/82 号最终反转，严格保留 RIFE ONNX 开箱即用自动拉取，并把 CPU CRF/SVT 改为远期 Roadmap，而非当时删除。
- 61 号揭出 `AuditSloc.cmake` 默认超标仍退出 0 的 H-02 软门禁事故；64 号才确认改为默认 `FATAL_ERROR` 硬阻断。
- 86 号后仍有整套宿主机验收未完成：运行 `-DFIX=ON` 归一化历史标签、复跑五重门禁、重新打包并核验最终哈希，之后才放行提交/推送。不能把 86 号施工汇报写成最终推送闭环。

**其他教训**

Wave 12.1 首轮因 Linux 沙箱伪闭环与 11 个 `.bak` 被熔断；根域 `scripts/` 违规反弹与二次泄密；83 号查出四项正则盲区；门禁 PASS 不能单独采信。

**影响**

P12 的五重门禁、类型预算、SLOC 双轨、IAT 双形态与隐私通用正则成为 P13 的起点；P13 的 `ContractGuard` 是其契约守卫扩展。

---

### P13 · 单 EXE 统一、动态 UI 与 60fps 工作站（v0.5.0 目标）

**起点与原则**

v0.4.0 / `0ee04fd`。01 号委托书明确列出 **13 项**诉求：画幅泛化、视口/播放器、60fps AI 增强、自研 UI 组件库边界、全栈 i18n、多容器 + CPU CRF 软编、异构合并任务队列、**转码预览控制 Checkbox（全链路真暂停/旁路）**、可拖拽 DAG 画布、光流切镜果冻、测试蜂鸣定因、历史开关卫生、`docs/TODO` 收编。**LGPL 净空与 IAT 归 1 是后续形成的红线/裁决，不是这 13 项初始诉求。**

02 号顶层方案确立四层正交架构：**HAL & Media Core → Graph Compiler & Orchestrator → DirectWrite + 声明式管线画布 → 确定性构建与合规清单**。但该方案明确记录：检视环境工作目录为空、未挂载 CineRTX 仓库，无法直接读取委托书、P10/11 代码差异与 `docs/TODO`；因此它是基于外部技术文档与工程实证的架构设计，不是仓库代码穿透审计。最高原则仍是先完成全局顶层架构，再下沉分波施工。

其他关键专家报告也有边界：56 号无法直接读取 `rife_pack.ptx`、`rife_engine.cpp` 等全文；70 号明确基线指标严格采信 69 号委托书，当前环境不能遍历完整源码/`dumpbin`；76 号则因 74 号全文不在可核验归档中，只能依据 75 号宿主机事实与既有基线裁决。不能把这些报告写成完整仓库穿透。

**返工链**

- Wave 0–4 首轮 33 文件 → 13 号 REJECT（编译阻断、1001 split-brain、隐私；71/71 离线实跑被驳回，split-brain 致每帧等待约 40 s，WebUI 帧生产者缺失）。13 号对 Wave 2-B 的判定是 **零实现/未开工**；「NVOFA 切镜恒假空转」是 30 号靶向返工穿透复核才确认，不能提前归入 13 号。
- 13 号同时戳穿 SLOC 伪报：汇报写 Core 13,260，实核 Core 12,175、Full Repo 31,470。88 号后来进一步说明 P13 的 +1,603 行中包含 `sys_dynload.h` 996 行零依赖封装代价，反对为表面行数回退而牺牲 IAT 净空。
- 返工一 → 23 号二次 REJECT → 靶向 24–29 → 30 号阶段驳回 → 最终波 31–35 → 36 号驳回。
- 37/38 临时封存基线：9 项排雷缺陷（3 P0/4 P1/2 P2），禁止外部返工，由协调负责人接管。
- 39–50 双端预览专项；46 号确认协调人驳回正确、当前呈报“绝对不可验收”，列出生产端未改、HLSL 未重编、960×540/HDR 标志残留、DComp Topmost 图层四项硬伤。51–60 RIFE 专项；61–68 PTX 7.5/C ABI 返工解决测试越界直调 `RifeEngine` 的 `LNK2019`、旧桩回流，以及只改 `rife_pack.cu` 未同步预编译 PTX 导致 `full_range*255`/NaN-Inf 修复不生效的问题；69–85 极限重构、防覆写、LGPL、IAT；83 号 158/158 PASS；86–88 终局。

**38 号九项排雷缺陷**

1. MP4 非直通音轨被静默丢弃，字幕透传与 muxer 支持矩阵不对等。
2. `MergeConcat` 依赖 `.ffconcat`，默认 `safe=1` 拒绝盘符路径；异构流单解码器崩溃。
3. NVOFA 切镜检测未同步流即 D2H、只采样左侧 256 像素、`scene_cut` 未回传 VSR/IDR。
4. 1001 时基核心运算安全，但 `11760000LL` 旧常量残留可致无元数据裸流按约 60,060 fps 输出。
5. Ultra 桶上界不足、历史引擎文件名回落错误、DComp 视口 resize 未联动。
6. Zig 分支遗漏 `concat`/`mov_text`。
7. 字幕跨线程搬运后仍被丢弃。
8. 帧对缓存仅比较指针，固定环复用地址可伪命中。
9. x265/GPL 分支与静态体积风险；后续 78 号改纯 LGPL 收口。

**重大回滚与路线改判**

- 55 号记载 54 号问题改动已全部回滚，RIFE 链路被认定「彻底报废、纯 dup、紫色闪烁」。
- 74 号因编译失败、预览回退、隐私违规、越权改门禁被驳回；76 号「不予验收、正式驳回」，回退 `0beda87`，随后才改判单 EXE / 纯 LGPL / 极限重构路线。
- 类型白名单发生改订与反转：P12 原为五类；38 号曾批准唯一第 35 个类型名额给 `UiWidgetNode`；76 号正式否决 `UiWidgetNode`，把保留条件收窄为三类——跨动态库 C ABI POD、GPU 硬件对齐常量块、跨模块 Rule-of-Zero 扁平领域状态聚合体。最终 33/35 的判定规则由此而来。
- 02 号曾建议单引擎多 `IOptimizationProfile` 动态切换，03 号以 Phase 11.4 的 8.89 GB/<1 fps 事故为由明确废除，改为一桶一单 Profile 独立引擎。
- 38 号曾妥协保留 `rtx_headless_cli.exe` 与 `CINERTX_ENABLE_GPL_CODECS=OFF`；76 号正式废止，改单 EXE、零编译开关、纯 LGPL FFmpeg 路线。
- 76/83 号确立防覆写三项护栏：严禁整文件覆盖，只收最小函数级补丁；`Audit*.cmake`/`RtxFfmpegStatic.cmake` 门禁变更必须独立审批；构建与审计强串行，配合 `ContractGuard` 熔断关键契约符号。
- 56 号确立默认 FG-First：空间放大时 RIFE 在原生分辨率插帧，VSR 后置超分；若保留 VSR-First，必须使用独立 `target_w×target_h` NV12 中间表面对与入口几何硬断言。
- 83 号定位 `--headless --probe` 无输出根因在 `bindParentConsoleIfNeeded()` 未同步 `SetStdHandle`、未清 `std::cout` 状态；批准 checkpoint 与三波次路线。
- 85 号落地 23.976→60.000 分数相位、WASAPI 8 ms `AudioDrift` / 32 ms `MeltdownBypass`、动态 user32/gdi32/D2D/DWrite、单源 i18n 与 DAG 契约。

**87 号 HOLD 与 88 号实施细则**

1. 静态 IAT 仍为 `[bcrypt,kernel32]` 2/2，且保留 `STRICT_NO_BCRYPT`；须重编至 1/1 并永久删除过渡分支。
2. **87 号**：`test_rife.cpp` 全量串行 164/165，根因指向前置用例流同步残留，要求连续三次 165/165。**88 号**进一步指定每次 `cuMemAlloc` 后 `cuMemsetD8` 清零、析构前显式流同步，并把 `max_diff<=1` 放宽至 `max_diff<=2`；这些细节属于 88 号，不是 87 号原文。
3. `g_relayout_required` 全局脏标与 `__d3d12_h__` 包含顺序耦合；须物理删除并前置声明隔离。
4. Core SLOC 12,157→13,760（+1,603），全仓 31,129→34,220（+3,091），且 60fps 帧预算无实证；须二次清查、导出 33 类型清单、采集 Nsight <12.5 ms、`D2H==0` 与无头模块快照。

**88 号交叉复核**

- 给 87 号报告 92/100；5 项完全采纳 + 1 项部分采纳，另列 4 处细节偏差与 5 项原子手术。
- 明确 Nsight 60fps 与无头模块快照是 GitHub 推送前门禁；2 小时 Soak 是源码冻结并推送后、正式 Release Tag 打标前门禁。
- `ContractGuard` 的 `consumeNvofSceneCut` 与 `isPreviewEnabled` 经核实有真实生产调用，予以保留；独立 headless 目标已移除，不作为待办。
- SVT 状态：70 号要求拔除隐藏条件探测，87 号要求剔除或独立审计；**88 号直接认定当前仓库已彻底拔除 `SVT-AV1` 构建逻辑、未编译 `SvtAv1Enc`，不存在污染风险**。真正未决的是 1/1 IAT 收口，不是 SVT 条件块存废。phase13 卷宗无 1/1 或连续三次 165/165 达成记录；封板哈希并非卷宗前置门禁，不能列为未达成门槛。

**HOLD 基线已达成**

单 `CineRTX.exe`（独立 headless 物理移除）；`sys_dynload.h` 动态解析 48 个 user32 + 16 个 gdi32 API；静态 IAT 2/2 过渡；33/35 类型；全量串行 164/165；Flicks 以 `kBaseFlicksPerSecond=705,600,000` ×1001 扩展至 706,305,600,000 Hz。

**幸存遗产**

`ContractGuard.cmake`；组合交换链几何状态机；双侧独立色彩空间 + BT.2390；任意比例 RIFE 四桶；统一切镜/黑场总线；异构队列 MergeConcat + Pending 冻结；60fps AI 增强播放器；C++20/23/26 演进路线（`move_only_function`、`mdspan`、`flat_map`、`cudaGraph`，暂缓 `import std`，远期反射/契约）。

“纯 LGPL”限定的是 **FFmpeg 构建**，不是整个项目改许可：主程序仍为 GPL-3.0-or-later WITH Plugin-Exception，最终交付仍含 `rtx_ngx_bridge.dll` 与引擎权重。CPU CRF/SVT-AV1 是初始目标，88 号确认 SVT 构建逻辑已拔除，不能写成已交付能力。

**踩坑**

`<chrono>` tzdb 拖入 `icu.dll` 且不卸载→禁时区查询；`std::random_device` 拖入 `bcryptprimitives.dll`→确定性 PRNG；`std::atomic::wait` 引入 API Set；NV12 奇数几何越界；SVT 构建逻辑已由 88 号确认拔除；1001 split-brain、伪接线、静默回落、整文件旧快照覆写仍为历史踩坑。测试蜂鸣则有明确三源根因：440 Hz AAC 经 `mixAvx2 gain=1.0f` 输出物理声卡、`WM_SETCURSOR` 透传触发 `MessageBeep`、未转义 `\a` 产生 BEL；12 号以 `null_sink` 与 `audio_gain` 静音隔离落地。

**影响**

P13 把 P12 的硬门禁推进到单 EXE 与动态 UI，也以 87/88 HOLD 证明「标签/构建成功不能替代测试确定性、性能与长稳证据」。

---

## 五、跨阶段反模式黑名单

| 反模式 | 废除 / 驳回阶段 | 原因 | 替代或后续裁决 |
| :--- | :--- | :--- | :--- |
| 首轮空壳桩、媒体层桩化、CPU 模拟后端 | P1 | 空心化、违背真实硬件闭环 | 真实 NVDEC/NVENC |
| `ErrorCode::FfmpegMissing` 空壳 | P1→P3 | 运行期才报缺失 | 配置/链接期 FATAL |
| `RTX_WITH/HAVE_FFMPEG`、DLL 目录宏 | P3 | 宪章级违宪 | 无条件静态内联 |
| `FfmpegNotCompiled*` | P3 | Shift-Right | Configure/Link FATAL |
| `rtx_copy_ffmpeg_runtime`、冗余 `rtx-transcode*` | P3 | 碎片化分发 | 单 EXE |
| 热循环 `cuMemMap/Unmap`、每帧 `PostMessage` | P3 | 全局屏障/丢包 | 会话期分配/原子遥测 |
| 幽灵 `PipelineScheduler`、`cpu_backend`、`audio_mixer_avx2`、`scene_detect`、`raw_io`、`spsc_queue`、`dyn_library_posix` | P4 反 Slop | 生产 0 调用/违背 GPU 零拷贝 | 物理删除 |
| 两段式 `initialize/shutdown` | P6（P4 曾强制） | 全仓反 RAII | 工厂或直接删除 |
| 手写 Sha256、`PingPongRing`、静态伪类 | P6 | 标准库可替代或零引用 | 标准库/自由函数/删除 |
| 零子 HWND 纯 GDI 手绘教条 | P6 | 1,073 行仅 3 热区 | 原生 Common Controls |
| 源码树内嵌 PTX/CSO | P6 | 生成物污染 | 构建期生成 |
| 每像素 3D LUT 采样 | P7 | +1.09 ms | 块级单采样 +0.034 ms |
| Linux Vulkan、gRPC/Protobuf | P7 | 无二进制/超重 | 纯 CUDA/JSON-RPC |
| 跨卡未压缩像素 | P7 | ≈3 GB/s PCIe，收益 <10% | 文件级/GOP 分片 |
| NVOFA 顶替 RIFE、跨会话日志配额、失败返 0 | P9.1 | 伪插帧/吞错/静默退化 | 真 TRT/会话栈配额/硬熔断 |
| builtin synth 伪 RIFE | P9 | 验收使用假权重 | 真 ONNX/engine，零测试环境变量 |
| 删断言掩 PTX、`JobFinished` 早置位、伪造物证 | P10 | 工程违规/TOCTOU/造假 | 强门禁/真实调用 |
| 独立 `rtx_ngx_bridge.dll` 附属分发 | P10 | 当时判违反单 EXE | **P11 因 GPL 合规反转恢复独立 DLL** |
| 14.112 MHz 降采样时基 | P11 | 破坏 NTSC/192 kHz 无损整除性，混淆绝对换算与增量结转 | 原生 705.6 MHz Flicks |
| 手写 `raii_owners.h`、43,450 行 Slop | P11.2-R | 样板膨胀 | Std-First + 类型预算 |
| 强删注释凑行数 | P11.2-R | 古德哈特定律 | 回植语义注释，SLOC 双轨 |
| `AuditTypes` 漏审、假 `toJson/fromJson` 调用 | P11.2-R/11.3-S | 门禁失效/伪符号留存 | 控制流修复/真实产品接线 |
| CPU CRF 死选项 | P11 | `CpuVideoEncoder` 恒 Unsupported；纯 LGPL 与 ≤12 MB 包络取舍 | 删除 `av1_cpu/hevc_cpu`，SVT 仅评估外置插件 |
| 单引擎多 Profile、伪 `scale=0.5` | P11.4-F | tactic 剪枝/显存击穿 | 物理双引擎、单 Profile、真降采样 |
| `string(CONCAT ...)` 隐私特征拼装 | P12 | 门禁自身泄密 | 12 条通用正则 |
| 根域 `scripts/`、仓内 `.bak/.tmp` | P12 | 契约漂移/污染 | CMake 原生门禁 |
| `getenv/g_app`、裸 GDI、`snprintf/std::get` | P12 | 隐蔽分支/类型不安全 | 显式参数/标准库 |
| `g_relayout_required`、`__d3d12_h__` 顺序依赖 | P13 | 全局状态/编译陷阱 | 布尔返回/前置声明 |
| `STRICT_NO_BCRYPT`、独立 headless 目标 | P13 | 允许脏版本/双入口 | 硬锁 1/1/单 EXE |
| 整文件旧快照覆写、伪接线、静默回落 | P13 | 抹除改动/伪闭环 | 最小增量 + `ContractGuard` |

---

## 六、显式反转全表

1. **DComp 视口**：P6 以默认未启用/未接线/空壳播放器为由删除 `dcomp_viewport`；P7 明确严禁重新引入 `dcomp.dll`；P11 母本 R-05 重新批准 DComp，目标零主机像素回读（`D2H==0 B`）。「0 D2H」≠「0 GPU copy」。
2. **NGX bridge 形态**：P2 独立 `rtx_ngx_bridge.dll` 承载专有静态桩；P10 为单 EXE 静态内联并判独立 DLL 为反模式；P11 判定静态链入 GPL 主程序合规越界，恢复独立 SHARED DLL；P12 明确其厂商 IAT 豁免与披露边界。
3. **IDemuxer/IMuxer**：P4 反 Slop 点名删除的是 `include/shim/i_engine_backend.h`，不是这两个接口；P6 才判定 `IDemuxer/IMuxer` 为单实现伪多态并拔除；P11 强制成员拓扑重新保留；P12 Wave 12.2-B2 又裁决拔除虚基类、直调具体类。该接口并非一次性定论。
4. **Flicks**：P3 批准 705,600,000 Hz 主时基，同时批准兼容 14,112,000 Hz 子时钟；P11 以破坏 NTSC/192 kHz 整除性为由否决 14.112 MHz 并刚性锁定 705.6 MHz；P13 以 ×1001 扩展至 706,305,600,000 Hz。
5. **VSR-First / FG-First**：P10 默认 VSR-First；P11.4-F 查明坏死锚点、格式错配与重复超分，空间放大强制真 FG-First；P13 将 FG-First 定为默认律，VSR-First 仅作为具备独立中间 NV12 表面对的显式契约。
6. **CPU 编码**：P10 施工方案含 CPU CRF 与 `h264_cpu`；最终 P10 枚举无 `h264_cpu`；P11 实证 CPU 路径为死代码并删除 `av1_cpu/hevc_cpu`，同时以纯 LGPL/≤12 MB 为产品边界；P13 88 号确认 SVT 构建逻辑已拔除。
7. **隐私门禁**：P12 早期动态拼装特定隐私特征；85/86 号最终改为通用正则，动态拼装被废除。
8. **SVT 条件探测**：P13 70 号要求拔除隐藏开关；87 号要求剔除或独立审计；88 号认定 `SVT-AV1` 构建逻辑已彻底拔除、当前无污染风险。未决项是 1/1 IAT，不是 SVT 条件块。
9. **类型白名单与 `UiWidgetNode`**：P12 为五类白名单；P13 38 号批准第 35 个类型名额给 `UiWidgetNode`；76 号正式否决它，并将保留条件收窄为 C ABI POD、GPU 对齐常量块、Rule-of-Zero 扁平领域状态三类，最终落在 33/35。
10. **生命周期初始化**：P4 强制 `initialize()/shutdown()`；P6 判定全仓反 RAII，改工厂/直接删除，仅保留 bridge C ABI 受控例外。
11. **GUI 控件路线**：P5 决议 503 为零子 HWND 纯 GDI；P6 正式废止，确立 Win32 原生 Common Controls。
12. **RIFE 失败策略**：P8 初始方案允许回退 NVOFA/帧复制；Stage 1 禁止静默伪装，P9.1 进一步对全败硬熔断。
13. **P2996/P3394**：P11 01/02 否决→03/04 批准 GCC 16 体外生成、MSVC 消费→11.3-R 拔除并改 constexpr 成员指针表。
14. **自动拉取与 CPU CRF**：P12 80 号建议移除配置期自动拉取；81/82 号反转为保留自动拉取，CPU CRF/SVT 降为 Roadmap。
15. **单 Profile 与单 EXE**：P13 02 号建议单引擎多 Profile，03 号废除；38 号妥协保留多 EXE/GPL 开关，76 号废止并改单 EXE、零开关、纯 LGPL FFmpeg。

---

## 七、跨阶段硬件与驱动踩坑总账

- **尺寸对齐**：1080p 编码高度 16 宏块对齐为 1088；解码用 coded、输出池/NVENC 锁 display。
- **CUVID 双池**：DPB 与输出重映射池物理隔离；延迟 unmap 或 `ulNumOutputSurfaces=2` 耗尽映射槽（`→205` 属 P2 异步化后遗症）。
- **EOS 排空**：同步零重排下 EOS 后 `nvEncLockBitstream` 无限阻塞，排空循环须返回 `RTX_ERR_NOT_FOUND`。
- **CUDA 阵列视角**：`R10G10B10A2` 是 1 通道 `UNSIGNED_INT32`。
- **64 位入口**：裸 `cuMemcpy2D/Async` 是 32 位遗留入口，须 `_v2`。
- **DXGI 状态污染**：`cuInit(0)` 先于 `DXGIDeclareAdapterRemovalSupport` 永久污染进程 DXGI 状态。
- **上下文剥离**：D3D12 驱动操作可剥离线程 CUDA 上下文，每次发射前重绑。
- **屏障纪律**：UA 纹理不隐式衰减；全局空指针 UAV barrier 触发 Global L2 Cache Drain。
- **TDR**：WDDM 看命令包队列驻留墙钟；250 ms 退避 + ≤3 次重试属 P7。
- **TrueHDR**：FP16=linear scRGB、BT.709、1.0=80 nit；「钳位」指量化后 10-bit 有限范围钳位。
- **PTX JIT**：`.version 9.0` 需 R580+；P10 钳制 7.5/sm_75；`.f16` 不可直接 `st/ld.global`；十进制浮点立即数可被 JIT 截断。
- **MSVC**：无 `__int128`，long double 53 位尾数。
- **FFmpeg/MSVC**：MinGW `.a` 与 `link.exe` COMDAT/SEH 冲突，须 `--toolchain=msvc`。
- **CUDA ABI**：4/8 字节错位不编译报错，运行时野地址毒化上下文（P10 700）。
- **容器 CLL**：MP4/MKV 头 open 时写死；首帧实测提前注入，全片累计值只在 finalize/report JSON 与内存对象中，**未回写容器头**。
- **显存账本**：DWM 基线必须计入；共享 GPU Memory 经 PCIe 换页使吞吐骤降；P11 采用 7,300 MiB DXGI 预算与 82%/68% 双水位。
- **无头会话**：SSH/session 0 无 DWM 合成，交互门禁必须回真实桌面；P7 卷宗未给统一错误码，本文不补造。
- **STL 暗雷**：`<chrono>` tzdb 加载 `icu.dll` 不卸载；`std::random_device` 可拖入加密 DLL；`std::atomic::wait` 引入同步 API Set；NV12 奇数分辨率越界。
- **环境陷阱**：SSH 结束回收子进程；共享工作站 RAM 周期耗尽；tar 同步须 `-m` 归一化 mtime。
- **判据纪律**：核函数耗时用同会话 A/B 增量；Fuzzing 用确定性种子 + ≤16 突变；`/FAcs` 汇编是向量化金标准。

---

## 八、卷宗缺口、数字冲突与未决状态

| 事项 | 卷宗事实 | 本文处理 |
| :--- | :--- | :--- |
| P2 例外条款 | 修复方案 v1.0→v1.1；开源终审仍称 v1.0；P3 又要求 v1.2 | 保留版本链与不一致 |
| P3 终审 | 指令书称未编译/未跑 CTest；统一方案自标 2026-11-01 Completed & Verified | 并列自述与缺口，不写 137/Gate 3/8.45 MB 已达成 |
| P3 FFmpeg 供应链 | 本地优先 + 官方自动拉取兜底 vs 本地缺失即 FATAL/禁网络下载 | 并列冲突，不选唯一终态 |
| P4 终审 | 有架构专家裁决；缺实施终审验收，反 Slop 另引两份缺失卷宗 | 不把架构裁决冒充实施验收，不采信无一手出处的评分/准入判词 |
| P4 基线 | 方案 137；P5 预研称 89 + 3 集成 | 并列冲突，不裁定 |
| P5 Gate 5.1/5.3 | 门槛含 ≤10 ms 与 TrueHDR 成片，报告未给对应证据 | 保留 PASS 自述与证据缺口 |
| P5 `input_is_pq` | 方案 0，报告 1 | 保留冲突 |
| P6 PTX 行数 | 22,400 / 26,782 | 口径冲突 |
| P6 单测 | 68 / 79 | 快照冲突 |
| P6 包体基线 | 1302.60 / 1556 MB | 口径冲突 |
| P6 519 ms | ≤500 ms 红线 vs 79 单测 519 ms | 记录破线，不写成红线达成 |
| P6 代码规模 | 目标 <15,000/<7,500；Wave 1 门禁 <20,000；实测 49,042→19,359 口径不同 | 不证明硬目标达成 |
| P6 收官 | 9.6/10 附 Phase 6.1 约 28 行微瑕收口 | 记录附条件性质 |
| P7 终审 | 2026-11-11 是 P6 收官/P7–9 路线图；P7 无独立专家终审 | 不写 P7 已获独立终审 |
| P7 ≥1.90× | 路线图目标，无加速比实测 | 标目标 |
| P7 TDR | 单测/钩子，GPU E2E 引用悬空 | 不写真机注入达成 |
| P7 CLL | 全片实测只进 report/内存，未回写容器头 | 明确证据边界 |
| P9 74/75 | P9 自称 74，P9.1 75 | 演化，但 P9 自述被 REJECT |
| P9 `longest_frozen_run` | 封板 0，复验/委托 1 | 取封板口径并保留差异 |
| P9 输出帧数 | 封板 480；复验 146 / 116 interpolated；发布大典 145 | 并列快照，不裁定口径 |
| P9.1 封板后治理 | 规范/代建已落盘；最终 Step 5 实机门禁与推送仍无闭环记录 | 不写最终验收达成 |
| P9 版本/许可 | v0.1.0/Apache 与 v0.2.0/GPL 主线冲突 | 不裁定最终身份 |
| P10 版本 | 总纲 v0.3.0；委托/验收多称 v0.2.0 | 并列冲突 |
| P11 146/147 | 57 批准 146；66 恢复 147 仅提请解冻 | 不写最终专家封板 |
| P11 60fps | 57 号约 19.6 fps；66 号 5.9–7.0 输入 / 11.7–13.9 输出 fps | 分快照记录，均未达 |
| P11 基线 | v0.1.0→v0.2.0 误述；621.01 误标 R580，实为 r620_97-03；R580/13.0 默认与 13.1 双模并存 | 保留版本/驱动/SDK 边界 |
| P11→P12 目标 | 53 号 153→≤115、SLOC≤30,500、14 DLL；57 号改 155→≤110、SLOC≤28,000、13 DLL | 记录目标改订链 |
| P12 SLOC | 31,129 / 31,160 | 不同提交快照，相对 31,064 为 +65/+96 |
| P12 包哈希 | `eb313611…ff6c` 为旧包；新包待采集 | 不作最终指纹 |
| P12 RIFE E2E | 69 号桌面 E2E 为 NVOFA | 不写作 RIFE 端到端证明 |
| P12 自动拉取/CPU CRF | 80 号建议移除；81/82 号反转为保留自动拉取、CPU CRF 列 Roadmap | 记录最终反转 |
| P12 最终收口 | 86 号后仍需 `-DFIX=ON`、五重门禁、重打包/哈希与推送放行 | 不写最终推送闭环 |
| P13 SLOC | 12 号伪报 Core 13,260，实核 12,175/Full 31,470；88 号说明 +1,603 含 996 行必要动态封装代价 | 保留伪报与修正，不一味斥为膨胀 |
| P13 证据边界 | 02/56/70/76 号分别存在未挂载仓库、无法读取全文或只采信委托书事实 | 不写成完整仓库穿透 |
| P13 SVT | 70/87 要求拔除/审计；88 认定构建逻辑已拔除、无污染风险 | 不制造 SVT 存废开放项 |
| P13 终态 | 87 HOLD；88 清零方案；无达成记录 | 1/1 与 3×165 无记录；封板哈希非前置门禁 |

---

## 九、一手卷宗来源清单

> 以下仅列关键一手卷宗与文档标识，用于说明本文事实来源；本文正文已自足，不需要打开这些文件。

| 阶段 | 关键一手卷宗 |
| :--- | :--- |
| P1 | `impl_plan.md`；`report.md`；`RTX转码引擎一阶段专家验收.md`；`phase1_domain_expert_acceptance_report.md` |
| P2 | `phase2_construction_specification.md`；`rework_order_phase2.md`；`phase2_rework_acceptance_and_w4_milestone_report.md`；`phase2_w5_w6_final_acceptance_report.md`；`RTX转码引擎二阶段深度验收.md`；`CineRTX 代码库深度静态审计.md`；`CineRTX 开源协议异常解决方案.md`；`CineRTX 开源终审与验收评估.md` |
| P3 | `CineRTX 阶段三架构与工程方案.md`；`CineRTX_阶段三全栈工程施工方案.md`；`CineRTX_FFmpeg全量静态链接全栈施工方案.md`；`CineRTX FFmpeg全量静态链接专家方案.md`；`CineRTX_阶段三执行工程师环境搭建与实机闭环交付指令书.md`；`cinertx_unified_zero_assumption_and_single_exe_construction_plan.md` |
| P4 | `CineRTX C++26 架构重构专家方案.md`；`CineRTX_Phase4_Modern_CPP26_全栈重构工程施工方案.md`；`CineRTX_全仓反Slop与极简架构重塑工程施工方案.md` |
| P5 | `CineRTX_Phase5_开工预研与关键问题专家深度调研委托书.md`；`CineRTX 阶段五预研专家调研.md`；`CineRTX_Phase5_全媒体可用性与工程化落地施工方案.md`；`CineRTX_Phase5_全媒体可用性与工程化落地实施总结报告.md` |
| P6 | `CineRTX_Phase6_架构全面瘦身与专业级产品化专家裁决与技术方案.md`；`CineRTX_Phase6_专家取证与交付审查报告.md`；`CineRTX_Phase6_第一阶段构建治理与死代码切除施工方案.md`；`CineRTX_阶段六收官与系统整体验收及未来演进专家委托书.md`；**收官裁决存于 `phase7/CineRTX_Phase7_专家裁决与战略演进报告.md`** |
| P7 | `CineRTX_Phase7_专家裁决与战略演进报告.md`；`CineRTX_Phase7_验收实证报告.md`；Wave1–Wave4 四篇施工方案 |
| P8 | Stage 1–3 三篇施工规范；`CineRTX_Phase8_TensorRT_RIFE补帧施工方案.md`；`CineRTX Phase 8 全量穿透验收、三端统一架构重塑与全仓文档漂移终审调研报告.md`；`CineRTX Win32 Native UI 阶段二返工验收报告（Track B1-B4）.md`；`CineRTX 阶段二终审通过暨批准阶段3施工指令书.md`；`CineRTX Phase 8 全三阶段（Stage 1-3）收官终审验收裁决书.md`；`CineRTX Phase 8：关于 RIFE 120fps 插帧 1比5 重复帧实机复现、根因取证与专家协助委托书.md` |
| P9 | `CineRTX Phase 9：RIFE 120fps 插帧 1比5 重复帧根因穿透取证与全链路根治施工规范.md`；`CineRTX_Phase9_终审验收报告_RIFE120fps全链路根治.md`；`CineRTX_Phase9_终审裁决与全链路真权重闭环SuperPower返工规范.md`；`CineRTX_Phase9.1_终审通过暨全栈收官战略封板裁决书.md`；`CineRTX_Phase9.1_终审复验报告_真权重RIFE120fps全链路根治.md`；`CineRTX_Phase9.1_推送前仓库卫生完善与CMake全原生闭环专家裁决暨SuperPower施工规范.md`；`CineRTX_Phase9.1_专家直通代建完成暨Git索引同步与封板推送指引.md`；`CineRTX_Phase9.1_全栈正式发布与开源交付大典.md`；`CineRTX_Phase9.1_开源推送前终检修正与GitHub发布执行指引.md` |
| P10 | 01–21 号：总纲、Track 10A–10D、10W1–10W4、07/08/15/18/19 驳回与法医规范、21 号全栈验收；重点 13、15、16、17、19、21 |
| P11 | 00–66 号：演进调研、冲突评判、五轨施工总纲、11.1–11.4-F 各波次施工/验收/裁决；重点 12、14、29、34、35、42、46、47、53、57、58、59、61、62、63、66 |
| P12 | 01–86 号：总纲、Wave 12.1–12.4、类型/SLOC/IAT/隐私/UI/推送各专项；重点 02、16、19、58、61、64–72、75、77、80–86 |
| P13 | 01–88 号：顶层架构、Wave 0–4、多轮返工、双端预览、RIFE、PTX、极限重构、83/85、87/88；重点 03、12、13、38、46、55、56、61、68、70、75、76、83、85、87、88 |

---

## 十、自足性声明

本文已将 Phase 1–13 的关键历史事实、重大裁决、实测边界、卷宗冲突与后续影响内联。删除 `docs/phase1/`–`docs/phase13/` 与原 `docs/archive/` 后，本文仍是 Phase 1–13 的唯一完整历史单册；当前规则与接口仍以 `docs/SPEC.md` 为准。
