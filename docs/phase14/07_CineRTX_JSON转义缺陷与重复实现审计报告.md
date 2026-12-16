# CineRTX JSON 转义缺陷与重复实现问题清单

独立审计工程师可能不了解项目约定和设计哲学, 需以实际代码为实证.

| 问题 | 文件 | 行号 |
|---|---|---|
| 双引号未转义，产出非法 JSON | `src/core/hw_transcode.cpp` | 117 |
| 非 ASCII 字节逐字节转为 `\u00xx`，静默乱码 | `src/core/hw_transcode.cpp` | 115、122 |
| 转义实现碎片化（5 份定义、3 类语义） | `include/rtx/string_utils.h`；`src/core/json_scanner.cpp`；`src/core/i18n.cpp`；`src/cli/shim_probe.cpp`；`src/core/hw_transcode.cpp`；`src/core/hw_transcode_internal.h` | 42；13；87；98；113；54 |
| `HwTranscodeReport::toJson()` 零测试覆盖 | `tests/test_types.cpp`；`tests/test_nle_vertical_slice.cpp`；`tests/test_raii_retirement.cpp` | 317-319；115-136；872 |
| UTF-8 ↔ UTF-16 转换 7 份实现，标志/边界/返回类型不一致 | `include/rtx/string_utils.h`；`src/gui/workstation_canvas.h`；`src/shim/loader/dyn_library_win32.cpp`；`src/core/ngx_remaster.cpp`；`src/cli/main.cpp`；`src/core/logger.cpp`；`src/core/i18n.cpp` | 81、89；115、123；21、35；33；694；41；64 |
| 整数/浮点解析 7 份实现，`stoi` 与 `from_chars` 判定不一 | `include/rtx/string_utils.h`；`src/cli/main.cpp`；`src/core/lut3d.cpp`；`src/core/nle_project.cpp`；`src/core/param_schema.cpp`；`src/core/json_scanner.cpp`；`src/core/rational.cpp` | 64；134；84、90；123；98；295、312；189 |
| Flicks 时间基常量跨语言重复，WebUI 显示值错 1001 倍 | `include/rtx/flicks.h`；`webui/app.js` | 13-14；1403、1417 |
| 自动输出后缀表 C++ 6 项 vs Python/JS 各 3 项 | `src/core/param_schema.cpp`；`webui/server.py`；`webui/app.js` | 59-62；45-49；304-308 |
| 输出路径推导三套规则 | `src/core/param_schema.cpp`；`webui/server.py`；`webui/app.js` | 134-157；79-88；317-340 |
| 作业终态名 C++ `completed` vs WebUI `done` | `include/rtx/job_queue.h`；`webui/server.py`；`webui/app.js` | 43；488；430 |
| `RtxResult` → 名称 3 份相同 switch | `src/core/hw_transcode.cpp`；`src/shim/loader/nv_backend_shim.cpp`；`src/cli/shim_probe.cpp` | 48；229；158 |
| `CUresult` → 名称 3 份，硬编码与动态查询并存 | `src/shim/loader/nv_func_tables.cpp`；`src/shim/ngx_bridge/d3d12_interop.cpp`；`src/shim/ngx_bridge/nv_func_tables.cpp` | 118；188；134、140 |
| 参数默认值表 3 份副本 | `include/rtx/param_schema.h`；`webui/server.py`；`webui/state.json` | 66-90、96-117；291-300；16-26 |
| `VideoCodec` → 名称/整数/编码器名多份映射，别名集易漂 | `include/rtx/types.h`；`src/core/hw_transcode.cpp`；`src/io/cpu_video_encoder.cpp` | 60、77；19、23；57 |
| `localizedMessage` 包装 2 份完全相同 | `src/cli/main.cpp`；`src/cli/shim_probe.cpp` | 86；151 |
| `pathToUtf8` / `utf8ToPath` 2 份实现 | `include/rtx/string_utils.h`；`src/shim/loader/nv_runtime.cpp` | 72、76；27、30 |
