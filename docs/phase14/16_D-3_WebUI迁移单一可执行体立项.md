# D-3 WebUI 迁移为单一 C++ 可执行体立项

> 撰写：主管。转交：执行者。依据：[10 号编排文档](./10_CineRTX_SuperPower执行编排文档.md) D-3；SPEC §2.1、§3.1。
> 施工前提：负责人勾选 §7 批准项。批准前不得开工。
> 依赖：P-3c（[15 号设计](./15_P-3c_WebUI播放改造设计.md)）。

## 1 目标

将 [server.py](../../webui/server.py) 的 HTTP/SSE 桥与静态资源服务迁入 `CineRTX.exe`（新增 `--webui` 模式）。删除 Python 服务及其运行时依赖。

WebUI 前端（`index.html`、`app.js`、`app.css`）保持现状，由同一词条与 schema 契约驱动。

## 2 现有接口清单（迁移目标）

| 路由 | 说明 |
|---|---|
| `/`、`/index.html`、`/app.js`、`/app.css`、`/state.json` | 静态资源 |
| `GET/PUT /api/state` | 状态文档 |
| `/api/schema` | 参数 schema |
| `/api/probe` | 媒体探测 |
| `/api/job` | 作业提交 |
| `/api/events`（SSE） | 事件流 |
| `/api/fs` | 文件系统浏览（只读） |
| `/api/media`（206） | 媒体流（只读） |
| `/api/player/*` | P-3c 改造后仅插帧 + 媒体 |

## 3 架构

- 位置：L4 交互层，`src/web/` 子模块。
- 服务：单进程内嵌。默认仅监听 `127.0.0.1:8787`，`--webui-port` 可选。
- Winsock：`ws2_32.dll` 一律经 `sys_dynload` 动态解析。主 EXE 静态 IAT 保持 `kernel32` + API set 不变（AuditImports 红线）。
- 线程模型：1 个 accept 线程，每连接一个 `std::jthread`。
- 状态：沿用现有 JSON 扫描器与原子写。
- 静态资源：CMake 构建期生成并编入 `.rdata`，与 i18n 目录生成同型。
- SSE：事件队列 + 条件变量。
- 作业与播放：直接调用进程内 `EncoderJobQueue` / `MediaPlaybackSession`，不再 `subprocess` 拉起引擎。`--session-stdio` 保留为 CLI 协议。

## 4 类型预算

- 不新增具名类型。服务状态以 `src/web/` 内匿名命名空间中的自由函数与模块级状态承载，socket 以原生句柄、线程以 `std::vector<std::jthread>` 管理，事件队列用 `std::pair`/`std::deque` 等既有类型组合。
- 理由：owner 决断 Q9 = A（"既然能用 pair 实现, 就说明用不上具名 struct"）；`AuditTypes` 保持 34/35，不占满上限。
- 决定（监督者，owner 授权）：采纳本立项，不占用 35/35 名额。

## 5 安全与边界

- 仅回环绑定。
- 无认证，与现状一致。公网暴露自担。
- `/api/fs`、`/api/media` 只读。
- 所有权不变：浏览器拥有 `ui`、`profile`、`engine`；服务端独占 `queue`、`runtime`。

## 6 施工阶段（批准后）

| 步 | 内容 |
|---|---|
| S1 | Winsock + HTTP 静态资源 |
| S2 | state 与 schema API |
| S3 | SSE 事件流 |
| S4 | 进程内作业调度 |
| S5 | 播放面板（依赖 P-3c） |
| S6 | 删除 `webui/server.py`；迁移 `state.json` 所有权 |
| S7 | 浏览器回归（`[OWNER-TEST]`） |

## 7 验收与批准

- 浏览器三工作区（Encoder、Player、NLE）可用，行为与 Python 桥一致。
- `webui/server.py` 已删除。
- AuditImports PASS（`ws2_32` 零静态导入）。
- `AuditTypes` ≤ 35。
- 全量用例通过。
- 无新增脚本文件。

- [x] 负责人审阅批准本立项（监督者代批，owner 授权：2026-12-14，"你是专家, 你认为行就行"）
