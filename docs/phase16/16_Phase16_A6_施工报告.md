# Phase 16 A6 施工报告（R9 WebUI / R10 平台代码 / R11 nvcc 评估 / RIFE ONNX SHA256 上游核对）

- 基线：`a14991b`（tag `phase16-baseline`），工作树含 A1–A5 的未提交改动与未跟踪报告
- 环境：Windows / MSVC 14.51.36231（VS 2026 18.11.1）；CMake 4.3.1-msvc1；Ninja；本机无 CUDA Toolkit / nvcc / NVRTC
- 性质：残留核验 + 文献调研 + 1 处最小配置修复（`CMakeLists.txt`，+2 行）
- 日志目录：`.vs\phase16\`
- 本步不修改 `docs/SPEC.md`、`docs/TODO.md`、`docs/ISSUES.md`；需要的台账更新列于第 6 节与附录。

## 1. 目标

| 子项 | 任务要求 | 本步结果 |
|---|---|---|
| R9 | 核实 WebUI 已由 C++ 内嵌实现；列出 C++ 路由；审查 HTTP 实现；验证单 EXE；检查 Python 运行时残留；记录 SPEC §3.1/§5.2 与 TODO D-3 的规范漂移 | **完成核验**：`webui/server.py` 不存在，服务端为 `src/web/webui_server.{cpp,h}`；17 条路由已列（附录 A.2）；无 Python 运行时残留；单 EXE 由 AuditImports 1/1 证明；规范漂移 4 类（附录 A.3）。未改代码（低危稳健性意见见 A.5） |
| R10 | 对 `src/`、`include/`、`cmake/`、`tests/`、`CMakeLists.txt`、CI 检索 Linux/POSIX 残留；第三方不计 | **P-11 已完成**：0 条 CineRTX 自身平台残留命中；命中的 `posix` 提及均为 Windows 构建辅助或隐私正则（附录 B）。未改代码 |
| R11 | 纯文献与配置调研 nvcc：现行 PTX 构建方式、`enable_language(CUDA)` / `CUDAToolkit` 要求、与 MSVC 兼容性；一页对比表；明确标注未实测 | **文献调研完成，未在本机实测**（无 CUDA Toolkit，按要求不安装）。结论：本阶段不引入 nvcc；若引入，优先“工具链存在才启用”的自定义 `nvcc -ptx` 命令（附录 C） |
| RIFE ONNX | 计算本地缓存 ONNX 的 SHA256；尝试上游核对；核对通过且配置允许时可加 EXPECTED_HASH 校验（最小改动） | **核对通过**：本地缓存与 HuggingFace 上游 LFS 哈希一致（`6A31…A26B`，21,604,631 B）。发现并修复了既有哈希 pin 的**大小写比较缺陷**（`CMakeLists.txt:385-386`），修复前 pin 永远不匹配（附录 D） |

## 2. 改动文件列表

| 路径 | 行号（改后） | 改动 | 理由 |
|---|---|---|---|
| `CMakeLists.txt` | :385-386 | 新增 2 行：注释 + `string(TOLOWER "${_rife_onnx_sha256}" _rife_onnx_sha256)` | `file(SHA256)` 返回小写十六进制，而 `:384` 的 pin 是大写；CMake `STREQUAL` 区分大小写（本机实测），导致 `:391`、`:397`、`:414`、`:430` 的哈希校验永远失败——缓存永不被接受、下载永远被拒绝。归一化后 pin 才真正生效 |

本步自身 `git --no-pager diff -- CMakeLists.txt` 为 1 文件、+2/−0 行。工作树中的其余改动属于 A1–A5，不是本步改动。

## 3. 构建结果

| 命令 | 退出码 | 结果 | 日志 |
|---|---|---|---|
| `.\build.bat`（仓库根，pwsh 直接调用；修复前） | 0 | configure + Ninja 构建 + 全部静态审计 + 内置测试通过 | `.vs\phase16\A6_build.log` |
| `.\build.bat`（修复后） | 0 | 同上 | `.vs\phase16\A6_build2.log` |

构建期审计（摘自 `.vs\phase16\A6_build2.log`）：

```
-- [AuditPrivacy] PASS: 0 violations across 250 file(s) ([REDACTED_*] compliant).
--   result   : PASS            (SPDX and boundary audit; GPL=129 MIT=37)
-- [ContractGuard] PASS: Protected baseline symbols (lastBlockSad, isPreviewEnabled) intact.
-- [AuditTypes] OK: 34/35 named types, all uniquely justified (Wave 12.2 Std-First law)
-- [AuditGlobals] OK: 120 mutable global(s), all on documented boundary allowlist
-- [AuditImports] PASS (SINGLE-EXE): 1/1 physical DLL(s) = [kernel32.dll]; 1 STL API Set(s) = [api-ms-win-core-synch-l1-2-0.dll]
```

- 修复前后的差异：修复前 configure 打印 `Provisioning RIFE v4.25 ONNX weights …` 与 `Offline/CI host without RIFE ONNX mirror access`（缓存明明存在且哈希正确，仍被判为需要下载）；修复后两条消息均消失，缓存被哈希校验直接接受。这是 pin 生效的直接证据。
- 构建期另有既存命令参数警告 `cl : Command line warning D9025 : overriding '/O2' with '/O1'`（CineRTX 目标的小体积优化覆盖 RelWithDebInfo 的 /O2）。A5 构建日志中同样存在，与本步无关，未处理。

## 4. 测试结果

| 运行 | 总数 | 失败 | SKIP | 退出码 | 日志 |
|---|---|---|---|---|---|
| `build.bat` 内置 `rtx_tests.exe`（修复后） | 198 | 0 | 1 | 0 | `.vs\phase16\A6_build2.log` |
| 全量（无过滤），新鲜构建 `.vs\build\cmake\default\rtx_tests.exe` | 198 | 0 | 1 | 0 | `.vs\phase16\A6_tests_full.log` |
| 全量（无过滤），任务单指定 `.vs\build\cmake\windows-msvc-ninja\rtx_tests.exe` | 198 | 0 | 汇总行未计；日志含 2 条 `[RIFE-GATE-SKIP]` 标记 | 0 | `.vs\phase16\A6_tests_full_presetpath.log` |
| `--filter webui`（R9 参考） | 1 | 0 | 0 | 0 | `.vs\phase16\A6_tests_webui.log` |

- **基线对照 198/0/1：一致。** 唯一 SKIP 为 `rife_trt_throughput_dual_engine_gate`（无头主机无 4K RIFE 门控，日志内 2 条 `[RIFE-GATE-SKIP]`）；SKIP 不计失败，此处报告 SKIP 数 = 1。
- 关于任务单指定的 preset 路径：`build.bat` 并不使用 preset，而是直接 configure 到 `.vs/build/cmake/default`（日志：`Build files have been written to: …/default`）。`windows-msvc-ninja\rtx_tests.exe` 是 08:11 的较旧二进制（新鲜构建为 20:00，见文件时间戳），其汇总行格式也较旧（不打印 skipped 字段）。为满足任务单的字面要求仍运行了它：198/0，退出码 0。正式结论以新鲜二进制为准。
- 全量两次（新鲜 + 旧路径）均为 0 失败；A5 报告中记录过一次既有时序抖动，本步未复现。

## 5. AuditTypes / AuditGlobals 结果

改动前后独立实跑（`cmake -P`，退出码均为 0）：

```
改动前：-- [AuditTypes] OK: 34/35 named types, all uniquely justified (Wave 12.2 Std-First law)
改动前：-- [AuditGlobals] OK: 120 mutable global(s), all on documented boundary allowlist
改动后：-- [AuditTypes] OK: 34/35 named types, all uniquely justified (Wave 12.2 Std-First law)
改动后：-- [AuditGlobals] OK: 120 mutable global(s), all on documented boundary allowlist
```

- AuditTypes：34/35（≤34/35），未新增具名类型；AuditGlobals：120，未新增全局。
- 日志：`.vs\phase16\A6_audit_types.log`、`A6_audit_globals.log`（改动前）；`A6_audit_types_after.log`、`A6_audit_globals_after.log`（改动后）。

## 6. 未解决问题（含需负责人裁定项）

| 编号 | 问题 | 证据 | 需要谁做什么 |
|---|---|---|---|
| R9-1 | **规范漂移（SPEC）**：§3.1 仍称 WebUI = 浏览器前端 + 本地 Python 服务 `webui/server.py`（并称经 `--session-stdio` 调引擎）；§5.2 两处仍把 `webui/server.py` 当作现行 HTTP API 提供者 | `docs/SPEC.md:56-57,191,194`；`webui/README.md:18`；`src/web/webui_server.cpp:1772-1825` | 监督者更新 SPEC（本步按约束不得修改） |
| R9-2 | **规范漂移（SPEC §5.2 播放呈现）**：SPEC 称 WebUI 仍以 `/api/player/frame` 的 BMP 轮询（约 4 fps）呈现 | `docs/SPEC.md:197`；实际为 `GET /api/v1/stream/latest_frame.jpg`（`src/web/webui_server.cpp:1804-1806`；`webui/app.js:2373` 取 JPEG） | 监督者裁定并更新 SPEC |
| R9-3 | **台账漂移（TODO）**：D-3 仍“待立项”、D-1 仍“待开始”、P-3c 仍引用 `webui/server.py` 的 `player_command` | `docs/TODO.md:35,79,80`；`webui/server.py` 已不存在 | 监督者更新/关闭 TODO 条目 |
| R9-4 | **文档缺口（低）**：`webui/README.md` 的 JSON 契约表未列 `GET /state.json` 与 `GET /api/v1/stream/latest_frame.jpg` 两条现行路由 | `webui/README.md:45-60`；`src/web/webui_server.cpp:1779-1780,1804-1806` | 监督者决定是否补文档 |
| R9-5 | **HTTP 实现的低危稳健性**（非阻塞，未实测负载）：`readRequest` 无读超时，且每连接一个 `jthread` 且无上限，慢速/挂起客户端会占住线程（仅回环可达）；头部上限检查在 recv 前执行，实际可超限约 8 KiB；`Host` 头缺失时跳过回环校验（DNS rebinding 必带 Host，故防护仍有效）；`urlDecode` 把 `+` 解码为空格（前端用 `encodeURIComponent`，实际不受影响） | `src/web/webui_server.cpp:500-550,559-579,487-497,2107-2125` | 负责人决定是否立项加固（建议并入既有 WebUI 任务，非本阶段必须） |
| R10-1 | **台账漂移（TODO）**：P-11 仍“待开始”，而仓库已无 Linux 分支/作业 | `docs/TODO.md:48`；附录 B | 监督者关闭 P-11 |
| R11-1 | **nvcc 对比未实测**：本机无 CUDA Toolkit/NVRTC，SASS 与耗时对比无法进行；本机 MSVC 14.51（VS 2026）是否在 CUDA 13.0 的 host 编译器支持矩阵内未核实 | 附录 C；`where.exe nvcc` 无输出；`C:\Program Files\NVIDIA GPU Computing Toolkit\CUDA` 不存在 | 负责人决定是否在有 CUDA Toolkit 的机器排期 G-6/G-7 |
| RIFE-1 | **上游 URL 仍是移动目标**：`resolve/main` 指向可变分支头（当前 = revision `e780e811…`）。哈希 pin 修复后可拒绝内容替换，但上游删除/改名仍会导致构建期下载失败 | `CMakeLists.txt:403`；附录 D.2 | 建议后续把 URL 改为不可变 revision（一行改动，本步未做以保持最小 diff） |
| RIFE-2 | 既有缓存若被篡改，现在会被 pin 拒绝并触发重新下载；但 `.vs` 缓存不在仓库内，干净机器仍需联网首次下载 | 附录 D.5 | 无行动项，记录行为 |

## 7. 结论

**完成。**

- **R9**：WebUI 已完全由 C++ 内嵌服务实现（`src/web/webui_server.cpp`，17 条路由），`webui/server.py` 不存在且无任何 Python 运行时残留；单 EXE 目标达成（AuditImports 1/1 `kernel32.dll` + 1 个 STL API Set，静态资源编译进 `.rdata`，`ws2_32` 动态解析）。HTTP 实现审查未发现阻断性缺陷，只登记低危稳健性意见；规范漂移已逐条列明，待监督者更新 SPEC/TODO。
- **R10**：P-11 已完成。CineRTX 自身代码、CMake、CI、Preset 中对 `__linux__`/`if(UNIX)`/unistd/pthread 等为 0 命中；仅存的 `posix` 提及是 Windows GCC 工具链名称、Windows 下 bash/make 的路径规范化与隐私正则，不是 Linux 支持残留；第三方 NVIDIA 头文件的平台说明按要求不计。
- **R11**：完成文献与现有配置调研并给出一页对比表，全部新工具链结论标注“未在本机实测”。当前手写 PTX 实际源自 CUDA 13.0 的 NVVM 编译器，经 `EmbedPtx.cmake` 钳制 ISA 版本后嵌入；引入 `enable_language(CUDA)` 会把 CUDA Toolkit 变成所有构建机的硬依赖，本阶段不采纳；若要获得编译期签名检查，建议以“工具链存在才启用”的自定义 `nvcc -ptx` 命令为中期方案（与 G-7 相关）。
- **RIFE ONNX**：本地缓存与上游 HuggingFace 制品哈希一致，且仓库 pin 与两者一致；修复了使 pin 失效的大小写比较缺陷，并以构建日志验证修复生效。
- 构建 `.\build.bat` 退出码 0；全量 198/0/1（基线一致）；AuditTypes 34/35、AuditGlobals 120 不变。

---

## 附录 A：R9 证据（WebUI 残留核验）

### A.1 现状核实

| 检查 | 结果 | 证据 |
|---|---|---|
| `webui/server.py` 是否存在 | **不存在** | `Test-Path webui\server.py` → `False`；`git ls-files webui/` = `README.md`、`app.css`、`app.js`、`index.html`、`state.json` |
| WebUI 本体文件 | 4 个 + README | `webui/README.md:9-16`；`webui/` 目录清单 |
| C++ 服务端 | `src/web/webui_server.cpp`（93,819 B）、`src/web/webui_server.h`（880 B） | 目录清单；`webui_server.h:20-21` 声明 `runWebUiServer` |
| CLI 入口 | `--webui`、`--webui-port`、`--webui-state` | `src/cli/main.cpp:204-218`；模式分发 `:805-809`；默认端口/状态文档 `:93-94`（`8787`、`webui/state.json`） |
| 测试 | `tests/test_webui_server.cpp`（292 行，端到端启动 `CineRTX.exe --webui`） | `CMakeLists.txt:771`；`--filter webui` 1/0/0 |

### A.2 当前 C++ 路由（`src/web/webui_server.cpp:1772-1825` 的路由分派）

| 方法 | 路由 | 处理位置 | 说明 |
|---|---|---|---|
| GET | `/`、`/index.html`、`/app.js`、`/app.css` | :1773-1778 | 嵌入式静态资源（`webui_assets::k*`，:617-623） |
| GET | `/state.json` | :1779-1780 | 状态文档原始快照 |
| GET | `/api/state` | :1781-1785 | 状态 + `runtime` |
| PUT | `/api/state` | :1786-1787 → :1682-1715 | 只接受 `ui/profile/engine/player/nle`；`queue/runtime` 为服务端所有（:1689-1694） |
| GET | `/api/schema` | :1788-1790 | `exportSchemaJson()` 的 C++ SSOT |
| GET | `/api/events` | :1791-1792 → :1604-1649 | SSE（`hello` / `runtime` / `state-file`） |
| GET | `/api/fs` | :1793-1799 → :826-898 | 只读目录浏览（≤2000 项） |
| GET | `/api/media` | :1800-1801 → :752-824 | HTTP Range（206）；白名单：播放器输出 + 本进程真实动作打开过的路径 |
| POST | `/api/media/authorize` | :1802-1803 → :1737-1759 | 登记前端选择的媒体路径 |
| GET | `/api/v1/stream/latest_frame.jpg` | :1804-1806 → :1662-1680 | 播放预览帧（JPEG/BMP，204 表示暂无） |
| GET | `/api/player/status` | :1807-1810 | 播放器状态 |
| POST | `/api/player/start` | :1811-1812 → :1726-1735 | 启动插帧播放 |
| POST | `/api/player/stop` | :1813-1818 | 停止播放并清输出 |
| POST | `/api/probe` | :1819-1820 | `--probe --json` |
| POST | `/api/job` | :1821-1822 → :1717-1724 | 7 类队列动作 |
| — | 其他 | :1823-1824 | 404 |

### A.3 Python 残留清单

代码与构建侧：**无残留**。

| 范围 | 结果 | 证据 |
|---|---|---|
| `webui/`、`src/web/` 中的 `.py` 文件 | 0 | 递归文件检索 |
| 全仓第一方 `.py`/`requirements*.txt`/`pyproject.toml`/`Pipfile`/`environment.yml`（排除 `third_party`、`.vs`、`.git`） | 0 | 递归文件检索 |
| `build.bat`、`CMakeLists.txt`、`ci.yml`、`CMakePresets.json` 中的 `python` | 0 | 大小写不敏感检索 |
| `webui/README.md` 的 Python 提及 | 仅“已删除/无 Python”的说明 | `webui/README.md:18,22,27` |
| `docs/SPEC.md` | **仍描述为现行实现（漂移）** | `:49`（白名单历史说明）、`:56-57`（§3.1）、`:191,194`（§5.2） |
| `docs/TODO.md` | **仍引用（漂移）** | `:35`（P-3c）、`:79`（D-1）、`:80`（D-3） |
| `docs/ISSUES.md` | 历史问题记录（非现行引用） | `:99,102,108` |
| phase14/15/16 历史文档 | 历史记录（各文档已注明已删除或为当时状态） | 如 `docs/phase15/03_Phase15_Wave0_基线审计报告.md:38`、`docs/phase16/14_维度12_工程治理与演进机制.md:172` |

### A.4 `webui/state.json` 的 C++ 读写点

| 环节 | 位置 | 说明 |
|---|---|---|
| 默认路径 | `src/cli/main.cpp:94`；覆盖 `:217-218` | `webui/state.json`，可由 `--webui-state` 指定 |
| 启动读取 | `src/web/webui_server.cpp:2029-2041` | 存在性检查 → 读取 → JSON 对象校验；失败退出码 2 |
| 原子写盘 | `:210-226`（`.tmp` + `std::filesystem::rename`）、`:236-256`（`stateMutate`：先写盘成功再交换内存副本） | 失败时内存与磁盘不分叉 |
| 写点 1 | `:373-375` | `runtime` 持久化（README 称 ≥1 Hz 落盘） |
| 写点 2 | `:948-949` | 队列投影 `queue`（随后广播 `state-file`，`:950-952`） |
| 写点 3 | `:1703-1709` | `PUT /api/state`（仅前端所有的 5 个区段） |
| 读/服务 | `:1779-1785`（GET `/state.json`、`/api/state`）；`:1622-1630`（SSE `hello`） | 只读快照持锁复制 |

### A.5 内嵌 HTTP 实现审查

结论：**未发现阻断性缺陷**；契约由 `tests/test_webui_server_serves_http_contract`（覆盖根页面、schema、404、DNS-rebinding 403、跨站 Origin/Sec-Fetch-Site 403、PUT 状态、runtime idle、queue 持久化、媒体白名单 403→授权→200）端到端验证。低危意见：

| 位置 | 观察 | 严重度 |
|---|---|---|
| `:500-550` | `readRequest` 的 `wsRecv` 无超时；`:2107-2125` 每连接一个无上限 `jthread`。挂起客户端会占住线程（仅回环可达，非远程攻击面） | 低 |
| `:505-511` | 64 KiB 头上限在 recv 前检查，单次最多再收 8 KiB 后才拒绝 | 低 |
| `:487-497` | `Host` 缺失时跳过回环校验；浏览器/DNS rebinding 必带 Host，防护有效 | 低 |
| `:559-579` | 查询参数把 `+` 解码为空格；`app.js:1242` 用 `encodeURIComponent`（`+` → `%2B`），实际不受影响 | 低 |
| `:2075-2079` | 只绑 IPv4 `127.0.0.1`，而 Host 校验接受 `[::1]`；IPv6 客户端连接会失败（不影响安全） | 信息 |

### A.6 单 EXE 目标证据

| 证据 | 位置 |
|---|---|
| WebUI 静态资源在 configure 期生成头文件并编译进 `.rdata` | `CMakeLists.txt:170-186`；`cmake/GenerateWebAssets.cmake:31-40`；`src/web/webui_server.cpp:67` |
| 运行时零外部资源文件（只有状态文档这一数据文件） | `webui/README.md:22` |
| 静态 IAT：1/1 物理 DLL = `kernel32.dll`；1 个 STL API Set | `.vs\phase16\A6_build2.log` 的 `[AuditImports] PASS (SINGLE-EXE)` |
| Winsock 动态解析（`ws2_32` 不进 IAT） | `src/web/webui_server.cpp:9-10`；`rtx::sys` 动态加载 |

## 附录 B：R10 证据（Linux/POSIX 残留核验）

### B.1 检索范围与模式

| 检索 | 范围 | 结果 |
|---|---|---|
| `__linux__`、`if(UNIX)`、`__unix__`、`__APPLE__`、`_POSIX_`、`unistd.h`、`sys/mman.h`、`pthread.h` | `src/`、`include/`、`cmake/`、`tests/` 的 C/C++/CMake/PTX/CU 文件 | 2 命中，均在 `cmake/AuditPrivacy.cmake`（见 B.2） |
| `linux`、`ubuntu`、`macos`、`darwin`、`posix`、`unix`（大小写不敏感） | 同上目录树 | 24 行，全部为 B.2 分类的非残留提及 + 第三方 NVIDIA 头文件 |
| `linux`、`ubuntu`、`macos`、`unix`、`posix`（大小写不敏感） | `.github/workflows/*.yml`、`CMakePresets.json`、`CMakeLists.txt`、`build.bat` | **0 命中** |
| `!defined(_WIN32)`、`#ifndef _WIN32`、`__MINGW32__`、`if(NOT WIN32)`、`if(UNIX`、`if(APPLE` | `src/`、`include/`、`cmake/`、`tests/`、`CMakeLists.txt`（排除 `third_party/`、`cmake/cuda_headers/`） | **0 命中** |

### B.2 命中清单与分类

| 路径:行号 | 内容 | 分类 |
|---|---|---|
| `cmake/RtxToolchain.cmake:42,46` | winlibs MinGW 归档名 `posix-seh` / 注释 “posix threads” | Windows GCC 线程模型名称，非 Linux 支持 |
| `cmake/RtxFfmpegStatic.cmake:256,403-419,617-633` | `posix_to_win()`：为 Windows 下的 bash/make 规范化 POSIX 风格路径 | Windows 构建辅助 |
| `cmake/AuditPrivacy.cmake:35-37,161-162` | POSIX 家目录正则（`/Users`、`/home`）用于隐私泄漏检测 | 隐私正则，故意跨平台 |
| `cmake/cuda_headers/NvInferRuntime.h:2068,2083`；`NvInfer.h:8811` | UNIX/Linux 平台说明 | **第三方 NVIDIA 头文件，按要求不计** |

### B.3 结论

- CineRTX 自身代码、CMake 与 CI 中 **0 条现行 Linux/POSIX 平台残留**；P-11 已完成。
- CI 仅 4 个作业（`compliance`、`windows-msvc`、`windows-zig`、`package`），全部为 Windows runner（`.github/workflows/ci.yml`）；`CMakePresets.json` 仅 Windows 预设（`windows-msvc-ninja`、`zig-windows`、`windows-msvc`）。
- 未做任何清理改动（无需清理）。

## 附录 C：R11 证据（nvcc 评估，纯文献与配置）

### C.1 现行 PTX 构建方式

| 环节 | 位置 | 事实 |
|---|---|---|
| PTX 源文件 | `src/shim/ngx_bridge/p010_pack.ptx`、`rife_pack.ptx` | 文件头自述：`Generated by NVIDIA NVVM Compiler`、`Cuda compilation tools, release 13.0, V13.0.48`、`.version 7.5`、`.target sm_75`（各自 :1-10） |
| CUDA 参考源 | `p010_pack.cu`、`rife_pack.cu` | `p010_pack.cu:10-13`：“reference source only: the build does not compile it; the checked-in p010_pack.ptx is what ships and runs”；`rife_pack.cu:6`：“equivalent CUDA reference mirror of that PTX” |
| 构建是否编译 `.cu` | `CMakeLists.txt` | 无 `.cu`、`enable_language(CUDA)`、`cuda_add_*` 引用 |
| 嵌入 | `CMakeLists.txt:302-326`；`cmake/EmbedPtx.cmake` | configure 期 `add_custom_command` 把 PTX 转为 C++ 原始字符串头（`kP010PackPtx`、`kRifePackPtx`） |
| ISA 钳制 | `cmake/EmbedPtx.cmake:32-35` | 强制 `.version 7.5` / `.target sm_75`，避免旧驱动报 `CUDA_ERROR_UNSUPPORTED_PTX_VERSION`（222） |
| 加载 | `src/shim/ngx_bridge/nv_func_tables.cpp:50-53,103-116` | 运行时动态解析 `cuModuleLoadData` / `cuModuleGetFunction` / `cuLaunchKernel`（驱动 JIT 编译 PTX→SASS） |

工具链现状：本机 `where.exe nvcc` 无输出；`C:\Program Files\NVIDIA GPU Computing Toolkit\CUDA` 不存在（未安装、不安装）。本机 CMake 4.3.1-msvc1，MSVC 14.51.36231。

### C.2 一页对比表

| 维度 | A：现状（签入 PTX + `EmbedPtx.cmake`） | B：`enable_language(CUDA)`（`.cu` 作为构建源） | C：`FindCUDAToolkit` + `add_custom_command(nvcc -ptx)` |
|---|---|---|---|
| 构建前提 | 无 CUDA Toolkit；任意机器可构建 | 每台构建机必须有 nvcc + CUDA Toolkit + 可用 host 编译器 | 同 B（仅当命令被启用） |
| CMake 要求 | 现行 CMake 即可 | CUDA 语言支持（CMake 3.8+；本机 4.3.1 支持）；`CMAKE_CUDA_ARCHITECTURES`（3.18+，CMP0104） | `FindCUDAToolkit`（3.17+）；`FindCUDA` 为遗留模块（仅 `CMP0146` 非 NEW 时可用） |
| 源与生成 | `.ptx` 为签入制品；`.cu` 仅参考 | `.cu` 为唯一源，构建期生成 PTX/fatbin | `.cu` 为源，显式 `nvcc -ptx` 到构建目录 |
| 编译期检查 | **无**：手改 PTX 无类型/签名/参数个数检查（G-7 的核心动机） | 有：类型、签名、参数、语法由 nvcc/cl 检查 | 有：同 nvcc |
| PTX ISA / 目标控制 | `EmbedPtx` 固定钳制 7.5/sm_75（不受工具链影响） | 由 `-arch`/工具链决定，需显式钳制才能保持旧驱动兼容 | 同 B，可在命令行显式 `-arch=compute_75` |
| 构建成本 | 无额外成本 | 每台机器首次编译慢；依赖 CUDA 安装 | 仅该目标需要时运行 |
| 可复现性 | 签入文件字节确定；但“PTX 与 .cu 是否同源”不可证 | 依赖工具链版本（可固定） | 依赖工具链版本 |
| SASS / 运行性能 | 由驱动 JIT；**未实测** | 同为驱动 JIT 或 fatbin；**未实测** | 同 B；**未实测** |
| 与 MSVC 工具链兼容 | 无关（不调用 nvcc） | nvcc 以 `cl.exe` 为 host 编译器；本机 MSVC 14.51（VS 2026）是否受 CUDA 13 支持**未核实** | 同 B |
| 结论 | **保留为默认** | 不采纳：会把 CUDA Toolkit 变成所有构建机的硬依赖 | **中期候选**：仅在检测到工具链时启用，用于编译期签名检查（G-7） |

### C.3 CMake 要求（本机 `cmake --help-*` 实读，非记忆）

- `FindCUDAToolkit`：`.. versionadded:: 3.17`；“Finds the NVIDIA CUDA toolkit … but does not require the CUDA language be enabled”。
- `enable_language()`：支持 `CUDA`（`.. versionadded:: 3.15` 的说明列在语言列表段；CMake 4.3.1 文档）。
- `CMAKE_CUDA_ARCHITECTURES`：`.. versionadded:: 3.18`。
- `FindCUDA`：`.. versionchanged:: 3.27`；“available only if policy CMP0146 is not set to NEW. Port projects to CMake's first-class CUDA language support.”

### C.4 与 MSVC 工具链的兼容性

- nvcc 在 Windows 上使用 MSVC `cl.exe` 作为 host 编译器，需要两者版本受 CUDA 工具链支持；CUDA 13.0 的官方支持矩阵以 NVIDIA 文档为准。
- 本机 MSVC 版本为 14.51.36231（VS 2026 18.11.1，构建日志 `[CineRTX-Toolchain]` 行）；该版本是否在 CUDA 13.0 支持范围内**未核实**，且本机无 nvcc，**未实测**。
- TensorRT SDK 为 CUDA 13.0 构建（`TensorRT-10.13.3.9.Windows.win10.cuda-13.0.zip`，`CMakeLists.txt:358`），若引入 nvcc，版本应与之一致（CUDA 13.x）。

### C.5 结论与建议

1. **本阶段不引入 nvcc**：当前契约是“无 CUDA Toolkit 也能构建”，B 会破坏该契约。
2. 若负责人要点亮 G-7 的编译期拦截：优先 C（`if(CUDAToolkit_FOUND)` 才注册 `nvcc -ptx` 自定义命令），保留 A 的 ISA 钳制步骤，并加入 `.param` 数量与宿主 `void* args[]` 的 `static_assert` 对照。
3. 性能/SASS 对比（`-O3`、`--use_fast_math`、`-arch`）只能在有 CUDA Toolkit 与目标 GPU 的机器上进行，本步**未实测**。

## 附录 D：RIFE ONNX SHA256 与上游核对

### D.1 本地哈希

| 项 | 值 |
|---|---|
| 本地缓存路径 | `.vs/build/external/models/rife_v4.25.onnx`（`CMakeLists.txt:380-382`，`RTX_EXTERNAL_DIR` = `.vs/build/external`，`:93`） |
| 大小 | 21,604,631 B |
| SHA256 | `6A31074C0F588648982B5E828AEE6C27E005015A712A46EA63DA48C65FA9A26B` |
| 仓库 pin | `CMakeLists.txt:384`（同值） |

### D.2 上游核对（HuggingFace `FuryTMP/RIFE_fp32`）

| 来源 | 结果 |
|---|---|
| 模型 API `https://huggingface.co/api/models/FuryTMP/RIFE_fp32` | 仓库 revision `e780e8114e1d574ba285a2450386141c40b0f6eb`，`lastModified 2026-04-09T15:48:06Z`，`usedStorage 21604631`，文件 `RIFE_fp32.onnx` |
| 文件树 API `…/tree/main?blobs=true` | `RIFE_fp32.onnx`：`size 21604631`，LFS `oid 6a31074c0f588648982b5e828aee6c27e005015a712a46ea63da48c65fa9a26b` |
| 实际下载 `resolve/main/RIFE_fp32.onnx`（curl，21,604,631 B，核对后已删除） | SHA256 = `6A31074C0F588648982B5E828AEE6C27E005015A712A46EA63DA48C65FA9A26B` |

**结论：三方一致**（本地缓存 = 仓库 pin = 上游 LFS oid / 实际下载哈希）。上游提供了 LFS sha256 元数据；本机网络可用，因此完成了元数据与实际下载双重核对。没有出现“上游不提供哈希”或网络不可用的情况。

### D.3 发现的缺陷与修复

- 缺陷：`CMakeLists.txt:384` 的 pin 为大写十六进制；CMake `file(SHA256)` 返回小写；`STREQUAL` 区分大小写（本机 `cmake -P` 实测 `"6a31" STREQUAL "6A31"` → 假）。因此四处校验（`:391`、`:397`、`:414`、`:430`）永远不成立。
- 症状（修复前 `.vs\phase16\A6_build.log`）：缓存存在且哈希正确，configure 仍尝试下载；下载成功后也会被判为不匹配而删除，最终打印 `Offline/CI host without RIFE ONNX mirror access`。
- 修复（`:385-386`）：`string(TOLOWER "${_rife_onnx_sha256}" _rife_onnx_sha256)`。

### D.4 修复验证

- 修复后 `.\build.bat` 退出码 0；configure 不再出现 `Provisioning RIFE` 或 `Offline/CI host` 消息（`.vs\phase16\A6_build2.log`），说明缓存被 pin 接受。
- 负向验证（推理，未实测）：若缓存被篡改，`file(SHA256)` 与小写 pin 不等，代码会走重新下载分支；下载内容同样必须匹配 pin 才会被 `file(RENAME)` 接受（`:413-419`、`:429-436`）。篡改实验未执行（需改动 21 MB 构建缓存，风险收益不成比例）。

### D.5 残余风险

- URL 仍为 `resolve/main`（移动目标）。哈希 pin 已能拒绝内容替换，但不能避免上游删除/改名导致的下载失败。建议后续改为不可变 revision 路径（`resolve/e780e811…/RIFE_fp32.onnx`），本步为最小 diff 未做。
- 模型缓存位于 `.vs`（不入库），干净机器首次配置仍需联网下载。
- 该 ONNX 由 `cmake/EnsureRifeEngine.cmake` 在目标 GPU 上编译为 TensorRT 引擎；引擎本身不 pin（与 `docs/phase16/13_维度11_安全、供应链与可复现构建.md` 的结论一致）。

## 附录 E：本步产物索引

| 文件 | 内容 |
|---|---|
| `.vs\phase16\A6_build.log` | `.\build.bat` 修复前全量输出（含 RIFE 下载尝试） |
| `.vs\phase16\A6_build2.log` | `.\build.bat` 修复后全量输出 |
| `.vs\phase16\A6_tests_full.log` | 新鲜二进制全量测试 |
| `.vs\phase16\A6_tests_full_presetpath.log` | 任务单指定 preset 路径二进制全量测试 |
| `.vs\phase16\A6_tests_webui.log` | `--filter webui` |
| `.vs\phase16\A6_audit_types.log` / `_after.log` | AuditTypes 改动前后 |
| `.vs\phase16\A6_audit_globals.log` / `_after.log` | AuditGlobals 改动前后 |
| `docs\phase16\16_Phase16_A6_施工报告.md` | 本报告 |
