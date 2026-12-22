# CineRTX WebUI (`v0.5.0`)

> 项目级长期规则见 [docs/SPEC.md](../docs/SPEC.md)。本文件记录 WebUI 的具体接口和状态；Phase 14 的 locale 接线契约（已移出工作区，见 git 提交 `a434e14` 的 `docs/phase14/06`），当前任务状态见 [TODO.md](../docs/TODO.md)。

浏览器端的专业转码控制台，与统一单入口 `CineRTX.exe`（Win32 原生 GUI / 无头 CLI 一体化单 EXE，物理静态 IAT 仅 `kernel32.dll` 1 项）并存的前端形态，面向远程与无桌面算力节点场景。

## 文件边界

**WebUI 本体 = 恰好 4 个文件**（本目录下的其他文件都是后端适配器或文档/测试，不属于 WebUI 本体）：

| 文件 | 角色 |
| --- | --- |
| `index.html` | 唯一界面文档；每个控件用 `data-bind` 声明状态路径、`data-i18n` 声明词条 |
| `app.js` | 唯一脚本：响应式 store + 双向绑定引擎 + SSE 客户端；Phase 14 的 schema 词条接线按 git 提交 `a434e14` 中的 `docs/phase14/06`（已移出工作区）和 [TODO.md](../docs/TODO.md) 推进 |
| `app.css` | 唯一样式：暗色专业工作站主题（色板对齐原生 GUI 的碳黑 `#121212` 与 NVIDIA Signature Green `#76B900`） |
| `state.json` | **前端状态持久化层** = 单一 JSON 状态文档（SSOT），UI 与它 1:1 双向绑定 |

**服务端（非 WebUI 本体）**：自 D-3 起，HTTP/SSE 桥与静态资源服务由 `CineRTX.exe --webui` 提供（`src/web/webui_server.cpp`），原 `webui/server.py` 已删除。前端与后端的全部通信仍是它承载的 JSON；前端对引擎底层零知识。

## 运行时依赖与授权规则

- **运行时依赖**：单 EXE `CineRTX.exe`（`--webui` 模式）与系统临时目录；无 Python、无第三方包。Winsock `ws2_32.dll` 经 `sys_dynload` 动态解析，主 EXE 静态 IAT 保持 `kernel32.dll` + 1 个 STL API Set。
- **启动**：`CineRTX.exe --webui [--webui-port 8787] [--webui-state <state.json>]`；状态文档默认 `webui/state.json`。
- **授权规则**：服务面向本机用户，默认只监听回环地址 `127.0.0.1:8787`（`--webui-port` 可改；监听地址固定为回环，不提供对外监听选项）；不提供认证或 TLS，不得作为公网服务；路由只服务自身静态资源、状态文档、进程内作业/播放与白名单媒体，不代理任意 URL；`/api/fs` 与 `/api/media` 为只读访问；浏览器只拥有 `ui/profile/engine` 区段，`queue/runtime` 由服务端独占（见下文所有权）。
- **请求来源边界**：所有请求的 `Host` 必须是回环名（`127.0.0.1` / `localhost` / `[::1]`，端口任意），否则 403（阻断 DNS rebinding）；`PUT`/`POST` 另校验 `Origin` 与 `Sec-Fetch-Site`（浏览器提供时），跨站请求 403。
- **资源边界**：每个接受的客户端连接设 5 s 接收超时（`SO_RCVTIMEO`），慢速或半开连接由既有 400 错误路径关闭，`/api/events` 长连接的 SSE 写不受影响；同时存活的连接线程上限 64，超限连接直接得到 503 并关闭，不再新开线程。
- **媒体边界**：`/api/media` 只提供 `%TEMP%` 下的播放器输出，以及**本进程内由真实动作打开过的路径**（播放器启动、作业入队/启动/重启恢复、前端经 `/api/media/authorize` 登记的选文件）。浏览器可写的状态文档不是白名单来源，`profile.input`/`player.input` 本身不会授权任何文件。
- **脚本边界**：`webui/server.py` 已随 D-3 删除；现行脚本白名单仍为 `build.bat`、`cmake/*.cmake`、`webui/app.js`（SPEC §2.1）。
## 运行

```powershell
# 内嵌 WebUI（默认 127.0.0.1:8787，状态文档 webui/state.json）
./CineRTX.exe --webui
# 指定端口与状态文档
./CineRTX.exe --webui --webui-port 8790 --webui-state webui/state.json
```

服务启动时读取引擎自身的 schema（`params`/`i18n`/`player`/`pipeline`/`presets`）。`presets` 是 GUI 与 WebUI 共用的统一预设表（见 SPEC §5.2）。运行会改写状态文档，`webui/state.json` 的运行期改动不得提交（见 [SPEC §6](../docs/SPEC.md)）。

浏览器打开 `http://127.0.0.1:8787/`。

## 主题

顶栏“主题”下拉提供四套配色：`graphite`（默认）、`cinema`、`daylight`、`midnight`。选择写入 `localStorage` 键 `cinertx.webui.theme`，由 `<html data-theme>` 生效；颜色令牌位于 `app.css` 的 `:root[data-theme]` 各块。

## JSON 通信契约（前端 ↔ 桥）

| 路由 | 方向 | 载荷 | 说明 |
| --- | --- | --- | --- |
| `GET /api/state` | 拉取 | 完整状态文档（`ui/profile/engine/queue/player/nle` + 服务器所有的 `runtime`） | 页面初始化与状态轮询 |
| `PUT /api/state` | 持久化 | `{ui, profile, engine}` | 服务端校验各 section 的类型（对象/数组）后原子写盘；字段范围与枚举由前端控件约束、最终由引擎校验；`queue/runtime` 由服务端独占，消除双写竞态 |
| `GET /api/schema` | 查询 | 20 项参数元数据与取值范围 | C++ SSOT 参数契约反射 |
| `POST /api/probe` | 动作 | 执行 `--probe --json`，原生 JSON 原样入库 `runtime.probe` | 媒体探针探测元数据与流结构 |
| `POST /api/job` | 动作 | `{action: "enqueue"\|"remove"\|"clear"\|"retry"\|"move"\|"start"\|"cancel"}` | 7 类动作全生命周期队列调度引擎 |
| `GET /api/events` | 订阅 | SSE；每个事件都是一个 JSON 文档：`hello` / `runtime`（进度、报告、日志，≤4Hz）/ `state-file`（服务端写盘后推送最新状态） | 实时遥测事件流 |
| `GET /api/fs?path=` | 浏览 | 通用 JSON 目录列表（路径选择弹窗） | 服务端跨盘符目录树浏览 |
| `GET /api/media` | 媒体 | HTTP 206 断点续传视频流 | 白名单：`%TEMP%` 播放输出与本进程真实动作打开过的路径（见“媒体边界”） |
| `POST /api/media/authorize` | 动作 | `{path}` | 前端选文件后登记该路径供 `/api/media` 读取；仅回环同源请求 |
| `POST /api/player/start` | 动作 | 播放器挡位参数（`interp`、`interpFactor`、`rifeEngine`）；非法值或已移除键返回 400 | 启动插帧播放；VSR/TrueHDR 由 Chrome RTX 承担 |
| `GET /api/player/status` | 拉取 | 运行状态、生效挡位与 `previewAvailable` | 播放器 OSD 与引擎状态 |
| `POST /api/player/stop` | 动作 | 无 | 停止增强播放引擎 |

## 状态文档与所有权

```
state.json
├── version  文档版本
├── ui       浏览器所有（语言/自动命名/日志显隐）
├── engine   浏览器所有（引擎路径/工作目录）
├── profile  浏览器所有（转码参数矩阵，对齐 HwTranscodeOptions）
├── queue    服务器所有（异构任务排队列表，前端只通过 /api/job 驱动变更）
├── player / nle 前端所有（播放器对比与非线编时间轴工作区状态）
└── runtime  服务器所有（探针结果、活动作业、逐帧遥测、日志尾）
```

**双向绑定的三条通道**（全部以 JSON 为介质）：

1. **DOM → state → 磁盘**：控件 `input/change` → `setPath()` → 250ms 防抖 `PUT /api/state`；前端只回写自己拥有的区段（`version/ui/engine/profile/player/nle`），绝不回写服务端独占的 `queue` 与 `runtime`，杜绝双写竞态。
2. **磁盘 → state → DOM**：服务端在自身写盘后经 SSE `state-file` 广播最新状态 → 客户端应用 → 控件重渲染（无独立文件监视线程）；
3. **引擎 → state → DOM**：`runtime` 事件（≤4Hz 节流发布、≥1Hz 落盘）→ 合并进 `state.runtime` → 进度条/遥测/报告/日志自动更新。

## C++ 20 参数 SSOT 契约规范

CineRTX 全栈以 `include/rtx/param_schema.h` 的 `kParamDescriptors` 为单一真实信源（SSOT），参数元数据由源码 schema 导出。CPU 编码器及码控能力以当前实现和 SPEC 为准；阶段性参数快照不作为当前接口。

| 序号 | 参数名 (JSON `data-bind`) | CLI 映射 | 类型 | 默认值 | 允许取值 / 说明 |
| :---: | :--- | :--- | :---: | :---: | :--- |
| 1 | `input` | `--input` | string | `""` | 输入视频源文件路径 |
| 2 | `output` | `--output` | string | `""` | 输出文件路径（空则按 `_remaster_<codec>.mp4` 自动派生） |
| 3 | `codec` | `--codec` | enum | `"av1"` | `"av1"`, `"hevc"`；`"av1_cpu"` |
| 4 | `preset` | `--preset` | int | `5` | NVENC `1..7` (`P1..P7`) / SVT-AV1 `0..13` |
| 5 | `rateControl` | `--rate-control` | enum | `"cq"` | `"cq"`, `"vbr"`, `"cbr"`, `"qp"`；`"crf"` *(Roadmap / 规划路线)* |
| 6 | `bitrateKbps` | `--bitrate` | int | `0` | `0..200000` kbps（`0` 为自动） |
| 7 | `qp` | `--qp` | int | `22` | `0..63`（CQ / QP ≤51，CRF（av1_cpu）≤63） |
| 8 | `resolution` | `--resolution` | enum | `"4k"` | `"4k"`, `"2k"`, `"fhd"`, `"native"` |
| 9 | `geometry` | `--pillarbox` | enum | `"auto"` | `"auto"`, `"pillarbox"` |
| 10 | `vsrEnabled` | `--no-vsr` | bool | `true` | 是否启用 RTX VSR 超分辨率 |
| 11 | `vsrQuality` | `--vsr-quality` | int | `4` | `1..4`（默认 Level 4 Ultra） |
| 12 | `peakNits` | `--peak-nits` | int | `1000` | `400..4000` nits（TrueHDR 峰值亮度） |
| 13 | `fpsMode` | `--target-fps` | enum | `"60-nvofa"` | JSON/Profile 取值：`"original"`, `"60-nvofa"`, `"120-nvofa"`, `"60-rife"`, `"120-rife"`；CLI `--target-fps` 只接受字面值 `original`、`60`、`120`（严格枚举，拒绝 `24`/`30`/`60.0`） |
| 14 | `pipelineOrder` | `--pipeline-order` | enum | `"vsr-first"` | `"vsr-first"`（默认，先超分后补帧）, `"fg-first"`（先补帧后超分） |
| 15 | `rifeEngine` | `--rife-engine` | string | `""` | RIFE TensorRT `.engine` 模型路径 |
| 16 | `copyAudio` | `--no-audio` | bool | `true` | 音轨与内挂字幕无损直通 |
| 17 | `hdr10plus` | `--hdr10plus` | bool | `false` | SMPTE ST 2094-40 动态元数据注入 |
| 18 | `lut` | `--lut` | string | `""` | `.cube` 3D LUT 调色文件路径 |
| 19 | `gpu` | `--gpu` | int | `0` | `0..15`（CUDA/NVENC 设备序号） |
| 20 | `frames` | `--frames` | int | `0` | `0..100000000`（帧数上限，`0` 为全片） |

## CPU / GPU 双轨编码架构与管线拓扑

1. **GPU 硬件编码轨道 (NVENC)**：
   - 编码器：`av1`, `hevc`；
   - 码控模式：解锁 `RTX_RC_CQ`（0=CBR, 1=VBR, 2=QP, 3=CQ），实现广播级感知恒定质量；
   - 显存全零拷贝闭环：NVDEC 解码 -> D3D12/CUDA Interop -> NGX VSR / RIFE 帧生成 -> NVENC 硬件编码，全程驻留显存。

2. **CPU 广播级编码轨道 (SVT-AV1)**：
   - 编码器：`av1_cpu` (SVT-AV1)；
   - 码控模式：原生支持 `crf` 恒定质量因子与 `qp`；
   - 异步双锁页回传流水线：通过 2 槽位 `PinnedP010RingBuffer` 锁页内存，在 GPU 渲染后通过 `cuMemcpyDtoHAsync_v2` 异步拷贝至系统内存；
   - 原生 HDR10+ 注入：每帧调用 `av_frame_remove_side_data` 清理旧元数据，并注入合规的 `AV_FRAME_DATA_DYNAMIC_HDR_PLUS` SEI 载荷。

3. **`vsr-first` / `fg-first` 双拓扑（以现行实现为准）**：
   - `fg-first`：`Decode → ShotGroup → 插帧（源分辨率 NV12）→ NGX VSR/TrueHDR → Encode`；
   - `vsr-first`：`Decode → NGX VSR/TrueHDR（P010 输出分辨率）→ NVOFA 10 位插值（输出分辨率）→ Encode`；
   - RIFE 始终在源分辨率按 `fg-first` 执行（请求顺序对其不生效，引擎日志记录有效拓扑）；硬切时重置 NGX 时域并禁止跨镜插值。

## 常驻流通信机制 (`--session-stdio`)

`--session-stdio` 保留为 CLI 协议（WebUI 不再经由它调度引擎，而是进程内调用）：
- 采用多行 JSON Lines (JSONL) 标准输入/输出流通信；
- 每次分发任务向 stdin 写入单行标准 JSON 字典；
- 引擎内部循环监听并执行转码，零跨进程反复冷启动及显存上下文重建开销；
- 逐帧以 `[Transcode] {"frame":..., "pct":..., "fps":...}` 行推回，实现亚秒级遥测流式响应。
