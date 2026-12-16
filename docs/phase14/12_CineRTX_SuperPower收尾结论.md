# CineRTX SuperPower 收尾结论（监督复核 · 最终）

> 性质：项目总工程师对整个 SuperPower 交付（10/11 号编排与执行、13/18 两轮独立审计、17 号返工报告）
> 的独立复核与最终收口。
> 证据分级遵循 SPEC §6：静态核对 / 自动化通过 / 指定硬件实测分别陈述。
> 本机（指定硬件：RTX 5060 Laptop，交互桌面会话）实测于 2026-12-14 与 2026-12-15 两轮完成。
> 独立审计原文见 13 号（第一轮）与 18 号（第二轮），修复报告见 19 号。

## 1. 总体结论

| 项目 | 结论 |
|---|---|
| 编排文档任务 | 负责人验收后由执行者返工：Wave 7（A-1…A-6）+ P-13 / P-3c / D-3 三份 DECISION 设计获批并施工；执行者项全部完成 |
| 全量自动化 | **通过：190 用例 / 0 失败**（本机 `rtx_tests.exe` 全量，2026-12-15）。**监督者验收更正（2026-12-16）**：返工后独立 `build.bat` 运行为 191 用例，其中 RIFE 两项（`rife_four_phase_monotonic_progression`、`rife_fp16_roundtrip_and_cache_progression`）为已登记的 G-4 顺序相关抖动，单跑通过；以最新构建输出为准，不沿用旧计数 |
| 过滤用例 | `--filter playback` **22/0**；`--filter gui` **21/0**（交互桌面）；`--filter shim` 10/0；`--filter i18n` 3/0 |
| 静态门禁 | **全部 PASS**：AuditSpdx、AuditTypes 34/35、AuditSloc Core 15420/23000（79 文件）、AuditPrivacy 0/221、ContractGuard、AuditImports（1/1 物理 DLL = kernel32.dll + 1 STL API Set） |
| 执行接口 | `--filter pipeline` 8/0（P-13 卡片模型）；`--filter webui_server` 1/0 |
| 真实转码 | vsr-first 与 fg-first 各 25 解码 / 59 编码 / 53 插帧 / 0 FRUC 失败（320×240→3840×2160 AV1 10-bit，可再解码） |
| 真实播放 | 10 位 PQ 源 145 呈现 / 72 插帧 / 0 失败；自动挡位 4 s 285 呈现 / 190 插帧 / 0 失败 |
| 浏览器验收（本机实测） | WebUI 三工作区经真实鼠标事件切换；18 语种可循环（ar/de…均正常渲染，非空）；主题切换生效；0 个 JS 错误 |
| Win32 验收（本机实测） | 窗口 `CineRtxNativeGui` 全部控件枚举正常；真实鼠标点击切换工作区，屏幕内容随之变化 |
| 交付状态 | 代码与文档可交付；提交（D-f）与发布相关决策（D-e/D-g/D-h）仍待负责人 |

两轮独立审计的全部实质发现已处置：第一轮 1 阻断 / 6 重大（见 §2），第二轮 6 重大 / 若干次要（见 §3）。
不能复现或属既有接口设计的项如实登记（§4）。

## 2. 第一轮复核（13 号审计）发现并改正的缺陷

| 编号 | 缺陷 | 修复 |
|---|---|---|
| ISSUE-037 | vsr-first 插帧画面无效：源/目标 pitch 不同却共用一个 pitch；插帧缓冲被异步编码队列跨帧覆写 | 按源 pitch 惰性分配；写入前排空在途编码；y/uv pitch 不一致显式拒绝 |
| ISSUE-038 | 取消标志 `skip_current_requested_` 不复位 | 取消统一下发任务级标志，删除只写全局原子 |
| ISSUE-039 | P010 warp 以前向流充当后向流 | 内联 PTX 与 `.cu` 同步修正符号；位移轨迹对照 FG-first 平均差 0.04 源帧 |
| ISSUE-040 | Shot-GOP temporal hints 映射反相 | `== 0` 改为 `!= 0` |
| ISSUE-041 | NVOFA 失败静默回退零流场混合并报成功 | 失败写错误并返回 `RTX_ERR_NGX`；失败会话统一释放 |
| ISSUE-042 | TrueHDR 单实例跨会话拆卸竞态 | 重播前 join 回收线程 |
| ISSUE-043 | WebUI 仅装载 en/zh | 装载 schema 全部语种；缺词条回退英文词表 |
| ISSUE-044 | WebUI 直播边沿交付半写 fMP4 分片（解码错误、彩噪/崩坏块） | `/api/media` 在播放期间只暴露到最后一个完整 `mdat`；修复前 4/4 快照解码报错，修复后 4/4 零错误 |

## 3. 第二轮复核（18 号调查）与验收修复（19 号）

| 调查项 | 级别 | 处置 |
|---|---|---|
| F-01 WebUI 播放器到 EOF 不收敛、输出不收尾 | major | **已修**：等待循环接入 `PlaybackState::Ended`；新增 WebUI 回归用例（撤掉修复即失败） |
| F-02 重启丢 pending 作业（带引号原始 JSON 与裸值比较） | major | **已修**：`jsonStringOr` 解码后比较/使用；用例覆盖重启恢复 |
| F-03 `/api/media` 可读任意本地文件（信任可写 state）、无 Host/Origin 校验 | major | **已修**：Host/Origin/Sec-Fetch-Site 校验；进程内媒体白名单（真实动作登记 + `/api/media/authorize`）；README 同步 |
| F-04 Win32 播放预览几何 | major | **未复现**：环几何日志实测环恒等于 pack 帧（3840×2160 pitch 15360；1280×960 pitch 5120）；1280×720 BMP 逐行精确比对无行重叠（最大差 123，非零）。仅加 `writeBmp` 的 `pitch >= width*4` 越界守卫 |
| F-05 索引与工作树不一致 | major | **已修**：显式 `git add`，索引外仅剩 `AGENTS.md`（禁止提交）与 `third_party/ffmpeg`（行尾噪声） |
| F-06 文档数字与最终树不一致 | major | **已修**：本文 §5 以最终实测数统一；历史文档保留原文并注明其为时点快照 |
| F-07 `runtime.job.status=running` 残留 | minor | **已修**：启动时重置为 idle；用例断言 |
| F-08 P-13 两道门同义反复 | minor | **部分修**：`validateProfilePipeline` 增加可达的非法令牌拒绝并补用例；引擎侧计划比较结构性恒真（两序均可执行、RIFE 只记录不拒绝）已如实登记 |
| F-09 CI 冒烟在 `--version` 后提前退出 | minor | **已修**：改用 `cmd /c` 等待并设置退出码 |
| F-10 非法播放器挡位静默忽略 | minor | **未复现**：实测 `interp:"bogus"`、`interpFactor:"5"` 均返回 400 |
| F-13 `/api/job` profile 回退 | minor | **未复现**：`parseProfileFromJson` 已提取 `state.profile` |
| F-11 `--filter gui` 一次偶发失败 | info | 未复现（随后 6 次 21/0）；全量 190/0 |
| F-12 draft 译文阻断发布包 | info | 仅报告：负责人决定（D-e） |

## 4. 仍开放或有既有边界的事项

| 项 | 状态 |
|---|---|
| F-08 引擎侧拓扑比较 | 结构性恒真，保留为复检（非拒绝门）；非法令牌由 schema 枚举校验拦截 |
| P010 warp 方向的确定性用例 | 缺可注入流场的判据（NVOFA 硬件估计）；已由内容轨迹对照与均一平面精度用例覆盖其可测部分 |
| `.vs/build/evidence/*.log` 中的远端证据 | 不在交付树内，无法核验（未验证项） |
| `--target-fps` 接口（旧 M-07） | Wave 7 A-1 已改为严格枚举 `original/60/120` 并同步帮助文本 |
| D-e / D-g / D-h、D-f | 仅负责人可决 |
| 各项 `[OWNER-TEST]` | 仅负责人可勾（Win32 交互、HDR 目视、显示器峰值亮度等） |

## 5. 最终数字（以当前树实测）

| 指标 | 值 |
|---|---|
| 全量用例 | 190 运行 / 0 失败（此前两轮各 1 次既有 RIFE 顺序相关抖动，单跑通过）。**监督者更正（2026-12-16）**：返工后独立构建为 191 运行 / 0 失败（RIFE 顺序相关抖动已修复于 `tests/test_rife.cpp`，播放挡位用例等待预热 hold 后再断言） |
| `--filter playback` / `gui` / `shim` / `i18n` | 22/0；21/0；10/0；3/0 |
| i18n 词条 | 247 条 × 18 语种（234 final / 13 draft，草稿政策见 D-e） |
| Core Engine SLOC | 15420 / 23000（79 文件） |
| AuditTypes | 34/35 |
| AuditPrivacy | 0 违规 / 221 文件（含本文与 18/19 号） |
| 暂存索引相对 HEAD | 162 文件，+10263 / −6372（`git diff --cached --shortstat`） |

> 注：`HEAD` 为 `8df421f`，`origin/main` 为 `8dcf02f`（main 领先 33 个提交）。
> 10/11 号文档中的 180/0、22/0、256 词条、14613 SLOC、210 文件等为其记录时点的快照，已被最终树取代。

## 6. 交付物状态

- 未提交文件清单以 `git status` 为准；禁止提交 `AGENTS.md`、`third_party/ffmpeg` 的 LF/CRLF 噪声；`webui/state.json` 的运行期改动已还原（SPEC §6）。
- 本机全量日志、静态门禁结果与 UI 验收截图（`%TEMP%\opencode\*.png`）为本轮可复现证据；远端证据目录不在交付树内。
- 本轮未执行任何 `git commit` / `git push`（D-f 未授权）。
