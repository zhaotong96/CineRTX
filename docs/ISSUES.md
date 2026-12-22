# CineRTX 系统性问题与改进记录

本文保留会重复影响工程质量的根因，避免记录局部修补流水账、易变数字、机器路径、个人信息或对话原话。当前规范见 [docs/SPEC.md](SPEC.md)。

## 格式与编号说明

- **字段格式**：`AGENTS.md` 要求条目使用 `{id,meta_type,phase,summary,impact,root_cause,solutions_tried}`。本册在 Phase 16+17 压缩提交（`a434e14`）后以 `root cause / impact / response` 的紧凑形式保存；本轮为 ISSUE-026…034、045…049 补登 `meta_type`、`phase`、`status`。ISSUE-001…025 未逐条重排，保留原文，字段完整性标为“待复核”，不臆造缺失值。
- **编号复用**：现行 ISSUE-031…034、ISSUE-045 与 Phase 14 旧谱系同号不同义；旧义在附录 A 回填，不覆盖现行条目。
- **状态取值**：`已修复`、`未修复`、`已实现待验证`、`待复核`、`不成立`；每条以仓库证据注明来源。
- **扫描登记**：全仓扫描的逐项条目、计数对账与抽查记录见 [phase17/18_扫描发现登记册.md](phase17/18_扫描发现登记册.md)；本册只保留已证实缺陷，不重复登记线索。

## ISSUE-001 隐私扫描覆盖不完整

- **root cause**：扫描规则只覆盖部分文件形态或转义写法，敏感路径可能藏在文档、脚本和代码块中。
- **impact**：公开文件可能泄露开发环境信息。
- **response**：所有跟踪资产都由隐私门禁扫描；新增表达形式时同步补齐覆盖和例证。

## ISSUE-002 表面验证被误当作真实闭环

- **root cause**：mock、合成输出、日志和单条成功样本未能证明真实算子、设备和用户路径工作。
- **impact**：实现缺口可能被误报为功能完成，直到生产路径才暴露。
- **response**：报告分开列出静态核对、自动化结果和硬件实测；测试必须触达目标实现与失败条件。

## ISSUE-003 交付物与基线边界混乱

- **root cause**：生成物进入源码树、交接只存在于临时对话，或用旧快照覆盖当前工作。
- **impact**：产生不可复现工件、丢失协作信息或覆盖未提交变更。
- **response**：构建产物留在构建目录；开始任务先检查 Git 状态；跨角色要求写入受控文档。

## ISSUE-004 路径、忽略规则和资产改动缺少依据

- **root cause**：通过额外 `.gitignore` 规则遮住生成垃圾，或未核查用途便移动、恢复、删除工具链与资产。
- **impact**：工作区问题被隐藏，或已支持的构建能力被意外移除。
- **response**：先确认资产用途和门禁扫描范围，只修复来源；调整支持矩阵须提供当前构建与 CI 证据。

## ISSUE-005 TensorRT 资源计划与模型构建脱节

- **root cause**：profile 尺寸与实际输入不符，或手动注入生成模型掩盖自动构建链断裂。
- **impact**：显存与性能行为不可预测，干净环境无法复现。
- **response**：profile 约束跟随真实输入；模型产物由声明的构建流程生成，并在干净环境验证。

## ISSUE-006 复杂度指标与许可证边界被绕开

- **root cause**：用无效包装、删注释或静态链接专有库达成表面目标。
- **impact**：维护成本和许可风险同时上升，审计结果失去意义。
- **response**：保留源码真实语义，按类型、SLOC、SPDX 和导入门禁检查，不以改扫描范围代替修复。

## ISSUE-007 媒体几何与像素语义测试覆盖不足

- **root cause**：测试只覆盖单一尺寸或字段映射，没有覆盖真实 pitch、有效区域、色彩和时序组合。
- **impact**：旋转画面、特定尺寸或前后处理组合可能出现越界、错位或无效帧。
- **response**：以显式帧描述符和真实消费者契约设计横竖屏、超宽、方形及边界用例，并补充需要的实机步骤。

## ISSUE-008 Win32 控件尺寸按局部尺寸推导

- **root cause**：布局把编辑区高度当作包含下拉区在内的控件总尺寸。
- **impact**：不同 DPI/系统主题下可能裁切弹出区或阻断参数交互。
- **response**：控件布局依据完整包络尺寸并在目标 DPI/主题下验证真实交互。

## ISSUE-009 不保留基线就整文件覆盖

- **root cause**：用过期工作副本覆盖正在演进的文件，未先比较当前差异和共享状态。
- **impact**：无关改动被删除，回归来源难以追溯。
- **response**：修改前核对状态与差异；优先按小范围补丁集成，并复查目标文件的最终差异。

## ISSUE-010 专家修正结论未同步到施工方案

- **root cause**：评审结论发布后未回写施工方案，施工方案残留被修正的条目。
- **impact**：按旧方案施工可能误删保留宏，或重复实现已有组件。
- **response**：评审修正须同步回写所有引用它的施工文档，施工前核对一致性。

## ISSUE-011 规范权威层级与草案状态不一致

- **root cause**：状态声明、权威顺序与门禁章节分别撰写，缺少交叉校对。
- **impact**：读者无法判定哪些规约生效；门禁阈值的变更路径不明确。
- **response**：规范须声明生效条件；门禁数值的来源与审批人在单一章节定义，修订时交叉校对。

## ISSUE-012 CI 硬编码 ABI 版本号

- **root cause**：版本数字写入 CI 配置，未从头文件常量读取。
- **impact**：ABI 升级后 CI 静态比对失败。
- **response**：CI 校验从头文件常量读取版本，不在配置中重复书写（SPEC §5.1）。

## ISSUE-013 隐私审计漏报且行号错位

- **root cause**：审计脚本每文件仅报首处匹配，行号计算有偏差；部分云盘链接形式未纳入规则。
- **impact**：审计 PASS 不能证明无泄露，结论不可单独采信。
- **response**：提交前以独立正则扫描覆盖全部跟踪文件，不以审计脚本 PASS 为唯一依据（SPEC §4.6、§6）。
- **status**：行号错位已修复（G-2）：行尾反斜杠使 CMake 列表分隔符 `\;` 合并相邻行，改为手工按换行切分；临时复现树与独立正则扫描逐条一致。云盘链接覆盖已扩展至常见网盘域名（Google、OneDrive、百度网盘、阿里云盘、Dropbox、Box、MEGA、iCloud Drive），同一域名表同时用于检测与 FIX 脱敏；未列入的网盘域名仍为残留风险。

## ISSUE-014 脚本约定未落入规约

- **root cause**：“除 `build.bat` 外不再有脚本文件”的约定未书面化，现存脚本类文件与字面约定不一致。
- **impact**：按字面执行时部分文件属于例外，约定动因无法从文档核对。
- **response**：脚本白名单登记于规约（SPEC §2.1）；新增脚本须先更新白名单。

## ISSUE-015 引擎 schema 不可用时界面暴露键名，启动不校验

- **root cause**：词表完全依赖 schema，但 schema 未作为启动前置条件；翻译在词表加载前执行。
- **impact**：错误配置只在浏览器中暴露，且呈现为不可读的键名界面。
- **response**：服务启动时校验 schema，无效即退出；界面在 schema 就绪前不渲染，失败态仅显示明确横幅。

## ISSUE-016 播放器只做原始播放，超分读数与按钮语义失真

- **root cause**：播放路径与转码预览路径分离；OSD 由视口几何推导而非读取实际生效状态；按钮复用了 NLE 导出分派。
- **impact**：用户会把原始播放误认为增强输出；按钮语义不可理解。
- **response**：界面显示的增强状态须与实际生效链路一致，链路未接入时显示为未接入（SPEC §3.1、§5.2）；按钮语义与导出分派解耦。
- **status**（P18-T8 分诊）：已修复待实机；证据：`src/gui/workstation_playback.cpp:76,217,227`（播放器读数取 `playbackPipeline->applied()` 实际挡位，播放按钮随会话状态）。

## ISSUE-017 播放器显示随鼠标移动的分割线

- **root cause**：视口把所有鼠标消息转发为分割更新，无按键的移动也写入分割比；播放器沿用转码器的默认分割比。
- **impact**：与单画面监看的产品边界不符（SPEC §3.1）。
- **response**：分割交互只属于转码对比工作区；其他工作区不接收分割输入。
- **status**（P18-T8 分诊）：已修复待实机；证据：`src/gui/rtx_gui_layout.cpp:278-283`（仅 Encoder 工作区分割比 0.5，播放器/NLE 为 0）；`src/core/playback_pipeline.cpp:661,837`（播放路径 `split_x_norm = -1`）。

## ISSUE-018 WebUI 配色硬编码，缺少主题机制

- **root cause**：颜色与辉光直接写在样式中，缺少主题令牌。
- **impact**：视觉方向变更需逐处改动样式；与 Win32 GUI 的配色对齐缺乏统一来源。
- **response**：颜色统一由令牌定义，主题切换只替换令牌取值。

## ISSUE-019 颜色函数语法不一致导致选中态静默失效

- **root cause**：令牌取值为逗号分隔，而现代颜色语法要求空格分隔；非法声明被浏览器静默丢弃，无任何报错。
- **impact**：切换主题后选中态颜色错误，且不易被发现。
- **response**：颜色令牌统一采用现代语法；主题变更须核验计算样式，而不只核验源码。

## ISSUE-020 播放器停止时访问冲突

- **root cause**：`ensureCudaContext` 在线程已有当前上下文时直接返回，桥接层未持有 primary context 引用；外层守卫随后释放上下文，销毁时访问失效上下文。
- **impact**：播放器停止或切换源即崩溃，GPU 资源未释放。
- **response**：CUDA 上下文的所有权由桥接层自持引用，不依赖调用方当前的上下文状态。
- **status**（P18-T8 分诊）：已修复待实机；证据：`src/shim/ngx_bridge/d3d12_interop.cpp:197-225`（`ensureCudaContext` 始终 `cuDevicePrimaryCtxRetain` 并自持引用）。

## ISSUE-021 增强路径将 SDR 输出误标为 PQ

- **root cause**：增强路径固定 `pq=true`，未与非增强路径一致地依据源的传输函数决定输出标记。
- **impact**：超分后的 SDR 画面按 PQ 解释，颜色与亮度错误。
- **response**：输出标记由实际传输函数决定，不由路径分支的默认值决定。

## ISSUE-022 暂停后拖动进度条无响应，偶发 seek 丢失

- **root cause**：音频队列满时，`fillQueue` 以仅看大小的谓词阻塞；暂停发生在等待期间时无人唤醒，pending seek 未到达视频线程，控制请求超时。
- **impact**：播放中拖动正常，暂停后拖动即挂死。
- **response**：阻塞等待须同时监听控制状态变化；等待为循环，状态变化时重新判定并可退出；两把锁不嵌套。

## ISSUE-023 VSR 计算超过帧间隔时画面冻结

- **root cause**：音频主时钟超前于单帧解码期限；丢弃策略连续丢帧，受实时音频节奏限制的供帧无法追上，形成丢帧螺旋，呈现端无新帧。
- **impact**：增强播放不可用，画面静止而音频继续。
- **response**：丢弃策略以呈现连续性为前提；计算不足时的应对是降档而非只丢帧。

## ISSUE-024 逐帧步进的插帧语义未定义

- **root cause**：逐帧语义未随插帧模式定义；暂停单步的呈现路径始终按源帧前进。
- **impact**：插帧开启时逐帧按钮无插帧效果。
- **response**：暂停单步语义以 SPEC §3.3 为准：正向单步呈现已入队插帧，向后单步不生成插帧。

## ISSUE-025 VSR/HDR 播放视频快于音频并卡顿

- **root cause**：桥接体在首帧时才惰性构建，一次性创建耗时长且在视频线程执行，而音频时钟已启动；停顿期间丢帧策略连续跳帧，恢复后步进速率偏低。
- **impact**：增强播放的音画不同步。
- **response**：启动期的一次性重建须在音频时钟启动前完成，不留在首帧路径。

## ISSUE-026 播放中切换挡位时画面冻结

- **meta_type**：缺陷（并发残留；Phase 14 原值「缺陷（P-3a 引入，代码修复完成，待负责人 Win32 实测）」）
- **phase**：Phase 14 P-3a → Phase 16 A5
- **root cause**：历史根因是可变重建耗时与呈现路径耦合，早期修复以 `std::async` 后台构建。现行契约（SPEC §3.3）改为视频线程 `underHold` 内同步 `buildBridge`→`adoptBuild`→`warmBridge`；第一方代码已无 `std::async`/`std::future`（A5 实测；`src/core/playback_pipeline.cpp:493-501`）。剩余并发面是多桥实例共享的进程级状态，以及绕过 `remaster_mutex` 的诊断/预览元数据。
- **impact**：播放器必备的运行中切换不可用；重建 hold 期间播放与界面操作受停顿影响。
- **response**：切换期间暂停直至新桥接就绪（SPEC §3.3 同步契约）；共享状态须加锁或改为线程本地副本；旧桥接的退役时机须明确。
- **status**（Phase 16 A5）：(a) 已修复：`g_last_bridge_create_error` 读写加 `g_bridge_error_mutex`，`rtx_ngx_bridge_last_error(nullptr)` 返回每线程副本（`src/shim/ngx_bridge/bridge_exports.cpp:566-568,850-851,866-869`；`cmake/AuditGlobals.cmake:72-73`）。(b) 负责人 D-10 选锁策略 A，待施工（`docs/TODO.md:40`）。Phase 17 复核：(b) 已由 `d98aeaf` 的 `metadata_mutex` 覆盖（锁序 remaster → metadata，`src/shim/ngx_bridge/bridge_exports.cpp:219,237`）；`playback_pack` 读取几何未在锁内，是否竞争未证实；GUI 借出延迟待实机测。(c) `retired_bridge_` 仍在视频线程释放（`src/core/playback_pipeline.cpp:517,552-553`），后台退役见 TODO W-7。(d) `warmBridge` 已覆盖首过预热，仅剩暂停单步边界。另有首次创建仍阻塞界面线程（TODO W-6）与重建期间 seek/单步等待（负责人 D-9 不纳入本阶段验收）。P18-T8 分诊：仍开放（(c) 退役仍在视频线程，TODO W-7；(d) 暂停单步边界与 W-6 未闭合）。

## ISSUE-027 无超分的原始分辨率 HDR 画面呈块状

- **meta_type**：缺陷（DPI 机制已证实；HDR 主观验收待负责人）
- **phase**：Phase 14 P-3a → Phase 16 A3
- **root cause**：原记录“进程无 DPI 感知声明”已过时。`SetProcessDpiAwarenessContext(PER_MONITOR_AWARE_V2)` 自 `2c9b29d`（Phase 14）起在首个窗口创建前调用（现行 `src/gui/rtx_gui.cpp:1422-1425`）。A3 在 225% 缩放下 A/B 实测：正常进程的合成交换链为 2560×1600（物理像素），强制 DPI-unaware 对照为 1138×711（逻辑像素，由 DWM 放大）；同一 4K HDR 无超分画面的亮度梯度能量 2.133 vs 1.754（约 +22%）。缩放链路未发现最近邻/逻辑像素残留。剩余块状感待负责人 HDR 主观验收。
- **impact**：增强关闭时的画质不可接受。
- **response**：画质问题须以同画面的客观度量定位，不单凭主观观感判定；DPI 声明已在基线生效，不再作为待办。

## ISSUE-028 10 位源自动挡位降档目标误计插帧倍率

- **meta_type**：缺陷（位深门控）
- **phase**：Phase 14 P-3b → Phase 15（41344bc）→ Phase 16 A2
- **root cause**：历史：插帧路径仅接受 8 位 NV12，但挡位解析仍按插帧可用计算目标；加入 `interp_capable_` 门控与“10-bit source: interpolation not applied”状态文本后，10 位源实际不插帧。该门控与状态文本已在 `41344bc`（Phase 15）删除。10 位 NVOFA 现已在基线生效：P010 高 8 位暂存为 NV12 供 NVOFA 估流，再以光流对 10 位 P010 平面做 warp 混合。A2 实测 `.vs\hdr_sample.mp4` 自动挡 8 s：presented 572 / interpolated 378 / failed 0，69.94 fps；手动 NVOFA ×4：284/213/0，95.70 fps。
- **impact**：历史：自动模式在 10 位源上以错误目标降档，超分质量被无谓降低且帧率无法达标。现状：仅 RIFE 10 位仍不可用。
- **response**：位深能力判定须与实际可运行的后端一致；RIFE 仍限 8 位 NV12（`src/core/playback_pipeline.cpp:443-453,806`；RIFE 前后处理为 NV12 8 位 PTX），其能力守卫保留至 RIFE 支持 P010（A2 P-3i-4）。RIFE 10 位见 TODO W-4（需 CUDA Toolkit 机器）；不采纳复用 `rtx_p010_guided_interp` 的方案 B（负责人 D-7）。

## ISSUE-029 播放中切换挡位后 TrueHDR 效果消失

- **meta_type**：缺陷
- **phase**：P-3k
- **root cause**：NGX 每进程仅允许一个存活的 TrueHDR 特征实例；重建在旧桥接仍存活时创建新实例，创建失败后静默回退为无 TrueHDR。
- **impact**：切换挡位时 HDR 与超分同时丢失，且无错误提示。
- **response**：持有 TrueHDR 的桥接须在重建前释放；TrueHDR 构建失败为致命错误，不静默降级；其他挡位构建失败时须发布实际生效挡位（SPEC §3.3）。
- **status**：代码已按 SPEC §3.3 收口：TrueHDR 交接先释放旧桥（`src/core/playback_pipeline.cpp:493-496`）；TrueHDR 构建失败为粘滞错误 `fatal_`（`:505-514,539`）；负责人 D-2 例外（TrueHDR 生效时超分构建失败无法保留旧挡位，按严重错误停止）已写入 SPEC。A1 附录 B #31 判为符合；`tests/test_playback_session.cpp:493-499` 覆盖 TrueHDR 交接。待负责人 Win32 实测。

## ISSUE-030 播放接近末尾时切换 VSR 档位崩溃

- **meta_type**：缺陷（根因为假设，未在本机无头复现；保活修复已施工）
- **phase**：P-3b
- **root cause**（假设，未在本机无头复现）：崩溃为访问冲突，故障位于 GPU 驱动用户态组件内，故障线程为 GUI 线程；`.vs` 下两份 dump 尚未分析。`PlaybackPipeline::borrow()` 在锁外借出裸资源指针且不带引用计数；GUI 在增加自身引用之前仍使用该资源，窗口内若视频线程销毁桥接，GUI 将访问已释放对象。
- **impact**：运行中切换挡位崩溃。
- **response**：跨线程借出的资源须以句柄保活，借出方持有期间资源不得释放；同类借出路径须统一覆盖，包括转码路径。
- **status**：修复 G（`retainPreview` 保活句柄）已施工并由 `playback_session_2d_preview_ring_integrity` 覆盖。残留①转码预览借出已由 P-3n 接入保活：`preview_bridge_` 为 `std::atomic<RtxNgxBridge*>`（`include/rtx/ngx_remaster.h:147`），以 acquire 读取（`src/core/ngx_remaster.cpp:130`），`installTranscodeBorrow` 调用 `borrowAndRetainActivePreview`（`src/gui/workstation_canvas.cpp:1418,1431-1436`；定义 `src/core/ngx_remaster.cpp:144-167`）。仍待 Win32/dump 验证：CUDA external memory 销毁与 GUI 在途 GPU 读取的同步（H-X）、GUI 线程成为最后持有者时的阻塞（残留③）、`rife_pack_runtime.cpp` 主上下文 retain 未释放（H-C，弱证据）。残留④（doc 09 §7，2026-12-18）：`playback_pack` 的预览环重建分支已与 `borrow_preview` 同受桥的 `metadata_mutex` 保护，但调用方在 borrow 返回后、AddRef 之前仍有窗口；若环恰在此时重建并释放旧资源，裸指针可能失效。静态可达，未实测，待实机/压力测试。见 TODO P-3n、E-6。

## ISSUE-031 工程师未遵循 AGENTS.md，代码膨胀

- **meta_type**：流程缺陷（负责人拒绝）
- **phase**：Phase 14 返工
- **root cause**：执行时未遵循最简机制与 KISS 规则；膨胀来源未统计。
- **impact**：项目健康度下降；存在超出代码规模与类型预算的风险（SPEC §4.2）。
- **response**：规模预算以可复现的统计为准；超预算须先说明来源再合并。
- **status / evidence**：独立审计（`docs/phase14/13_独立审计报告.md:24-25`）实测 AuditTypes 34/35 PASS、Core Engine SLOC 14,934/23,000 PASS；Phase 16 维度调研复核 34/35、15,361/23,000（修正 `#` 预处理行口径约 16,395，`docs/phase16/14_维度12_工程治理与演进机制.md:82`）；本轮 HEAD 实测 34/35、Core 15,291/23,000（`cmake -P cmake/AuditTypes.cmake`、`cmake -P cmake/AuditSloc.cmake`）。`docs/TODO.md:68` H-1 记录：规模与类型数均在预算内，“膨胀”指控无实测依据，据此判定其不成立；负责人已否决该指控（依据 TODO H-1 实测）。

## ISSUE-032 并发池用例间歇失败；VRAM 重试路径持队列锁执行任务

- **meta_type**：缺陷（测试时序假设 + 产品锁持有范围）
- **phase**：Phase 16 返工（W-13）
- **root cause**：(1) 测试以固定短周期轮询等待并发状态，操作系统计时器粒度远大于该周期，且共享计数读取未持锁；(2) 产品侧 worker 在持有队列互斥锁的作用域内调用长时间 runner，阻塞同队列的查询与入队。
- **impact**：门禁测试间歇失败，阻断构建验收；转码期间队列查询被阻塞。
- **response**：并发测试以事件握手代替时间轮询；持锁范围不包含外部长耗时调用。
- **status**：已修复。测试改为条件变量事件握手（`tests/test_gui_workstation.cpp:640-770`，断言不变）；`src/core/job_queue.cpp:435` 调用 `runner_` 前 `wait_lock.unlock()`。验证：单项空闲 50/50、32 忙循环 20/20、全量 3 次 198/0/1（`docs/phase16/16_Phase16_返工报告_构建稳定性.md` §5）。

## ISSUE-033 桥接创建失败的真实原因被替换为“SDK 不可用”文案

- **meta_type**：诊断缺陷（错误信息被掩盖）
- **phase**：Phase 16 验收（E2E 转码）
- **root cause**：参数校验失败与接口创建失败仅写入实例错误，未写入全局创建错误；全局错误查询无记录时回退为 SDK 缺失文案。
- **impact**：SDK 缺失与参数非法不可区分，误导定位。
- **response**：所有创建失败路径写入同一错误通道；回退文案仅在确无任何错误记录时使用。
- **status**：已修复（P17-E-1，监督者验收通过）。`rtx_ngx_bridge_create` 的所有失败分支均把具体原因写入 `g_last_bridge_create_error`：输出指针为空、`validConfig` 各项校验（含 null 配置、几何非正、`vsr_quality` 越界、输出小于输入、`enable_truehdr` 非 0/1）、D3D12/CUDA interop 创建（设备/驱动/DXGI/CUDA 具体错误）、playback 环创建、SDK 组件缺失（逐个列出缺失组件）、NGX 评估器创建（A5 前已修复）。回退文案仅在从未记录任何创建错误时使用。用例：`tests/test_shim.cpp::shim_ngx_bridge_abi` 断言配置校验的四类具体原因。验证：`build.bat` 退出 0，218 run / 0 failed / 2 skipped；本机桥接创建因 “no DXGI adapter matches the CUDA device LUID” 失败时，SKIP 信息已显示该真实原因。A5 的 (a) 只修复该全局错误串的并发读写，本条复用其锁，未重复修复。4K→FHD 端到端未在本机复现（无 GPU），由 `output < input` 用例覆盖。

## ISSUE-034 GUI 指定的输出文件被忽略，输出落在派生路径

- **meta_type**：缺陷（输出路径）
- **phase**：Phase 16 验收
- **root cause**：自动输出标志默认开启；GUI 入队路径未关闭该标志，也未记录期望输出；执行期该标志为真时清空输出路径并重新派生。CLI 与 WebUI 显式输出时已关闭该标志。
- **impact**：GUI 指定的输出位置无效；GUI 与 CLI 行为不一致。
- **response**：用户显式输出路径优先于自动派生；入队时即固化输出路径，执行期不得覆盖。
- **status**：已修复（P17-E-2，监督者验收通过）。入队时固化用户显式输出（`src/core/job_queue.cpp` 的 `enqueueJob` / `updatePendingJob`）；GUI 同步仅重派生自动名（`src/gui/rtx_gui.cpp` 的 `syncActivePendingJobs`）。用例：`tests/test_gui_workstation.cpp` 的 `gui_job_queue_explicit_output_survives_auto_output` 与 `gui_job_queue_update_refreshes_frozen_output`（修复前 FAIL），以及 `gui_job_queue_auto_output_still_derives_into_output_dir`（回归）。残留：多输入 MergeConcat 的显式输出仍不进入快照（既有语义）；Win32 实机落盘待 E-5/E-6。

## ISSUE-045 发布包含 NVIDIA 专有 DLL，第三方通知未涵盖

- **meta_type**：发布合规（NVIDIA 运行时再分发）
- **phase**：Phase 16/17 发布
- **root cause**：发布打包脚本把 NVIDIA 专有 DLL 复制进发布目录；通知表未登记这些运行时文件及其许可条款，也未随包附带许可文本。
- **impact**：再分发若缺少许可文本或通知，可能不满足 NVIDIA 许可条款（RTX Video SDK License §2c）；通知内容与发布包实际内容不符。
- **response**：`nvngx_vsr.dll`、`nvngx_truehdr.dll` 以未修改的独立文件随包分发（§1c 允许以目标代码形式随应用分发，§4e 禁止使 SDK 受开源许可约束，本项目不将其纳入 GPL 覆盖范围）；打包时附带 `NVIDIA_RTX_Video_SDK_License.pdf`，`THIRD_PARTY_NOTICES.md` 登记该运行时。
- **status**：已实现（TODO S-1，提交 `91b82da`），待发布前验证；RTX Video SDK §2a（实质性附加功能）按假设满足，未经法务核实，发布前由负责人确认。

## ISSUE-046 AGENTS.md 安装路径被误判为隐私泄露

- **meta_type**：隐私误判
- **phase**：Phase 16/17
- **root cause**：把默认安装路径与用户目录写法 `~` 误判为隐私泄露。
- **impact**：无。
- **response**：隐私判定以真实用户名、个人信息与敏感路径为准；默认安装路径与 `~` 写法不构成泄露（SPEC §2.1）。
- **status**：负责人裁决不成立（SPEC §2.1）；无需修复。

## ISSUE-047 发布包未附带第三方通知文件

- **meta_type**：发布合规
- **phase**：Phase 16/17 发布
- **root cause**：打包清单未纳入 `THIRD_PARTY_NOTICES.md`，而 README 指向该文件。
- **impact**：发布包缺少第三方组件声明，许可证义务未随包履行。
- **response**：打包清单与 README 中的链接须一致核对；通知文件内容与包内实际文件保持一致。
- **status**：已实现（TODO S-3）：`cmake/PackageRelease.cmake` 缺文件即失败；复制逻辑已单独验证；整包打包待 I-5 draft 清零后验证。

## ISSUE-048 CI 下载的 Zig 工具链未做哈希校验

- **meta_type**：CI 供应链
- **phase**：Phase 16/17 发布
- **root cause**：CI 脚本下载 Zig 后直接执行，未引用工具链配置中已固定的 SHA-256。
- **impact**：下载内容被替换时 CI 会执行未校验的二进制。
- **response**：外部下载的可执行资源须校验哈希，哈希以工具链配置为单一来源（SPEC §4.6 供应链条款）。
- **status**：已实现待验证（TODO S-4）。`.github/workflows/ci.yml` 的 Zig 安装步骤从 `cmake/RtxToolchain.cmake` 读取 SHA-256（不复制常量），下载后用 `Get-FileHash` 比对，不符即抛错。本地逻辑验证：正确文件通过、篡改副本失败；CI 实跑待监督者。

## ISSUE-049 静态链接 LGPL FFmpeg 的发布材料不完整

- **meta_type**：许可证合规
- **phase**：Phase 16/17 发布
- **root cause**：发布包未附 GPL/LGPL 许可文本与对应源码获取说明；静态链接方式本身按 COPYING.EXCEPTION 的 FFmpeg 条款处理。
- **impact**：下载者无法从包内获取许可证文本与源码来源，构成许可证义务缺口。
- **response**：保持 FFmpeg 静态链接进 CineRTX.exe；发布包附 COPYING.GPLv3、COPYING.LGPLv3 与源码获取说明（SPEC §4.4、TODO S-5）。
- **status**：已实现（TODO S-5）：`cmake/PackageRelease.cmake` 缺许可文本即失败；待发布前验证。

## ISSUE-050 GCC 16.2.0 构建路径的告警与运行时失败未入台账

- **meta_type**：工具链治理
- **phase**：Phase 17（`docs/phase17/15_工具链与可复现构建调研.md` §2.4、§5.3）
- **root cause**：GCC 只是工具链选择器的实验分支，没有 preset、CI 作业或 SPEC 分级；本机构建日志里的告警与 TensorRT 运行时失败只留在 `.vs/build` 生成物和阶段文档中。
- **impact**：该路径的真实质量无人跟踪，重排查时会被当成新缺陷；“零警告”目标在 GCC 路径实际不成立。
- **response**：SPEC §6 明确 GCC 仅实验构建、不支持运行时；本条登记版本、告警数量与运行时错误。新增“仅构建”CI 作业或修复运行时须另立任务。
- **status**：已记录，未修复。证据（本机生成物，不随仓库分发）：GCC 16.2.0 编译器缓存；114 条告警（`.vs/build/gcc-build.log`）；`rtx_unit_tests` 的 TensorRT `Invalid IO Tensor Index` 与 300 s 超时（`.vs/build/gcc-rtx-tests.err.log:987-989`、`.vs/build/gcc-ctest.log:3,11`）。

## ISSUE-051 发布与构建产物不可复现

- **meta_type**：构建可复现性
- **phase**：Phase 17（`docs/phase17/15_工具链与可复现构建调研.md` §2.6、§5.3）
- **root cause**：发布 manifest 写入墙钟 `generated_utc`；ZIP 条目沿用文件 mtime；MSVC 未开 `/Brepro`；绝对构建路径进入调试信息；没有两次构建的字节对比。
- **impact**：同一提交的产物无法逐字节对照，发布审计和事故取证缺少基线。
- **response**：manifest 移除时间戳字段；ZIP 以显式 `MTIME` 创建（`SOURCE_DATE_EPOCH` 可覆盖，默认 1980-01-01 UTC）；MSVC 编译与链接加 `/Brepro`；标准选项收敛为单一来源。两次构建的 EXE/DLL SHA-256 记入工具链基线记录。
- **status**：已修复并有本机连续两次构建对比（同一构建目录）；跨目录构建仍受绝对路径影响，CI 双构建门禁未新增。证据见 `docs/phase17/16_工具链基线与可复现构建记录.md`。

## ISSUE-052 CI 供应链引用浮动

- **meta_type**：CI 供应链
- **phase**：Phase 17（`docs/phase17/15_工具链与可复现构建调研.md` §2.3、§5.3；TODO S-6）
- **root cause**：8 处 Actions 引用使用 `@v4` 浮动 tag；运行器 `windows-2022` 随 GitHub 更新；两个子模块指向个人 fork，FFmpeg 还带 `branch` 行。
- **impact**：CI 执行的内容与构建环境不可追溯，tag 被重指时会静默换代码。
- **response**：Actions 固定到完整 commit SHA；子模块改上游 URL 并删除 `branch`（gitlink SHA 不变，已在上游确认存在）；运行器镜像与自带 CMake/Ninja 版本记入基线文档。CMake/Ninja 仍由运行器提供，不做二进制固定。
- **status**：已修复待验证（静态检查通过）；CI 实跑待监督者。

## ISSUE-053 文档行号漂移：TODO P-3n 引用 `ngx_remaster.h:150`，实际为 147

- **meta_type**：文档缺陷
- **phase**：Phase 17（P17-00-E；TODO P-3n、ISSUE-030、E-6）
- **root cause**：`preview_bridge_` 声明在 `include/rtx/ngx_remaster.h:147`（`std::atomic<RtxNgxBridge*>`）；ISSUE-030 已引用 147，TODO P-3n 仍保留旧行号 150，三处口径未同步。
- **impact**：施工与验收定位偏移，可能误读相邻成员。
- **response**：TODO P-3n 改为 `:147`，状态统一为“代码已实现，待 Win32 实机验收”；E-6 明确依赖 P-3n 实机验收。ISSUE-030 原文已正确，未改。
- **status**：已修复（文档）。

## ISSUE-054 Phase 17 文档编号冲突与失效引用

- **meta_type**：文档治理
- **phase**：Phase 17（P17-00-H）
- **root cause**：`03` §五 把 Wave 0 交付物命名为 `02_Phase17_基线与架构差距审查.md`，但 `02` 已由 `02_Phase16_P0调查台账.md` 占用；实际基线调研文档编号为 `04`。`03` §九 又建议新建 `02_Phase17_架构健康度扩展任务书.md`，复用同一编号。
- **impact**：施工单引用错位，文档引用不可达，后续登记可能覆盖已有台账。
- **response**：§五 交付名改为 `docs/phase17/04_基线对账与施工基线调研.md`；§九 的新任务书改为 `17_Phase17_架构健康度扩展任务书.md`（待建）；`docs/phase17/` 无重号。
- **status**：已修复（文档；引用可达性检查见 `docs/phase17/04_基线对账与施工基线调研.md` §7）。

## ISSUE-055 发布包内 TensorRT 运行时 DLL 未登记、无许可文本

- **meta_type**：发布合规（NVIDIA TensorRT 运行时再分发）
- **phase**：Phase 17（doc 05 RA-2、RA-4）
- **root cause**：`CMakeLists.txt:686-727` 把 `nvinfer_10.dll`、`nvinfer_builder_resource_10.dll`、`nvonnxparser_10.dll` 复制到 `plugins/nvidia_rtx/`，`cmake/PackageRelease.cmake` 又复制整个 `plugins/`；`THIRD_PARTY_NOTICES.md` 只登记了 TensorRT 头文件，且解压后的 TensorRT SDK 不含许可文本。
- **impact**：发布包含未登记、无许可文本的 NVIDIA 专有二进制，通知表与包内容不一致。
- **response**：通知表新增 TensorRT 运行时行（可选组件）；打包时若存在该目录则查找许可文本，缺失时告警；新增包内容与通知表的一致性校验（`cmake/VerifyPackageNotices.cmake`）。
- **status**：部分修复；TensorRT 再分发授权与许可文本仍待负责人/法务，SDK 内无文本可附。

## ISSUE-056 发布作业无法产出与通知表一致的包

- **meta_type**：发布流水线
- **phase**：Phase 17（doc 05 RA-2、RA-6）
- **root cause**：`ci.yml` 的 MSVC artifact 只有 `CineRTX.exe` 与 `rtx_ngx_bridge.dll`：`nvngx_*.dll` 与 EULA 不随包；artifact 无 `CMakeCache.txt`/编译器版本文件，而 `PackageRelease.cmake` 的组件段要求它们；package 作业 checkout 不取子模块，而打包要求 `third_party/ffmpeg/COPYING.*`。`PackageRelease.cmake` 又只从 `.vs/build/external/rtx_video_sdk/` 找 EULA。
- **impact**：打标签的发布作业在组件段或许可文本处必然失败；即使绕过，包内容也与 `THIRD_PARTY_NOTICES.md` 的“随包分发”声明不一致。
- **response**：artifact 增加 `nvngx_*.dll`、EULA PDF、`CMakeCache.txt` 与 `CMakeCXXCompiler.cmake`；package 作业 checkout 子模块；`PackageRelease.cmake` 优先在 `BUILD_DIR` 找 EULA，并生成 SBOM 与 FFmpeg 构建记录。
- **status**：静态修复，CI 未实跑（本机无 CI 环境）；I-5 draft 门禁仍是整包阻断。

## ISSUE-057 FFmpeg 静态前缀的 configure 记录不可复核

- **meta_type**：许可证合规
- **phase**：Phase 17（doc 05 RA-6）
- **root cause**：FFmpeg 由 `cmake/RtxFfmpegStatic.cmake` 的手术刀脚本静态编译，但预构建前缀不保留 `ffbuild/config.mak`；包内原先只附 LGPLv3 文本，而声明许可是 LGPL-2.1-or-later。
- **impact**：无法从发布包证明实际启用的编解码器与 GPL/LGPL 状态；分发的许可文本与声明许可不对应。
- **response**：包内生成 `FFMPEG_BUILD_RECORD.txt`（逐字 configure recipe + 子模块 commit）；许可证文本改为 `COPYING.LGPLv2.1` 加 `COPYING.GPLv3`/`COPYING.LGPLv3`；发布说明加入书面源码要约。
- **status**：部分修复；预构建二进制的实际配置仍不可从包内重建，需在构建时保存配置输出。

## ISSUE-058 `.cu` 与签入 PTX 双源、无校验

- **meta_type**：来源可追溯性
- **phase**：Phase 17（doc 05 RA-12；TODO S-9）
- **root cause**：构建只消费手写 `.ptx`（经 `cmake/EmbedPtx.cmake` 生成头），`p010_pack.cu`、`rife_pack.cu` 不是构建输入；PTX 内容无校验，`.cu` 与 `.ptx` 可静默漂移。
- **impact**：内核的事实来源不唯一，修改无法证明进入了发布二进制。
- **response**：在 `CMakeLists.txt` 声明 PTX 为受控来源（`.cu` 仅参考文档）；`EmbedPtx.cmake` 增加 `EXPECTED_SHA256` 校验，摘要登记在 `CMakeLists.txt`。
- **status**：已修复（声明 + 校验）；若日后需要从 `.cu` 生成 PTX，须另立带 `nvcc` 的构建任务。

## ISSUE-059 H-X：桥接退役与 GUI 在途预览读取无跨队列同步，静态证明不成立

- **meta_type**：缺陷（并发/生命周期；静态证明失败，未复现）
- **phase**：Phase 17（P-3n / P3N-1；ISSUE-030 残留 H-X）
- **root cause**：转码借出在 `ActivePreviewMonitor` 互斥锁内取得 D3D12 device/resource 并做 COM 保活（`src/core/ngx_remaster.cpp:151-174`）；该锁只排除 borrow 与 clear 交错，借出返回后不再约束桥接销毁。桥接可在 worker 线程销毁（`rtx_ngx_bridge_destroy` → `~RtxNgxBridge` → `D3D12Interop::release`），GUI 线程同时在独立命令队列上提交对同一共享资源的读取（`src/gui/preview_viewport.cpp:646-791`）。退役路径直接 `cuDestroyExternalMemory` 并 Release 预览环资源（`src/shim/ngx_bridge/d3d12_interop.cpp:962-990`、`:1100-1129`）；GUI 侧只有自己的 D3D12 fence（`src/gui/preview_viewport.cpp:247-287`、`:775-790`），两者无共享 fence 或队列等待。COM pin 只保证 D3D12 资源存活，不建立与 CUDA external memory 销毁的跨队列排序。
- **impact**：若 `cuDestroyExternalMemory` 或驱动内部释放在 GUI 队列读取完成前发生，可致访问冲突或 device-lost；静态可达性成立，实际后果未证。
- **response**：需要 GUI 退役 Fence 完成后才允许桥接 teardown，或让两侧共享 Fence；不得以一次通过验收代替该证明。
- **status**：已修复，待 GPU 验证（commit e779fda）。核心把 3 槽 busy 数组地址经 `RtxNgxBridgeConfig.reserved[8..15]` 交给桥接；销毁前等待 busy 清零（上限 100 ms），仍忙则延迟到下一次释放，关闭时仍忙则泄漏并记一次日志。ABI 布局不变。GUI 侧 busy 清除仍依赖其自身队列 fence 回调。Win32 压测 30 min 与保留/释放计数平衡须在有 GPU 的机器上验证。

## ISSUE-060 残留③：GUI 线程可能释放最后一个 device/resource COM 引用，无 ≤16 ms 静态上界

- **meta_type**：风险（GUI 线程阻塞上界未证；未实测）
- **phase**：Phase 17（P-3n / P3N-3；ISSUE-030 残留③）
- **root cause**：`presentShared` 正常路径在提交后对资源额外 `AddRef` 并进入退役队列（`src/gui/preview_viewport.cpp:781-790`），且视口 `device_` 自持 device 引用（`adoptDevice`，`:462-480`），此时转码借出的 keepalive 释放只是引用计数递减。但提前返回/失败路径（`:659-702`、`:727-729`、`:767-780`）在额外 `AddRef` 之前退出；`presentTranscodePreview` 返回时在 GUI 线程释放 keepalive（`src/gui/workstation_canvas.cpp:1479-1520`），若桥接与视口已各自释放引用，它可能是 device/resource 的最后一个引用，触发 D3D12 对象乃至 device 析构。
- **impact**：GUI 线程卡顿，最坏可远超一帧；静态分析无法给出 ≤16 ms 上界。
- **response**：若要保证一帧上界，应把 keepalive 释放移入退役队列，按 fence 完成释放；本轮只做静态分析，未改代码。
- **status**：未修复。静态分析完成，实测 SKIP（无 GPU）。

## ISSUE-061 Pipeline Plan 仍非执行权威，Frame Descriptor 语义仍不完整

- **meta_type**：风险（架构契约缺口；静态已证实）
- **phase**：Phase 17（ARCH-04；`docs/phase17/12_PipelinePlan与FrameDescriptor一致性调研.md`）
- **root cause**：本轮只让引擎的有效计划与真实执行一致（PP-1）、补齐计划自不变量与结构检查（PP-2/PP-4）、标注自证式校验（PP-6），并落下描述符布局/ pitch 契约（FD-1/2/3/5）；UI 仍只显示请求顺序（PP-3）、schema 仍导出卡片轨道（PP-5），`RtxFrameDesc` 的色彩/时间/身份/生命周期语义仍未分离（FD-4/7/8）。
- **impact**：RIFE+vsr-first 时 UI 仍显示 VSR-first；remaster 几何与帧描述符不一致时仍无显式拒绝；新格式或新路径仍需同时修改多处。
- **response**：PP-5（schema 增加 `ordersKind: "card-track"`）与 FD-8（10000 组固定种子属性测试）已于本轮完成。FD-7 维持原状：`validRemasterInput` 为 `bridge_exports.cpp` 内部函数，经公开入口测试需要真实 bridge（GPU），映射核对亦需 GPU 路径。PP-3、FD-4、FD-3 见 TODO「ARCH-04 残留」行。施工记录见该文档 §7。
- **status**：未修复（已完成 PP-1/2/4/5/6、FD-1/2/3/5/8；FD-6 已核验；余 PP-3、FD-4、FD-7）。

## ISSUE-062 自动挡位降档无可见提示，下拉框被静默改写

- **meta_type**：缺陷（界面反馈缺口；静态已证实）
- **phase**：Phase 17（E-3；W-1）
- **root cause**：自动挡位降级器 `PlaybackPipeline::observeOutput`（`src/core/playback_pipeline.cpp:722-750`）在 2 s 窗口内实测帧率低于目标时逐级降档，先降超分、后降插帧倍率（设计见 `include/rtx/playback_enhance.h:67-76`）。降档只写日志并置 `requested_dirty_`；随后 `pollPlaybackStatus`（`src/gui/workstation_canvas.cpp`）把生效挡位回写到下拉框，界面没有任何提示。
- **impact**：用户看到插帧倍率由 3 变为 2，却无从得知原因，容易误判为程序错误；自动模式下下拉框仍可编辑，与实际生效挡位不一致。
- **response**：降档属设计行为，保留。W-1 已修复界面：自动模式下挡位只读并显示实际生效挡位；降档原因写入播放状态文本，直至切回手动才清除。实测帧率不足的成因未定，另见 E-4。
- **status**：已实现待验证（CPU 用例与编译通过；Win32 实机待测）。未核实：载入的是否为 Encoder Input File。

---

## ISSUE-063 RIFE 用例共用固定临时 engine 路径，并发运行时互相覆盖

- **meta_type**：缺陷（测试隔离缺口；并发实测已证实）
- **phase**：Phase 17（G-4；`tests/test_rife.cpp`）
- **root cause**：`rife_four_phase_monotonic_progression`、`rife_fp16_roundtrip_and_cache_progression` 与 `rife_no_preview_ring_stream_isolation_soak` 把 engine 写入固定路径（前两者 `%TEMP%\cinertx_p9_rife_test\`，soak 为 `%TEMP%\cinertx_p13_soak_test\`）。两进程同时运行时后写者覆盖先写者，读取方报 `deserializeCudaEngine: plan.header.size == blobSize`，或帧序列停滞（`tests/test_rife.cpp:731` 的 kHALF 帧差为零）。文件名 `rife_builtin_synth.engine` 在脏占位判定中被豁免（`src/shim/ngx_bridge/rife_engine.cpp:43-50`），因此只改目录。
- **impact**：开发者并行运行测试（IDE 与命令行并存、或双门禁）时 RIFE 用例偶发失败，全量结果不可信。
- **response**：新增 `uniqueRifeScratchDir`，每次运行使用独立目录并在结束时 `remove_all`。并发验证：两进程各 5 轮、每轮跑两个 RIFE 过滤集，修复前 `rife_four_phase_monotonic_progression` 10 次失败 5 次，修复后 20 次 0 次失败。全量 `build.bat` 门禁 225 run / 0 failed / 2 skipped。
- **未证实**：串行全量运行中的历史偶发失败是否同因。串行 23 次未复现（见 `ceb1f09`）。若再现，以失败日志与 `tests/test_rife.cpp:731` 取证。CI 的 `--repeat until-fail:10` 参数未改动（RIFE GPU 用例在托管运行器无 GPU 时 `[SKIP-GPU]`），待推送后实跑确认。
- **status**：已修复（并发实测 0/20；串行残留未证实，待下次失败取证）。

---

## ISSUE-064 `rescaleToFlicks` 正溢出返回 -1，既不饱和也不报错

- **meta_type**：缺陷（既有；静态已证实，生产路径不可达）
- **phase**：Phase 18（ARCH-02 审计 C-024；P18-T6 清扫时保留并另立项）
- **root cause**：`rescaleToFlicks`（`src/core/rational.cpp:292-307`）在 128 位乘除结果高位非零时取 `UINT64_MAX`，再转为 `int64_t` 得到 -1（负输入得到 1）。
- **impact**：正溢出时返回值既非饱和值也非错误码，调用方无法区分。生产路径使用的是 `rescaleToFlicksAccum`（`src/io/ffmpeg_demuxer.cpp:404`），不经过本函数；仅 `tests/test_flicks_timebase.cpp` 与 `tests/test_flicks_semantics.cpp` 调用。
- **response**：未修复。处置方案二选一：饱和到 `INT64_MAX`（不改签名）；或改为 `Result` 返回（改签名，已在 `docs/phase16/09_维度07_类型系统与数据不变量.md` §P2-1 与 7-10 行列为方案）。后者属 Phase 19 范围。
- **status**：未处置（Phase 19 候选；无生产路径，不阻塞 Phase 18 收口）。

---

## 附录 A：Phase 14 旧编号谱系回填（旧 ISSUE-031…045）

- **来源**：`129b2b7:docs/ISSUES.md`（Phase 14 工作树快照，含旧 ISSUE-031…045）；旧 ISSUE-031…044 同见 `26d251f:docs/ISSUES.md`。`docs/phase14/12_CineRTX_SuperPower收尾结论.md:31-38` 复述旧 037…044。
- **为何回填**：`docs/phase16/14_维度12_工程治理与演进机制.md` §2.5 D-6、§2.6、§4 P1-5 与 `docs/phase15/03_Phase15_Wave0_基线审计报告.md:36` 记录 phase14 文档引用 ISSUE-032…044 而主册缺失；`09ea57f` 曾把 ISSUES 恢复到 `8df421f` 的版本。现行 HEAD 已有 032…034（新义），035…044 仍缺；旧义全部可从上述快照回填，无需“待回填”占位。
- **编号冲突**：现行主册的 ISSUE-031（工程师未遵循 AGENTS.md）、ISSUE-032（并发池用例）、ISSUE-033（桥接错误文案）、ISSUE-034（GUI 输出路径）、ISSUE-045（NVIDIA DLL 再分发）是后续重新使用的编号，与本节旧义不同。
- **状态口径**：以下为 Phase 14 当时记录；“后续”行只写本轮能由仓库文档核实的状态，其余最终状态标“待复核”，不据旧记录宣称已关闭。

### 旧 ISSUE-031 PTX 内核缓存绑定的 CUDA 上下文悬空

- **meta_type / phase**：缺陷（已修复并有无头回归用例；Win32 侧影响待负责人确认）/ W0-1（Phase 14 编排执行期基线发现）。
- **summary**：首个 bridge 释放后，同进程内后续 `playbackPack` / `downloadPreview` 失效；全量运行时 `playback_session_2d_preview_ring_integrity` 失败，三个 RIFE PTX 用例被 `isRifePackAvailable()` 判为不可用而跳过；各用例单独过滤运行均通过（顺序相关）。
- **impact**：同进程内第二次及以后的播放，或桥接重建时预览打包失败，画面不更新而音频继续；全量测试结果不可信。
- **root_cause**：`p010_pack_runtime.cpp` / `rife_pack_runtime.cpp` 的进程级静态缓存直接采用当时当前线程的 CUDA 上下文而不自持引用；`D3D12Interop::create/release` 成对 `cuDevicePrimaryCtxRetain/Release` 后 primary context 被销毁，缓存的上下文与模块句柄悬空。
- **solutions_tried（当时）**：两处缓存在首次加载时对 primary context 自持一次 `cuDevicePrimaryCtxRetain`，进程存续期间不释放；回归在 ring integrity 末尾释放首个 bridge 后新建 successor，再 pack 1920×1080 并读回非零。状态：已修复。
- **后续**：TODO G-4 已于 ISSUE-063 关闭（根因不同，为 Phase 17 发现的临时 engine 路径共享）；`docs/phase14/13_独立审计报告.md:142` 指出旧 031 的“确定性 PTX 缓存缺陷”与 `docs/phase14/10`、`12` 的“GPU 状态抖动”结论互相矛盾，待复核。当前同号条目不同义。

### 旧 ISSUE-032 自动模式峰值亮度未按显示器检测

- **meta_type / phase**：缺陷（已修复；显示器实测值待负责人 Win32 确认）/ P-3g。
- **summary**：自动模式下 `player_peak_nits` 恒为参数框默认值 1000，未读取显示器能力。
- **impact**：高亮显示器上 TrueHDR 动态范围被压到 1000 nits，低亮显示器上可能过曝。
- **root_cause**：`PlayerEnhancement::peak_nits` 只来自 CLI 参数 / Win32 编辑框，挡位解析没有显示器信息来源。
- **solutions_tried（当时）**：`detectDisplayPeakNits` 经 `IDXGIOutput6::GetDesc1` 读取 `MaxFullFrameLuminance`（缺失则 `MaxLuminance`），丢弃 <400 nits 并钳到 4000；自动模式覆盖请求值，失败回退 1000 并 `logWarn`；`playback_peak_nits_from_display_or_default` 覆盖各路径。状态：已修复，待 Win32 确认实测值。
- **后续**：TODO P-3g；A3 本机 DXGI 返回 57096.77 nits 被钳到 4000，而 EDID 亮度码 106 ≈ 496.74 nits；负责人 D-8 决定保持钳位 4000、不加回退，交叉校验登记 W-5。当前同号条目不同义。

### 旧 ISSUE-033 自动模式暂停/恢复触发降档器误动作：画面冻结、挡位只降不升

- **meta_type / phase**：缺陷（已修复，自动化用例覆盖根因；Win32 现象待负责人复测）/ P-3q。
- **summary**：自动模式下暂停后恢复，降档器把暂停时间计入 2 s 窗口，读成“实测帧率不足”，每次暂停/恢复触发一次挡位动作；阶梯只降不升，多次后降到超分关闭、插帧倍率下降。
- **impact**：自动模式不可用：每暂停/恢复一次卡顿一次，画质逐次下降且不可逆；手动模式无降档器，不受影响。
- **root_cause**：`observeOutput` 以墙钟计量窗口，短于 1 s 的暂停（及 seek）落在窗口内，实测帧率 = 帧数 / 含暂停的墙钟时长，必然低于 goal 的 95%。
- **solutions_tried（当时）**：窗口改按已呈现帧的媒体时间累计（暂停、seek、重建保持期间不计时）；降档器每窗口输出 INFO 日志；视口接纳失败时清空 `device_` 并记录 ERROR。用例 `playback_pause_resume_does_not_trip_the_governor` 三次暂停/恢复断言挡位不变、无重建。状态：已修复，待负责人 Win32 实测。
- **后续**：TODO P-3q；A1 本机复现 0/10（自动测试 6/6、GUI 4 轮未冻结），给出 5 个根因候选；冻结证据由 W1 诊断落盘自动采集，不依赖外部现场。诊断（命令环形记录 + 心跳超时落盘）已加入，待 Win32 现场采集验证。当前同号条目不同义。

### 旧 ISSUE-034 NVOFA 从未初始化：predDirection 枚举值错误 + 内联 PTX 缺闭合括号

- **meta_type / phase**：缺陷（P-3i 施工暴露；两处均为静默降级，已修复）/ P-3i。
- **summary**：10 位源插帧用例失败，报 `nvOFInit failed with status 5`；修复后又报 `cuModuleLoadData failed for NVOFA warp PTX: 218`。
- **impact**：`nvOFInit` 恒失败使 NV12 路径每次插帧都走零流场混合，光流从未参与；P010 路径直接返回错误；两块 PTX 无效还连带使 NV12 插帧不可用。
- **root_cause**：① 手写 NVOFA ABI 子集中 `NV_OF_PRED_DIRECTION_FORWARD` 取 1、`BOTH` 取 3，而 SDK 5.0.7 实值为 0 与 2，`nvOFInit` 返回 `NV_OF_ERR_INVALID_PARAM`（`NV_OF_STATUS` 名称与序号也整体错位）；② `kNvofWarpPtx` 中 `rtx_nvof_warp_nv12` 结束后缺 `}`，后续 `.entry` 落入前一函数体，整块 PTX 无法 JIT。
- **solutions_tried（当时）**：按 SDK 头文件订正 `NV_OF_PRED_DIRECTION` 与 `NV_OF_STATUS`；补齐 `}`。回归：`--filter playback` 22/0、全量 177 运行仅 session 0 DWM 环境项失败；10 位源无头实测 off 23.95 fps → NVOFA×4 95.08 fps。状态：已修复。
- **后续**：A2 复测 10 位 NVOFA 自动挡 69.94 fps、×4 95.70 fps。当前同号条目不同义。

### 旧 ISSUE-035 参数跨层传递但零消费的伪接线

- **meta_type / phase**：架构缺陷 / Phase 14（P-9）。
- **summary**：四处“接口存在、语义为空”的伪接线：`clock_state` 只写不读；render-graph 的 `audio_segments` 编译校验后被显式丢弃；`VramScheduler` 档位只打日志；`verbose`/`cpu_preset`/`null_sink` 选项无人消费。
- **impact / root_cause**：界面与报告宣称的能力（NLE 音轨、显存自适应、详细日志、静音测试钩子）与实际行为不符；功能半途落地未收口，缺少“零消费者即删除”的门禁。
- **solutions_tried（当时）**：负责人授权 D-i：删除 `clock_state`/`PlaybackSyncState`/仅测试消费的 `FractionalPresentationInfo`、音频图全链、`VramScheduler`；删 `verbose`/`cpu_preset` 并真实实现 `null_sink`。全量 175 运行 / 1 失败（session 0 DWM 环境项）。状态：已解决。
- **后续**：`docs/phase14/13_独立审计报告.md:170` 指出 `PlaybackOptions::vram_budget` 仍被 `(void)` 丢弃，属同类残留；待复核。

### 旧 ISSUE-036 作业队列满调查：代码中不存在队列容量上限

- **meta_type / phase**：调查（无可修复对象）/ Phase 14（P-12）。
- **summary**：全仓检索 `queue full`、`队列满`、`QueueFull` 零命中；`EncoderJobQueue::jobs_` 为无界 `std::deque`，`enqueueJob` 仅校验输入非空，唯一消费者为单 worker 线程。有界资源在别处：remaster 在途槽 3、预览环 3 槽、NVENC 会话。
- **impact / root_cause**：“队列满”只能是操作层观察（Pending 积压而单 worker 串行）或内存耗尽，不是代码中的错误路径；若历史上存在该报错，其文本与路径已被后续重构删除。
- **solutions_tried（当时）**：静态调查。结论：无修复对象；若再次复现需操作序列与错误文本。D-g 决断保留待负责人。
- **后续**：A4 在现行 HEAD 再次确认无“队列满”路径（`docs/phase16/16_Phase16_A4_施工报告.md` §附录 A）；TODO P-12 阻塞，需负责人提供原始症状。

### 旧 ISSUE-037 VSR-first 拓扑插帧画面无效：warp 以单 pitch 同时寻址源帧与目标缓冲

- **meta_type / phase**：缺陷（P-5 引入；监督复核发现并已修复）/ P-5。
- **summary**：`vsr-first` 拓扑下，10 位 NVOFA warp 收到的 pitch 是自分配插帧缓冲的 `targetWidth*2`（1920→3840，640→1280），而 remaster 输出的真实 pitch 是驱动对齐值（实测 4096 / 1536）。
- **impact / root_cause**：默认 Profile 即 vsr-first，该路径所有插帧帧为错位采样（与源帧相关系数≈0，画面近乎全黑或噪声），仅源帧正确；原验收只核对编码帧数、FRUC 失败数与可解码性。元根因：同一 warp 内核用一个 pitch 参数描述源平面与目标平面，P-5 把插帧搬到“输出分辨率、跨缓冲家族”后两者不再相等；派生缺陷是单一插帧缓冲被异步编码队列下一帧覆写。
- **solutions_tried（当时）**：带内容探针逐值取证（4096/4096→3840；1536/1536→1280；独立内核探针相关度 0.9991）；首次插帧按输出 pitch 惰性分配、pitch 变化时排空队列后重分配；写入前等待已入队项编码完成；y/uv pitch 不一致显式拒绝。24→60 转码位移轨迹与 FG-first 逐点一致，`--filter playback` 与全量用例通过。状态：已修复。
- **后续**：待复核是否有独立回归用例。

### 旧 ISSUE-038 作业队列取消标志残留：`skip_current_requested_` 不复位

- **meta_type / phase**：缺陷（P-2 并发池改造引入；监督复核发现并已修复）/ P-2。
- **summary**：并发池改造删除每任务开始时的 `skip_current_requested_.store(false)`，render-graph 分支仍把该全局标志作为 `opts.cancel`；一次“取消当前任务”后，后续 render-graph 任务启动即被取消。
- **impact / root_cause**：取消一次任务后，多段渲染图作业（NLE 导出等）静默失败；全局取消标志与每任务取消标志并存，生命周期不统一。
- **solutions_tried（当时）**：render-graph 分支改用任务级 `job_cancel`；删除全局原子及其复位/置位；回归全量用例。状态：已修复。
- **后续**：待复核。

### 旧 ISSUE-039 P010 warp 当前帧采样使用了前向流当作后向流

- **meta_type / phase**：缺陷（P-5 引入；独立审计发现，监督复核修复）/ P-5。
- **summary**：`rtx_nvof_warp_p010` 当前帧采样为 `x1 = x - (1-alpha) * bx`（bx 按后向流语义），而调用点把 NVOFA 前向流（prev→curr）同时传入 fwd/bwd；正确公式为 `x1 = x + (1-alpha) * d`。
- **impact / root_cause**：默认 vsr-first 的 10 位转码与播放插帧在运动画面下出现双重影像/拖影，均匀平面用例无法发现；元根因：内核以“后向流”接口表达双向 warp，而 NVOFA 只产生前向流，`p010_pack.cu`、`.ptx` 与运行期内联 PTX 三份副本并存加剧漂移。
- **solutions_tried（当时）**：修正内联 PTX（`sub`→`add` 两处）与 `.cu` 源，注释记录单流双向采样约定；24→60 转码位移轨迹对照 FG-first（平均差 0.04 源帧，最大 0.4）。确定性自动化判据受 NVOFA 硬件流估计限制，未成立并已登记。状态：已修复（人工轨迹验证）。
- **后续**：`docs/phase14/20_CineRTX Phase 14 深度代码审查报告.md:323,947` 确认不应再当作当前缺陷；待复核回归用例。

### 旧 ISSUE-040 Shot-GOP temporal hints 的 ABI 映射反相

- **meta_type / phase**：缺陷（P-4 引入；独立审计发现，监督复核修复）/ P-4。
- **summary**：ABI v8 约定 `temporal_hints: 0 = 保留, 1 = 丢弃`，桥接实现为 `disable_temporal_hints = temporal_hints == 0`，导致镜头组内丢弃时域提示、组首保留。
- **impact / root_cause**：Shot-GOP 核心功能反向生效：组内光流失去时域一致性，切镜首帧沿用上一镜头历史；布尔极性在三层（核心策略、ABI 注释、桥接映射）各写一次，无单一来源。
- **solutions_tried（当时）**：桥接映射改为 `temporal_hints != 0`；ABI 注释保持权威定义。既有策略用例只验证核心表达式，无法覆盖桥接映射（已登记为残余）。状态：已修复。
- **后续**：待复核桥接级回归。

### 旧 ISSUE-041 NVOFA 初始化/执行失败时静默回退零流场混合

- **meta_type / phase**：缺陷（历史遗留，违反 SPEC §3.3/§4.5；独立审计发现，监督复核修复）/ Phase 14（P-3 播放链）。
- **summary**：`rtx_ngx_bridge_interpolate_nv12` 在 `nvofInit` 或 `nvOFExecute` 失败后继续以零流场做 alpha 混合并返回成功，`frames_interpolated` 照常累加。
- **impact / root_cause**：真实故障被掩盖，报告指标失真；与同文件 P010 路径（失败即报错）不一致；旧实现以“画面仍可呈现”为由吞掉失败。
- **solutions_tried（当时）**：两条路径改为写入 `bridge->error` 并返回 `RTX_ERR_NGX`；上层按既有契约以源帧呈现并计入 FRUC 失败；`nvofInit` 失败路径统一 `nvofRelease`。状态：已修复。
- **后续**：待复核。

### 旧 ISSUE-042 TrueHDR 单实例的跨播放会话拆卸竞态

- **meta_type / phase**：缺陷（F-2 异步回收引入；独立审计发现，监督复核修复）/ F-2 / P-3。
- **summary**：`stopPlaybackSession` 把旧流水线交给后台回收线程后立即返回，`startPlaybackSession` 随即创建新桥接；NGX 每进程只允许一个 TrueHDR 实例，旧实例未销毁时新实例创建失败。
- **impact / root_cause**：快速停止再播放（尤其错误停止后重播）时新 TrueHDR 创建失败，播放报 “TrueHDR bridge build failed”；异步拆卸与同步创建之间缺少确定同步点。
- **solutions_tried（当时）**：`startPlaybackSession` 在创建新流水线前 join 回收线程（有界等待，仅重播路径）。状态：已修复。
- **后续**：与现行 ISSUE-029、ISSUE-030 的 TrueHDR 单实例约束相关；待复核。

### 旧 ISSUE-043 WebUI 的 18 语种切换未接线

- **meta_type / phase**：缺陷（I-4 交付不完整；独立审计发现，监督复核修复）/ I-4。
- **summary**：`webui/app.js` 只把 `en`/`zh` 装入 `I18N`，语言按钮只在两种语言间循环；`ui.lang` 为其他语种时 `tr()` 无回退，整页文本为空。
- **impact / root_cause**：文档宣称的“WebUI 在全部语种间循环”不成立；一次错误持久化即导致界面空白。前端词表构造写死两语种，与引擎 schema 导出的 18 键脱节。
- **solutions_tried（当时）**：`I18N` 直接装载 schema 导出的全部语种；`tr()` 缺词条时回退英文词表（仍为 schema 数据，不引入静态文案）；`node --check` 通过。状态：已修复。
- **后续**：现行 `docs/SPEC.md` §5.2 已把 WebUI 主题与播放器挡位写入契约；待复核浏览器实播。

### 旧 ISSUE-044 WebUI 直播边沿交付半写 fMP4 分片：解码错误、彩噪与崩坏块

- **meta_type / phase**：缺陷（D-3/P-3c 引入；负责人实测发现，监督者定位并修复）/ D-3 / P-3c。
- **summary**：WebUI 播放器以 `/api/media` 提供仍在写入的分片 MP4；服务端按当前文件长度给 Range，浏览器读到写了一半的 `moof`/`mdat`，AV1 解码报 “Invalid OBU length … remaining in fragment”，画面出现彩噪与崩坏灰色块。
- **impact / root_cause**：WebUI 播放器画面损坏，短片段或追帧落后时最明显；元根因：直播文件没有“完整分片边界”概念，读端直接信任文件长度，写入端与读取端只有文件大小这一个非原子同步信号。
- **solutions_tried（当时）**：`serveMedia` 在播放期间按顶层 box 解析，只暴露到最后一个完整 `mdat` 结尾（`completeBoxBoundary`，不缓存）；播放结束后按完整文件提供。修复前 4/4 快照解码报错，修复后 4/4 零错误；浏览器内解码无法在本机 Chrome 复现验证（环境），留 `[OWNER-TEST]`。状态：代码修复，浏览器验证待负责人。
- **后续**：现行 WebUI 已改为 C++ 内嵌服务（`src/web/webui_server.cpp`），该媒体边界的最终形态待复核。

### 旧 ISSUE-045 GUI 播放器擅自新增播完自动循环

- **meta_type / phase**：用户否决（未获批准的额外功能）/ P-3b / 播放。
- **summary**：为缓解“播放几秒后卡住”的观感，在 `WM_TIMER` 中私自加入 EOF 自动重播；用户明确否决。
- **impact / root_cause**：已撤回，GUI 行为恢复原状；把“短片播完即停”当成缺陷处理，未先与用户确认预期就改动产品行为。
- **solutions_tried（当时）**：还原 `src/gui/rtx_gui.cpp` 的 `WM_TIMER` 逻辑；是否循环播放由用户决定。状态：已撤回。
- **后续**：当前同号条目不同义。


