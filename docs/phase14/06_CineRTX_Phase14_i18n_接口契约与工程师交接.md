# Phase 14 i18n 接口契约与工程师交接

- **适用范围**：Phase 14 的 CLI、Win32、WebUI i18n 集成、译文审校与验收。
- **记录日期**：2026-11-28
- **代码基线参考**：5a97b2d Add shared locale catalog for CLI and Win32；任务开始时按目标工作树核对 HEAD 和工作区状态。

## 1. 文档分工

- [docs/SPEC.md](../SPEC.md) 维护跨阶段稳定的项目规则、产品边界和架构接口。
- 本文维护 Phase 14 i18n 集成所需的资产格式、运行时接口、跨端接线契约和验收约定。
- 当前源码入口、接线状态、责任人和任务状态见 [Phase 14 当前施工基线](05_CineRTX_Phase14_当前施工基线与动态验收清单.md) 与 [TODO.md](../TODO.md)。
- Wave 施工范围与验收证据依照 04 号施工总方案及对应 Wave 记录更新。

## 2. Phase 14 i18n 接入契约

本文定义 locale 资产、构建期生成、运行时 API 和跨端消费契约。各端的当前接线状态、文件坐标和待办由 Phase 14 施工清单与 <code>TODO.md</code> 维护。

### 2.1 资产与生成机制

**格式契约：每种语言以标准 UTF-8 JSON locale 文件作为唯一可编辑翻译资产；构建期校验并生成静态内嵌表。** 工程师与译者按语言分工维护 JSON；单 EXE 从内嵌表提供运行时文案；WebUI 使用同一词条集导出的 schema 数据。

### 2.2 翻译资产与目录

语言资产（`locales/` 下按 BCP-47 文件名排序，顺序即 `Language` 枚举顺序）：

    locales/ar-SA.json  locales/de-DE.json  locales/en-US.json  locales/es-ES.json
    locales/fr-FR.json  locales/hi-IN.json  locales/id-ID.json  locales/it-IT.json
    locales/ja-JP.json  locales/ko-KR.json  locales/nl-NL.json  locales/pl-PL.json
    locales/pt-BR.json  locales/ru-RU.json  locales/th-TH.json  locales/tr-TR.json
    locales/vi-VN.json  locales/zh-CN.json

每种语言一个标准 UTF-8 JSON 文件，全部 18 个文件具有相同结构（`en-US.json` 为源语言），字段如下：

    {
      "schema_version": 1,
      "locale": "zh-CN",
      "messages": {
        "GuiUnknownError": {
          "text": "未知错误",
          "context": "Fallback detail for a failed job with an empty diagnostic message.",
          "placeholders": [],
          "status": "final"
        }
      }
    }

约定：

- <code>key</code> 是当前 <code>StrId</code> 名称，例如 <code>AppTitle</code>；程序 ID 与本地化文案分别维护。新增 key 在 <code>StrId</code> 与所有发布语言中同步定义；移除条目时同步更新调用点、枚举和全部 locale 文件。
- <code>text</code> 是该 locale 的实际文案；en-US 的 text 即源文案，zh-CN 工程师可同时查看 en-US 文件中的原文和 context。
- <code>context</code> 说明控件/画面位置、用户动作和文案语气，供工程师与译者审阅。
- <code>placeholders</code> 是按 ASCII 顺序排列的名字数组；占位符集合为空时使用空数组。集合与 en-US 和目标译文中实际出现的占位符完全一致。
- <code>status</code> 取 <code>draft</code>、<code>reviewed</code>、<code>final</code>、<code>deprecated</code>。普通构建支持译者预览 <code>draft</code>/<code>reviewed</code> 词条；发布打包门禁检查活动 <code>final</code> 词条和标记为 <code>deprecated</code> 的退役条目。
- JSON 文件以 UTF-8 编码并直接以 JSON 对象文本开始；字符串转义遵循标准 JSON。locale 对象使用唯一 key、标准 JSON 语法和末尾逗号外的标准分隔规则；schema/locale、key 集合、占位符、context 与状态校验在 CMake 配置/生成阶段给出明确诊断，发布条目均为合规状态。
- 词条生成顺序按 StrId enum 数值，生成输出可复现；构建系统在配置/构建阶段完成解析与校验。

locale JSON 是唯一可编辑翻译源；构建系统将校验后的文案生成到构建目录，编入现有 core/单 EXE。WebUI 从 schema 导出字段读取同一词条集；审阅用表格由 locale JSON 单向生成。

### 2.3 ID、语言标签和运行时 API

- <code>StrId</code> 命名当前程序消息。JSON 校验器按当前 enum 精确校验 ID 集合，词条数量随 enum 和 locale 文件同步演进。
- 翻译资产 locale 使用 BCP-47 全标签（如 `en-US`、`zh-CN`、`ja-JP`）；文件名、JSON 的 `locale` 字段与 `Language` 注册保持一致。当前 schema v1 的语言键与 WebUI 持久化 `state.ui.lang` 使用短 token（主语言子标签 `en`/`zh`/`ja`/... 共 18 个）；`parseLanguage` 同时接受短 token 与全标签（大小写不敏感），并将二者映射至当前 `Language`。空值映射当前默认英语，未知字符串返回 `InvalidArgument`。
- 保持现有核心入口语义：<code>currentLanguage()</code> 读取当前语言，<code>setLanguage(Language)</code> 设置语言，<code>toggleLanguage()</code> 切换；<code>trW(StrId)</code>/<code>trWView(StrId)</code> 服务 Win32，<code>tr(StrId)</code>/<code>trForLanguage(Language, StrId)</code> 服务 UTF-8 消费者，<code>strIdName(StrId)</code> 返回稳定 key。
- <code>trW</code> 的查询路径使用静态索引并保持零堆分配；i18n 状态与调用方沿用现有原子访问边界和显式布局刷新流程。
- <code>languageTag()</code> 和 <code>exportI18nJson()</code> 按当前 schema v1 输出全部 18 个短 token 键（<code>en</code>/<code>zh</code>/<code>ja</code>/...）；JSON key/value 使用确定性顺序与标准转义。接口演进时，同一交付更新 schema 版本及全部消费者。
- <code>CineRTX --schema-json</code> 将 i18n JSON 放在 <code>i18n</code> 属性；WebUI 经现有 schema/API 消费该属性和同一词条集。
- 用户切换语言后，由调用方重设所有可见文本、更新 DirectWrite locale、重新执行 Measure/Arrange 并重绘；调用方比较切换前后的语言状态并管理视图刷新。
- 新增翻译文案使用命名占位符和 <code>formatI18nTemplate</code> 系列接口；各语言按本地语序组织占位符。

现有命名格式化接口作为基线：

    std::string_view formatI18nTemplate(
        std::string_view text,
        std::span<const std::pair<std::string_view, std::string_view>> args,
        char* output,
        size_t output_capacity) noexcept;

调用约定：

- 占位符格式为 <code>{lower_snake_name}</code>，例如 <code>{count}</code>、<code>{codec}</code>；同一消息里允许重复使用同名参数。
- <code>{{</code> 和 <code>}}</code> 分别表示字面 <code>{</code> 和 <code>}</code>；替换值作为字面内容输出，模板结果保持单层解析。
- 调用方按占位符集合为每个名字提供一次参数，并为输出预留足够容量；参数集合精确匹配且容量足够时返回完整句子 view，参数检查失败或容量不足时返回空 view。
- 运行时值按原样插入；HTML/DOM 消费端使用安全的 text API（例如 <code>textContent</code>）呈现本地化文本。
- 日期、数字和复数格式由调用方的区域化格式规则处理。语法差异的数量文案使用明确的消息 ID/调用分支；新增语言随其复数与区域格式规则及用例一并交付。

新增用户文案采用 <code>formatI18nTemplate</code>/<code>formatI18nNamed</code> 命名参数接口；Win32 宽字符包装按需适配。

### 2.4 覆盖范围

Win32 控件、菜单、按钮、提示、状态、错误和辅助文本；CLI help、参数说明和面向用户的错误；WebUI 静态 DOM、按钮、状态、对话框和提示均通过同一 StrId/catalog 获取。

| 消费端 | 调用边界 | 词条来源 |
|---|---|---|
| Win32 | <code>trWView</code>/<code>trW</code>；切换语言后刷新标签、状态、文件对话框和布局 | 构建期生成的共享静态表 |
| CLI | <code>tr</code>/<code>trForLanguage</code>；help、参数错误、探测与人类可读报告从 StrId 取值，机器 JSON 使用协议字段和值 | 同一共享静态表 |
| WebUI | 经 <code>--schema-json</code> / <code>/api/schema</code> 消费 <code>i18n.&lt;lang token&gt;</code>（18 个键）；<code>state.ui.lang</code> 使用当前 schema token；界面文本经安全 text API 呈现 | schema 导出的共享词条集 |

以下内容按当前协议标识传递：StrId key、JSON 属性、CLI flag、profile 枚举值、API route、媒体编解码器标识、文件路径、硬件/驱动原始诊断字段、产品与厂商专名。界面用相邻 StrId 标签解释这些机器值。

核心层产生 ErrorCode 与诊断上下文；展示层按 ErrorCode 选 StrId 并格式化动态参数。稳定日志和机器 JSON 保存稳定错误码与字段；本地化文本由展示层呈现。

### 2.5 i18n 验收契约

- 所有发布语言 key 集完全相同，所有占位符集合完全相同且状态为 final。
- 译者以对应 locale JSON 维护译文；CMake 校验跨语言 key、context 和 placeholder 并给出漂移诊断。
- Win32、CLI、WebUI 同一 key 展示同一语言文案；语言切换后全部可见文案刷新，布局测量通过文本截断与控件重叠检查。
- 各端通过共享词条集提供用户文案；协议常量由对应 API 表达，动态参数按命名占位符格式化。
- i18n 运行时使用构建期静态表和当前核心 API；工程实现按项目复杂度、依赖与授权规约验收。
