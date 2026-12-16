# P-3c WebUI 播放改造设计

> 撰写：主管。转交：执行者。依据：[10 号编排文档](./10_CineRTX_SuperPower执行编排文档.md) P-3c；SPEC §5.2。
> 施工前提：负责人勾选 §6 批准项。批准前不得开工。

## 0 修订说明

原内联设计引用的 `player_interp`、`player_vsr_quality`、`player_peak_nits` 键与 `webui/server.py:978-1004` 已过时。现行契约为 schema 驱动，本文以现行代码为准。

## 1 现状（已核对）

| 位置 | 现状 |
|---|---|
| [playback_enhance.cpp](../../src/core/playback_enhance.cpp) 第 157–180 行 `exportPlayerSchemaJson` | `player.params` 含 `vsrScale`、`vsrQuality`、`truehdr`、`interp`、`interpFactor`、`peakNits`、`targetFps`、`rifeEngine` |
| [server.py](../../webui/server.py) 第 973–999 行 `player_command` | 将 schema 中全部键转为 CLI 旗标。请求中未知键返回 400 |
| [server.py](../../webui/server.py) 第 1092 行 `_player_frame` 与第 1231 行 `/api/player/frame` | BMP 轮询取帧 |

## 2 目标

- WebUI 播放**仅控制插帧**：`interp`、`interpFactor`、`rifeEngine`。
- VSR 与 TrueHDR 不由引擎在 WebUI 播放中执行，由 Chrome 负责（SPEC §5.2）。
- 画面通路：插帧结果以分片 MP4 实时写入 `%TEMP%`，经 `/api/media`（HTTP 206）由 Chrome `<video>` 播放。

## 3 挡位契约

1. `exportPlayerSchemaJson` 删除 `vsrScale`、`vsrQuality`、`truehdr`、`peakNits` 四项。该 schema 仅 WebUI 消费（`/api/schema`），CLI 旗标本身保持不变。
2. `player_command` 固定附加 `--player-vsr-scale off --player-truehdr off`。引擎 `--play` 默认值不得在 WebUI 播放中启用 VSR 或 TrueHDR（负责人 D-3 决断：`--play` 默认即全屏 2160@60 + TrueHDR，WebUI 必须显式关闭）。
3. 保留 schema 外键的显式 400 拒绝（现有 `unknown player gears`，server.py 第 983 行）。
4. 手动插帧时引擎自动关闭自动挡位（[main.cpp](../../src/cli/main.cpp) 第 86 行注释语义），因此 WebUI 不发送 `targetFps`。WebUI 不提供自动目标帧率模式（见 §6 待批准 4）。

## 4 画面通路与生命周期

- 引擎输出：`--play` 写分片 MP4（`empty_moov` + `frag_keyframe`）到 `%TEMP%`。输出旗标名见 §6 待批准 1。
- 播放：Chrome `<video src="/api/media?...">`。追帧落后时跃至直播边缘（见 §6 待批准 3）。
- 删除：`_player_frame`、`/api/player/frame`、`PLAYER_PREVIEW_NAME` 及 BMP 轮询。
- 失败态沿用 `player_status()` 的 `running`、`exitCode`、stderr 尾。
- 停止或重启时删除临时分片文件（生成物边界）。
- 前端与 `state.json` 删除 VSR 与 TrueHDR 相关控件与字段。

## 5 施工顺序（批准后）

| 步 | 内容 |
|---|---|
| S1 | schema 与参数白名单；删除前端 VSR 与 TrueHDR 控件 |
| S2 | 引擎 fMP4 播放输出 |
| S3 | 媒体路由与 `<video>` 接入；删除 BMP 轮询 |
| S4 | 回归：`build.bat`；`player_command` 用例；浏览器实测（`[OWNER-TEST]`，交互桌面） |

## 6 验收与待批准

自动化验收：

- `player_command` 对 `vsrScale`、`truehdr`、`peakNits` 键返回 400。
- 固定旗标 `--player-vsr-scale off --player-truehdr off` 必然附加。
- 分片 MP4 可被 ffprobe 解析，编码器与像素格式与源一致。
- `build.bat` 全绿；`AuditTypes` ≤ 35；不新增脚本。

待裁定项的决定（监督者，owner 授权，采纳全部 ★ 推荐）：

1. 引擎输出旗标：`--play-output`。
2. 媒体路由：复用 `/api/media`，仅允许 `%TEMP%` 播放文件。
3. 追帧策略：落后跃至直播边缘。
4. WebUI 不提供自动目标帧率，仅手动插帧。

- [x] 负责人审阅批准本设计（监督者代批，owner 授权：2026-12-14）
