# Phase 15 Wave 0 基线审计报告

- 日期: 2026-12-16
- 基线: `main @ 2c9b29d` (Phase 14 收口提交)
- 方法: 2 个只读子代理 + 本机只读门禁; 未构建、未跑 ctest、未跑 `AuditImports` (需构建产物)
- 结论: 除文档漂移外, 基线健康; Wave 1 (类型预算与死代码清理) 可以开始

## 1. 基线指标 (实测)

| 指标 | 实测值 | 证据 |
|---|---|---|
| HEAD | `2c9b29d` = `origin/main` | `git rev-parse` |
| 工作区 | 仅 `docs/phase15/` 未跟踪 | `git status` |
| 跟踪文件 | 264 | `git ls-files` |
| 类型预算 | **34/35** | `cmake/AuditTypes.cmake` 实测 |
| Core Engine SLOC | **15482/23000** (79 文件) | `cmake/AuditSloc.cmake` 实测 |
| 全仓 Pure SLOC | 43953 | 同上 (仅报告, 非失败条件) |
| 测试注册数 | **191** (`RTX_TEST`) | `git grep` |
| locales | 18 | `locales/*.json` |
| 子模块 | ffmpeg `98581d5` (release/7.1); nv-codec-headers `88fee5c` (n13.0.19.1) | `git ls-tree HEAD third_party/` |

## 2. 只读门禁

| 门禁 | 结果 |
|---|---|
| AuditSpdx / AuditTypes / AuditSloc / AuditPrivacy / ContractGuard | PASS (子代理实测) |
| AuditImports | 未运行 (需 `CineRTX.exe`) |
| 构建 / ctest | 未运行 |

## 3. 文档漂移 (需修正)

| 项 | 文档记载 | 实际 |
|---|---|---|
| Phase 15 基线 | `main@a6ea81e` (`docs/phase15/01:3,9`, `02:660`) | 该 SHA 已因历史重写失效; 当前 `2c9b29d` |
| README 测试数 | 165 (`README.md:93`) | 191 |
| TODO/ISSUES | `docs/TODO.md` 声称已删除的条目仍在; `ISSUES.md` 止于 ISSUE-031 (`docs/ISSUES.md:251`) | phase14 文档引用的 ISSUE-032…044 记录缺失 |
| 旧提交 SHA | TODO/SPEC/phase14 多处引用 | 12+ 个 SHA 失效 (`a6ea81e`、`8dcf02f`、`8df421fe`、`5a97b2d`、`70cc69a`、`a38a7f5`、`73ad302`、`fb4d9e4`、`39d7556`、`749fe0d` 等) |
| `webui/server.py` | SPEC/TODO/phase14 引用 | 已删除, 现为 `CineRTX.exe --webui` |
| 全仓 SLOC 对照基线 | `cmake/AuditSloc.cmake:11` 锁定 31064 (引用失效 SHA `749fe0d`) | 实测 43953, 基线需重新裁定 |
| Core SLOC 口径 | phase14/12 记 15420; H-1 注记 ~16.7k | 实测 15482 |
| 测试计数口径 | 179 / 190 / 191 三处并存 | 191 (未复跑 ctest) |
| wip 分支提交数 | `docs/phase15/01:90` 记 50 | 实测 70 (且该远端分支已删除, 本地保留) |
| `rife_bucket.h` 路径 | `docs/TODO.md:36` 称 `include/rtx/rife_bucket.h` | 实际 `include/shim/rife_bucket.h` (移动记录见 `docs/phase14/11:102`) |

## 4. 遗留任务真实状态

- **真正开放**: G-4, G-5, G-6, G-7, P-10 (D-h/JSON 重复实现), F-1, T-1, I-5/D-e, P-3e, P-3j (a)(c), C09 组未逐项闭环, C07-03/08/09/13/15。
- **代码已完成, 待实机/CI/负责人验证**: P-0, P-1, P-3b/d/g/h/i/n/o/p/q/r, P-6, F-2, G-1, G-2, G-3, H-1, I-1, ISSUE-024/026–030。
- **代码已完成, 文档完全未更新**: P-1, P-2, P-4, P-5, P-7, P-11, P-12, P-13, P-14, D-1, D-3, P-3c, I-4, H-2, H-3。
- **门禁残留**: `AuditTypes.cmake:41-43` 未扫描 `src/*.ptx` (仓库有 2 个 `.ptx`)。

## 5. 对 Phase 15 分波的影响

| 波次 | 影响 |
|---|---|
| Wave 1 | 仍有效: 类型预算 34/35, 目标 ≤29 未开始; 死代码清单需先逐项验证零调用方 |
| Wave 2 (magic_enum) | 实际 `enum class` 共 29 个 (文档点名 13 个), 配置头与 ODR 约束仍是关键 |
| Wave 3 (JSON) | 已确认 3 个生产调用方: `webui_server.cpp` (81 处)、`nle_project.cpp` (36)、`param_schema.cpp` (12) |
| Wave 4 (Proxy/无单例) | 文档列出的全局状态点需在施工前逐项复核 |
| 全阶段 | 先更新 TODO/ISSUES/02 号文档的失效引用, 否则后续验收口径不可靠 |

## 6. Wave 1 派发

- 2 个只读 explore 子代理并行:
  - A: 死代码与重复实现逐项验证 (零调用方证据 + 删除顺序)。
  - B: 34 个具名类型的预算压缩方案 (目标 ≤29, 保留 C ABI 边界)。
- 实际删除由主代理在证据齐全后串行执行。
