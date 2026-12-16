# 给 OpenCode Agent 的协助任务单：P-3 跨端契约只读审阅与文档清点

## 0. 约束（必须遵守）

- 只读分析。禁止修改仓库内任何文件，禁止 `git add` / `git commit` / `git push` / `git checkout` / `git reset`。
- 不要重新编译或运行 `CineRTX.exe`、`webui/server.py`。
- 仓库路径：`[REDACTED_PATH]`
- 任务只需要读文件与搜索。遇到不确定处写入报告的"待确认"一节，不要臆测。
- 报告写到：`[REDACTED_PATH]`
- 报告用中文，结构化（表格 + 层级列表）。每条结论附 `路径:行号`。

## 1. 背景

项目 CineRTX 是 Windows C++ GPU 播放/转码引擎，三端为 Win32 GUI、CLI、WebUI（Python 本地服务 + 原生 JS）。
当前在做 P-3（播放器增强：VSR 超分、RTX TrueHDR、光流法/RIFE 插帧的挡位）。

规约来源（以此为准，不以代码为准）：
- `docs/SPEC.md` §3.3（P-3 挡位规则、目标帧率、RIFE 按画幅默认引擎、时域重置）
- `docs/SPEC.md` §5.2（WebUI 只需插帧，VSR/TrueHDR 由 Chrome 处理）
- `docs/TODO.md`（P-3a 至 P-3e 待办）

## 2. 任务 A：跨端契约一致性审阅（只读）

目标：检查三端对同一份增强契约的理解是否一致。

涉及文件：
- 共享契约：`include/rtx/playback_enhance.h`、`src/core/playback_enhance.cpp`
- 管线：`include/rtx/playback_pipeline.h`、`src/core/playback_pipeline.cpp`
- Win32：`src/gui/workstation_canvas.cpp`（`collectPlayerEnhancement`、`onPlayerGearChanged`、`startPlaybackSession`、`togglePlayback`）、`src/gui/rtx_gui.cpp`（`GearSlot`、gear 的 WM_COMMAND 处理）、`src/gui/workstation_canvas.h`
- CLI：`src/cli/playback_cli.cpp`、`src/cli/main.cpp`
- WebUI：`webui/server.py`（`/api/player/*` 路由）、`webui/app.js`、`webui/index.html`
- 参数 schema：`src/core/param_schema.cpp`（`player` 段导出）

逐项核对并填表：

| 检查项 | 规约出处 | Win32 | CLI | WebUI | 结论（一致/不一致/缺失） |
|---|---|---|---|---|---|
| VSR 超分倍率挡位（scale） | SPEC §3.3 | | | | |
| VSR 质量挡位（quality） | SPEC §3.3 | | | | |
| TrueHDR 开关取值 | SPEC §3.3 | | | | |
| 插帧方式（光流 NVOFA / RIFE）与倍率 | SPEC §3.3 | | | | |
| 插帧倍率 factor 的取值范围与默认值 | SPEC §3.3 | | | | |
| `player_target_fps` 默认 60，手动挡位时为 N/A | SPEC §3.3 | | | | |
| RIFE 默认引擎按画幅（宽/竖/方）选择 | SPEC §3.3（P-3d 待实现） | | | | |
| WebUI 仅暴露插帧，不暴露 VSR/TrueHDR | SPEC §5.2 | | | | |
| 增强 token 的解析与默认值是否在三端重复实现 | 无（审查重复） | | | | |

另外请列出：
- 任何在代码中出现、但 SPEC 未定义的挡位或字段。
- 任何 SPEC 已定义、但三端某端缺失的字段。

## 3. 任务 B：docs 历史材料与引用清点（只读）

背景：另一位 Agent 正在删除 `docs/phase*` 与 `docs/archive/*`，并新增了 `docs/HISTORY_SUMMARY.md`。
请回答：

1. 在 `CMakeLists.txt`、`cmake/*.cmake`、`src/**`、`include/**`、`webui/**`、`docs/SPEC.md`、`docs/TODO.md`、`docs/ISSUES.md`、`docs/readme/**`、`README.md` 中，搜索对 `docs/phase`、`docs/archive`、`phase1`~`phase14` 路径的引用，列出 `路径:行号 | 引用文本 | 是否会因删除而失效`。
2. 对 `docs/SPEC.md`、`docs/TODO.md`、`docs/ISSUES.md` 中的文件引用做同样检查。
3. 输出一份"删除后需要修复的引用清单"，不做修改。

## 4. 报告格式

报告文件结构：

```
# P-3 跨端审阅与文档清点报告
## 0. 执行概况（读了哪些文件、有无跳过）
## 1. 任务 A 结果（表格 + 不一致清单）
## 2. 任务 B 结果（引用清单）
## 3. 待确认（无法从仓库判断的问题）
```

完成后只需回复一句："报告已写入 <报告路径>"。
