没有卡住，正在做源码和提交历史的交叉核对。刚才的审查已经有了实质性发现，而且其中一项值得优先处理：

**当前不能把 P010 warp 判定为已经正确。** 仓库的独立审计报告 `docs/phase14/13_独立审计报告.md` 已记录了 P010 前向流与后向流混用、自动化测试没有覆盖真实运动内容等问题；而当前分支又存在 `.cu`、`.ptx`、运行时内嵌 PTX 三份实现，必须以实际加载的运行时代码为准，不能只修其中一份。

我继续把以下四个问题区分清楚：

1. `8df421fe` 前后到底哪次改动引入了伪影。
2. 当前运行时 P010 kernel 的实际数学行为及边界处理。
3. Phase 14 是否存在设计契约、状态所有权和模块职责上的系统性偏离。
4. 哪些新增代码应当删除、合并或回归原有简单实现。

以下报告以仓库源码为依据；没有实际在你的 Windows/NVIDIA 环境运行构建和 GPU 测试的部分，会明确标记为静态审查结论。

# **CineRTX Phase 14 深度代码审查报告**



存在高优先级画质风险

当前分支不宜合并



**审查基线：** `wip/debug-artifacts`，HEAD `73ad302d40ad`

**审查范围：** C++、CUDA/PTX、CMake、Phase 14 设计文档、SPEC、ISSUES、历史提交差异。WebUI 不纳入代码膨胀统计。

**审查性质：** 静态源码审查 + Git 历史对照 + NVIDIA SDK 官方文档核验。没有在你的指定 Windows/GPU 环境重新执行构建、测试和画质实验。

# **一、总体裁决**

我认为当前问题不是简单的 NVOFA 参数配置错误，而是 Phase 14 在引入 P010 NVOFA 插帧路径时，出现了一个更深层的问题：

**为了补齐 10-bit 光流插帧，项目引入了一套新的 P010 warp 算法，但没有同时建立足够严格的运动场连续性、遮挡处理、双向一致性和可注入流场验证机制。**

目前最值得怀疑的是三个机制叠加：

1. P010 warp 内核引入了基于像素差异的遮挡渐变混合。
2. NVOFA 4×4 flow grid 使用最近邻向量，产生空间不连续。
3. 高 cost 区域采用整个 flow cell 的硬切换，进一步放大局部不连续。

这三项非常符合你截图中的两种现象：

- 发丝、手指、水花轮廓出现半透明重影。
- 高动态边缘附近出现块状伪影。

这里需要区分：**源码已经证明存在上述算法行为，但尚未通过 GPU A/B 实验证明它们分别贡献了多少伪影。**

与此同时，Phase 14 还有一些独立于画质问题的架构缺陷，主要集中于重复状态所有权、重复算法实现、错误的构建单一来源以及无效抽象。

我的优先级判断：

| 优先级 | 问题                         | 性质       | 裁决      |
| --- | -------------------------- | -------- | ------- |
| P0  | P010 遮挡渐变混合策略              | 高概率画质根因  | 优先隔离验证  |
| P0  | P010 flow grid 空间采样        | 高概率画质根因  | 优先验证    |
| P0  | 缺少真实运动流场测试                 | 验收缺陷     | 必须补齐    |
| P1  | Bridge/Core 双重 Shot-GOP 判定 | 架构缺陷     | 收敛状态所有权 |
| P1  | PTX/CUDA/inline PTX 多份实现   | 维护与正确性缺陷 | 收敛唯一实现  |
| P1  | P010 错误处理不完整               | 可靠性缺陷    | 必须修正    |
| P1  | RIFE 模型 staging 名称不一致      | 构建缺陷     | 修正      |
| P2  | 多份 CUDA loader/helper 实现   | 代码膨胀     | 归并      |
| P2  | 未接线 PipelinePlan           | 死抽象      | 删除或接线   |
| P2  | CMake 重复生成、复制及平台分支         | 构建冗余     | 简化      |

下面逐项说明。

# **二、NVOFA 伪影问题**

## **2.1 首先澄清：8df421fe 不是引入伪影的代码提交**

我专门检查了提交历史，发现一个容易造成归因错误的地方。

| Commit     | 时间     | 性质                 |
| ---------- | ------ | ------------------ |
| `8df421fe` | 12月13日 | 只增加 Phase14 执行编排文档 |
| `fb4d9e46` | 12月15日 | Phase14 文档快照       |
| `39d75562` | 12月15日 | 未验收的代码暂存快照         |
| `73ad302d` | 12月15日 | 未验收的后续工作区修改快照      |

`39d75562` 和 `73ad302d` 的 commit message 都明确标记为 `[KNOWN-BAD]`。

也就是说，真正需要调查的是：

**8df421fe 之后的 Phase14 工作区代码改动，而不是 8df421fe 本身。**

这里有一个很有价值的代码历史证据：

在 8df421fe 基线中，以下 P010 接口和实现尚不存在：

- `interpolateP010Bridge`
- `rtx_ngx_bridge_interpolate_p010_ex`
- `launchNvofWarpP010`
- `interpolateP010Ex`

对应文件：

| 文件                        | 8df421fe | 当前分支    |
| ------------------------- | -------- | ------- |
| `bridge_exports.cpp`      | 971 行    | 1,529 行 |
| `p010_pack_runtime.cpp`   | 516 行    | 957 行   |
| `hw_transcode_stages.cpp` | 1,004 行  | 1,258 行 |
| `playback_pipeline.cpp`   | 539 行    | 842 行   |

因此，P010 新路径是这一轮需要重点审查的新增功能，而不是原有 RIFE/NVOFA 路径中的简单参数调整。

## **2.2 第一处重点：P010 自定义遮挡渐变混合**

涉及：

- `src/shim/ngx_bridge/bridge_exports.cpp`
- `src/shim/ngx_bridge/p010_pack_runtime.cpp`

运行时 P010 warp 使用的是 `p010_pack_runtime.cpp` 内部定义的 `kNvofWarpPtx`。

关键 PTX 代码位于该文件约 560–590 行附近。

其处理流程可以概括为：

1. 通过光流分别采样上一帧和当前帧。
2. 比较两个运动补偿采样点的亮度差。
3. 将差异转换成遮挡权重。
4. 在运动补偿混合和原始位置的普通 Crossfade 之间进行二次混合。

核心计算：

\\[ D=|Y\_{\text{prev,warp}}-Y\_{\text{curr,warp}}| \\]

\\[ w=\operatorname{clamp} \left( \frac{D-64}{128},0,1 \right) \\]

最后：

\\[ I\_{\text{out}} = (1-w)I\_{\text{motion}} + wI\_{\text{crossfade}} \\]

其中：

- \\(I\_{\text{motion}}\\)：运动补偿结果。
- \\(I\_{\text{crossfade}}\\)：同一像素坐标处的普通双帧混合。
- \\(w\\)：运动补偿结果的回退权重。

这段实现的设计意图是处理遮挡和运动不一致区域。

但它有一个非常重要的副作用：

**当两个运动补偿采样点的亮度差较大时，内核会主动把输出向普通双帧 Crossfade 拉回。**

而普通 Crossfade 对快速移动的高对比度边缘，天然就可能出现双重轮廓。

**运行机制**

高优先级嫌疑

**运动补偿结果**

通过 forward flow 估计两个时刻的对应位置。

**比较运动补偿后的亮度**

差值超过 64 后逐步增加回退权重。

**混入未运动补偿的 Crossfade**

快速移动的边缘可能重新出现双影。

为什么我认为它值得优先排查？

你的截图中，伪影主要围绕发丝、手部轮廓和水花分布，而不是整个画面统一模糊。

这些区域同时具有：

- 高频空间细节。
- 高频亮度变化。
- 较强的局部运动。
- 遮挡关系频繁变化。

这些条件正好容易触发上述回退混合策略。

**我的建议：第一个实验就是禁用这个 disagreement-based fade，只保留单纯的运动补偿 + cost 保护。**

不要先改 Flow 算法、NVOFA 参数或色调映射。

这样可以得到一个非常明确的 A/B：

| 实验 | Cost 保护 | Disagreement Fade |
| -- | ------- | ----------------- |
| A  | 保留      | 保留                |
| B  | 保留      | 禁用                |

使用同一源视频、同一帧对、同一 alpha 比较发丝和水花边缘。

假如 B 显著改善半透明重影，就已经找到一个直接贡献者。

注意，这不是建议最终删除所有遮挡保护，而是先把两个独立机制分离。

## **2.3 第二处重点：P010 Flow Grid 最近邻采样**

这是我认为块状伪影的另一个重要嫌疑。

当前 P010 inline PTX 通过：

```
gx = floor(x * flow_width / width);
gy = floor(y * flow_height / height);
```

选择光流网格单元，再读取该单元的 `SHORT2` 向量。

NVOFA 输出网格为 4×4：

\\[ W_f=\left\lceil\frac{W}{4}\right\rceil \\]

\\[ H_f=\left\lceil\frac{H}{4}\right\rceil \\]

因此，每个 flow vector 被整块 4×4 像素复用。

这会形成一个分段常量的运动场：

\\[ F(x,y)=F\_{i,j} \\]

只要相邻 cell 的流向不同，采样坐标就可能在 cell 边界发生跳变。

对于大片平滑背景，这种影响不一定明显。

但对于发丝、手指、水花等细小结构，4×4 网格的位移跳变会直接作用到轮廓附近。

**这可以解释块状变形，但不能单独解释所有半透明重影。**

更重要的是，我对比了当前 NV12 warp：

- NV12 inline PTX 会读取相邻 flow 行，并对垂直方向做插值。
- P010 inline PTX 使用最近邻读取，X/Y 两个方向都没有进行 flow field 的空间插值。

也就是说，同一套 NVOFA，两个像素格式的运动场空间重建方法并不一致。

这是一个值得修正的算法一致性问题。

建议建立：

\\[ F(x,y)= \operatorname{BilinearSample}(F\_{\text{grid}},x,y) \\]

但不能简单地认为双线性一定能解决遮挡。对于遮挡边界，它还可能把前景和背景的两个不同运动矢量平均在一起。

所以真正的设计应该是：

1. flow field 空间插值；
2. cost/confidence 参与插值；
3. 对明显不连续的运动场保留边缘保护；
4. 在可靠性不足时平滑退化，而不是整个 4×4 cell 突然切换到普通 Crossfade。

## **2.4 第三处重点：Cost 阈值 140 的硬切换**

当前代码存在：

```
cost > 140
```

当 cost 大于 140 时，P010 内核将该 flow cell 的运动位移归零。

注意，这意味着不是仅让置信度下降一点，而是整个 cell 的运动补偿被旁路。

它与前面提到的最近邻 flow field 叠加后，容易形成矩形边界。

NVIDIA 官方文档确认：

- NVOFA 的 cost 用于表达 flow 可信程度。
- cost 越高，flow 越不准确。
- NVOFA 支持 forward 和 forward-backward 两种预测方向。
- 使用 `BOTH` 时可以同时获得 backward flow。

  [image](https://www.google.com/s2/favicons?domain=https://docs.nvidia.com\&sz=32)

  docs.nvidia.com+1



但官方没有规定 `140` 是适用于所有素材、分辨率和 GPU 的通用阈值。

因此，现有阈值应当视为项目自己的经验参数，而不是 NVIDIA 提供的标准阈值。

建议至少采集：

| 变量                           | 需要观察的结果        |
| ---------------------------- | -------------- |
| cost                         | 真实发丝、水花边界上的分布  |
| forward-backward consistency | 前后向运动估计是否一致    |
| warped luma difference       | 运动补偿后的亮度差      |
| occlusion mask               | 是否形成矩形边界       |
| output error                 | 最终插帧与已知运动参考的误差 |

特别需要检查 cost 保护和 disagreement fade 是否同时作用于同一块区域。

这两种机制叠加，有可能造成非常复杂的非线性输出。

## **2.5 第四处：P010 只使用 Forward Flow**

当前 NVOFA 初始化：

```
initParams.predDirection = NV_OF_PRED_DIRECTION_FORWARD;
```

执行时仅获得 forward flow：

```
out_fwd_flow = bridge.nvof_flow_devptr;
out_bwd_flow = 0;
```

然后：

```
launchNvofWarpP010(
    ...,
    fwd_flow,
    fwd_flow,
    ...
);
```

这里必须特别澄清：

**目前的方向公式已经修复，不应再把 ISSUE-039 当作当前缺陷。**

当前 P010 warp 使用的坐标约定是：

\\[ P\_{\text{prev}}=x-\alpha F \\]

\\[ P\_{\text{curr}}=x+(1-\alpha)F \\]

这符合使用单一 forward flow 对两个时间点进行近似重建的数学约定。

但它仍然是单向运动场近似，特别是在：

- 非刚体运动；
- 快速遮挡；
- 前景穿越背景；
- 发丝相互交错；
- 水花分裂和合并；

这些情况下，forward flow 不一定能提供足够的双向对应关系。

NVIDIA NVOFA 本身支持 `NV_OF_PRED_DIRECTION_BOTH`，可以通过 backward output buffer 获取反向流场。

[image](https://www.google.com/s2/favicons?domain=https://docs.nvidia.com\&sz=32)

docs.nvidia.com



我建议做一组实验：

| 实验 | Forward | Backward | 用途         |
| -- | ------- | -------- | ---------- |
| A  | 是       | 否        | 当前基线       |
| B  | 是       | 是        | 双向 Flow    |
| C  | 是       | 是        | 加入前后向一致性判定 |

不建议不经测试就把生产模式改成 BOTH，因为这涉及显存、性能和缓冲区管理成本。

但它非常值得作为对照组。

# **三、一个已经确认的架构问题：Shot-GOP 双重状态所有权**

P1 架构缺陷

这项问题比单纯算法调参更值得修复。

## **3.1 SPEC 实际要求**

`docs/SPEC.md` §3.2 明确：

- `ShotGroupSegmenter` 是唯一分组实现。
- NVOFA 镜头分组由 Core 管理。
- 不应创建第二套分组类型。

对应：

- `include/rtx/shot_segmenter.h`
- `src/core/shot_segmenter.cpp`

## **3.2 当前实际实现**

当前 `RtxNgxBridge` 内部仍有：

```
float nvof_ema_motion = 0.03f;
```

bridge 调用：

```
evalBlockSadSceneCut(...)
```

进行第一次切镜判断。

Core 侧随后又调用：

```
evaluateShot(...)
```

进行第二次切镜判断。

执行顺序是：

**Core**

计算当前 pair 是否应该禁用 temporal hints。

**NGX Bridge**

计算 Block SAD，并通过自己的 EMA 判断切镜。

**NVOFA Warp**

Bridge 自己决定是否执行运动补偿。

**Core**

再次读取 Block SAD，用 `evaluateShot()` 更新另一份状态。

这意味着：

- Bridge 有一份 EMA。
- Core 有一份 `ShotGroupSegmenter`。
- 两套状态都认为自己可以决定是否发生切镜。
- Core 的正式决策发生在当前 pair 已经被 Bridge 插值之后。

这是设计上的所有权倒置。

即使两个算法当前阈值基本一致，EMA 初始状态、更新时机、失败路径也可能使它们逐渐分叉。

## **3.3 应如何收敛**

建议恢复明确的两阶段职责。

| 模块          | 唯一职责                          |
| ----------- | ----------------------------- |
| Bridge      | 提取 NVOFA flow、cost、block SAD  |
| Core        | 唯一拥有 ShotGroupSegmenter 和切镜状态 |
| Bridge Warp | 接受 Core 的决策，执行或旁路 warp        |
| RIFE        | 保持原有独立历史与判断机制                 |

推荐调用结构：

```
Core
  |
  v
Bridge AnalyzePair
  |
  +-- Flow
  +-- Cost
  +-- Block SAD
  |
  v
Core evaluateShot
  |
  +-- HardCut -> Endpoint Copy
  |
  +-- Continuous -> Bridge Warp
  |
  v
VSR / Encoder
```

注意：不能只是把 `nvof_ema_motion` 改个名字。

需要真正消除 Bridge 的第二套分组决策状态。

同时，当前生产代码还有一个错误处理问题：

在 `bridge_exports.cpp` 中，Block SAD 的以下操作存在忽略返回结果的情况：

- `memAlloc`
- `memsetD32Async`
- `launchEvalBlockSad8x8`
- `stream_synchronize`

这些调用出现失败时，代码并不总是立即返回错误。

这可能使切镜保护实际失效，却继续执行 NVOFA Warp。

这与 Phase14 的禁止静默降级原则不一致。

**应当让检测失败成为明确的错误路径，不能把缺失检测数据当作正常运动场。**

# **四、测试覆盖存在的关键盲区**

## **4.1 现有 P010 测试实际上只验证了位深**

文件：

`tests/test_playback_session.cpp`

测试：

`playback_p010_interpolation_keeps_ten_bits`

当前设计：

- 64×64 P010；
- 均匀亮度平面；
- 两帧内容完全一致；
- 检测不同 alpha 下结果是否一致；
- 用 341、343 两个 10-bit 数值验证中点 342。

测试注释还明确说明：

> Uniform planes keep the result independent of the estimated flow.

也就是测试主动规避了光流对结果的影响。

它能够验证：

- P010 是否正确读写；
- 低位精度是否保留；
- 插帧结果是否进行正确的数值混合。

但它无法验证：

- 光流方向；
- 4×4 网格边界连续性；
- 运动目标的重影；
- 高 cost 遮挡；
- disagreement mask；
- 发丝和水花边缘；
- 场景切换对实际 warp 的阻断。

因此，190/0 的自动化结果不能证明 P010 光流画质正确。

## **4.2 必须增加的测试**

建议建立真正的、可注入 flow vector 的 warp 测试。

这非常重要：不应该让 NVOFA 硬件估计成为所有数学正确性测试的前置依赖。

**建议的确定性测试矩阵**

| 测试素材       | 已知运动      | 目标           |
| ---------- | --------- | ------------ |
| 单色平面       | 0         | 基础稳定性        |
| 棋盘格        | 1 px 平移   | 亚网格运动        |
| 黑白硬边矩形     | 4 px 平移   | Flow cell 边界 |
| 细线/发丝模拟图   | 1–8 px 平移 | 高频轮廓         |
| 遮挡矩形       | 前景覆盖背景    | 遮挡边缘         |
| 粒子/水滴模拟图   | 非刚体局部变化   | 高动态细节        |
| 两个相反方向运动物体 | 局部不同 flow | Flow 场冲突     |

**每个运动测试至少覆盖：**

- alpha = 0.25、0.5、0.75
- NV12 与 P010
- Flow grid cell 内部与 cell 边界
- Cost 低、中、高
- Disagreement 低、中、高

最关键的验收方式是：

- 对已知平移计算位移误差；
- 对静止背景计算像素误差；
- 对运动目标边缘计算边缘定位误差；
- 对遮挡区域计算双影面积。

这样就能够把算法错误和 NVIDIA 硬件流估计误差分开。

## **4.3 实际视频验收**

在确定性测试通过后，再测试你的实际素材。

至少保留三组固定素材：

1. 真人发丝、头发随身体运动。
2. 水花、喷溅、细小飞散粒子。
3. 人物与复杂背景快速交错。

在同一时间线上生成：

- RIFE；
- NVOFA NV12；
- NVOFA P010 当前版本；
- NVOFA P010 移除 disagreement fade 的版本；
- NVOFA P010 双向 flow 对照版本。

不能只检查帧数、平均 FPS 和是否能够解码。

必须保存同一帧的无损输出，直接比较像素和边缘。

# **五、Phase 14 架构与第一性原理审查**

这里不重复已经修复的历史问题，只列出当前仍值得处理的事项。

## **5.1 P010 有三份实现，运行时却只认其中一份**

P1

目前存在：

| 实现         | 文件                      | 状态                  |
| ---------- | ----------------------- | ------------------- |
| CUDA C++   | `p010_pack.cu`          | 存在                  |
| PTX 文件     | `p010_pack.ptx`         | 存在                  |
| Inline PTX | `p010_pack_runtime.cpp` | 实际 NVOFA warp 运行时加载 |

真正启动 `rtx_nvof_warp_p010` 的是第三份。

`p010_pack_runtime.cpp` 使用：

```
constexpr const char kNvofWarpPtx[] = ...
```

然后通过 CUDA Driver API 加载。

所以有一个非常危险的工程事实：

**你即使修改了&#x20;**`p010_pack.cu`**&#x20;并重新生成&#x20;**`p010_pack.ptx`**，也未必改变生产运行时的 NVOFA P010 warp。**

三份实现可以各自发生漂移。

建议：

- `.cu` 保留唯一算法源码；
- CMake 统一生成 PTX；
- PTX 统一嵌入资源；
- runtime 只负责按符号加载和启动；
- 删除 inline PTX 字符串。

这不是单纯的代码美观问题，而是为了确保生产代码与被审查代码相同。

## **5.2 NVOFA 与 RIFE 的公共代码应共享，状态不能混用**

当前 `rife_pack_runtime.h` 有：

- `launchEvalBlockSad8x8`
- `evalBlockSadSceneCut`

它们具有 MIT 许可，可以被多个算法后端调用。

这不意味着 RIFE 与 NVOFA 应共享相同的状态机。

应当区分：

| 内容                       | 可以共享 | 应独立 |
| ------------------------ | ---- | --- |
| CUDA SAD kernel          | 是    |     |
| Block SAD 数据格式           | 是    |     |
| 通用统计工具                   | 是    |     |
| RIFE EMA                 |      | 是   |
| NVOFA ShotGroupSegmenter |      | 是   |
| RIFE 时域管理                |      | 是   |
| NVOFA temporal hints     |      | 是   |

SPEC 要求 RIFE 路径物理隔离，不能为修复 NVOFA 而改变 RIFE 的模型、张量和时序语义。

当前处理方向仍然应该保持 RIFE 完全不动。

## **5.3 PipelinePlan 存在未接线抽象**

文件：

`include/rtx/hw_transcode.h`

目前存在：

- `PipelinePlan`
- `evaluatePipelinePlan()`

但当前生产调用链没有实际消费它。

仓库之前的独立审计报告 `docs/phase14/09_...` 已经指出这个问题。

而项目仍保留 GUI/WebUI 管线卡片模型，存在一套状态推导和另一套计划生成的可能。

第一性原理上应当只有一个确定的拓扑来源：

```
Profile
  |
  v
Validated Pipeline Plan
  |
  +-- UI 展示
  |
  +-- Engine 执行
  |
  +-- Logging / Telemetry
```

不要让 UI 自己推导一份管线顺序、Core 再推导另一份执行顺序，最后通过比较两份由同一个 Profile 产生的数据来宣称具有双层校验。

对于 RIFE 固定 FG-first 的限制，按当前 SPEC 记录为后端能力约束即可，不必伪造两种后端都能自由执行所有拓扑。

## **5.4 第一性原理：Bridge 不应该知道整个播放器的状态策略**

当前 `bridge_exports.cpp` 同时承担：

- NVIDIA NVOFA SDK 动态加载；
- NVOFA session 生命周期；
- P010→NV12 staging；
- SAD 检测；
- EMA 场景切换判断；
- 输出端点复制；
- P010 flow warp；
- block SAD 数据保存；
- 查询场景切换事件；
- RIFE/NGX 相关 C ABI 协调。

它已经变得过于集中。

这里并不是简单地建议重新创建一个 `NvofEngine` 类。

Phase 14 的类型预算只有 35，当前已经占用 34。

真正应该收敛的是职责：

**Bridge 是硬件能力边界，Core 是应用状态和策略所有者。**

一个合理的接口应当让 Bridge 提供可靠的计算结果，而不是将 Core 的 Shot-GOP 决策隐藏在 Bridge 内部执行。

# **六、C++ 与 CMake 代码膨胀审计**

## **6.1 实际增量统计**

以下基于 GitHub 对比 `8df421fe` 到当前分支的差异，排除了 WebUI 文件。

**C++ / CMake 增量**

# **+4,343**

新增行

# **−2,356**

删除行

# **+1,987**

净增加

按模块：

| 模块                 | 新增    | 删除  | 净增加  |
| ------------------ | ----- | --- | ---- |
| Core               | 1,271 | 925 | +346 |
| NGX Bridge         | 1,179 | 627 | +552 |
| GUI                | 823   | 176 | +647 |
| Include            | 748   | 190 | +558 |
| CLI                | 132   | 112 | +20  |
| CMake              | 118   | 83  | +35  |
| IO                 | 17    | 55  | -38  |
| NVIDIA Shim Loader | 21    | 121 | -100 |

其中，新增规模最大的文件：

| 文件                        | 净增加  |
| ------------------------- | ---- |
| `bridge_exports.cpp`      | +558 |
| `p010_pack_runtime.cpp`   | +441 |
| `playback_pipeline.cpp`   | +303 |
| `hw_transcode_stages.cpp` | +254 |
| `workstation_canvas.cpp`  | +226 |
| `ui_node.cpp`             | +318 |

这不能直接说明 Phase 14 的工作没有价值。

例如 `ui_node.cpp` 是明确的新 GUI 能力，播放器增强和 P010 插帧也都是实质功能。

真正的问题是：**Bridge 层一次性加入了过多重复和复杂的实现机制。**

## **6.2 应当优先清理的重复实现**

| 项目                      | 当前情况                     | 建议             |
| ----------------------- | ------------------------ | -------------- |
| P010 warp               | `.cu/.ptx/inline PTX` 三份 | 收敛为唯一源码        |
| CUDA `launchChecked`    | P010 与 RIFE 各自实现         | 归并             |
| CUDA 函数表                | Core 与 Bridge 多套动态解析     | 按边界统一          |
| `executableDirectory()` | 多处重复                     | 保留统一实现         |
| `copyText()`            | 两份实现，安全性不同               | 统一 UTF-8 安全实现  |
| JSON 转义                 | 多份实现                     | 统一             |
| UTF-8/UTF-16            | 至少六份转换逻辑                 | 统一到 `rtx::str` |
| 整数解析                    | 多处 `stoi/from_chars`     | 统一校验语义         |
| Preview Ring            | 三条初始化/重建路径               | 统一容量与初始化逻辑     |
| 设备信息填充                  | probe/enumerate 重复       | 提取唯一逻辑         |

这些问题在当前 Phase14 的 `09` 号审计文档中已有相应清单，其中部分旧项目已清理，不能直接把旧报告所有项目都当成现状。

特别值得注意的是：当前分支已经删除原来的独立 `NvofEngine` 文件，这属于类型预算压缩，但不能因此认定所有职责都已合理收敛。当前实现把 NVOFA 状态与其他 Bridge 状态继续堆在 `RtxNgxBridge` 中，仍需要检查模块职责。

## **6.3 CMake 存在几个明确问题**

建议修复

**问题 A：PTX Header 重复生成**

`CMakeLists.txt` 同时使用：

```
execute_process(...)
```

和：

```
add_custom_command(OUTPUT ...)
```

处理同一个 PTX Header。

这导致：

- configure 阶段生成一次；
- build 阶段又定义一套生成规则；
- 构建系统与配置系统重复表达同一个任务。

建议只保留 `add_custom_command`，让构建依赖正确描述生成关系。

**问题 B：RIFE Bucket 文件命名不一致**

这是当前树中的实际问题。

`include/shim/rife_bucket.h` 和 `cmake/EnsureRifeEngine.cmake` 已经采用：

- ultra
- wide
- square
- tall

但是 `CMakeLists.txt` 的模型复制和 staging 循环仍然使用：

- landscape
- portrait
- legacy

这意味着运行时支持四桶模型，但是构建和模型部署仍残留旧名单。

应当将模型文件名改为单一数据来源，而不是让 C++ 与 CMake 各自维护名单。

**问题 C：NVIDIA DLL 重复复制**

`CineRTX` 的 POST_BUILD 和 `rtx_stage_ngx_plugin` 都有将 `_rtx_ngx_root_files` 复制到产品目录的行为。

应当明确 staging 的唯一所有者，避免相同任务出现两套定义。

**问题 D：编译器警告压制**

当前非 MSVC 配置中存在：

```
-Wno-unused-function
```

该选项被多个 target 使用。

这会掩盖未使用的内部函数，使得当前代码膨胀问题更难通过编译器自然暴露。

建议移除全局屏蔽，确实需要抑制的第三方兼容代码再做最小范围例外。

**问题 E：非 Windows 分支并不完整**

当前 CMake 存在非 Windows 的 NGX Bridge source 分支，但 `bridge_exports.cpp` 仍包含大量 Win32 相关实现，且非 Windows 的 source list 不包括 `d3d12_interop.cpp`。

如果项目实际只支持 Windows，应当明确声明 Windows-only 并在配置阶段拒绝其他平台，而不是保留一个无法完整链接的伪跨平台分支。

## **6.4 需要避免误清理的旧问题**

另有一些历史审计条目在当前分支已经发生变化：

| 历史问题                                      | 当前状态                              |
| ----------------------------------------- | --------------------------------- |
| `ShotGroupSegmenter::evaluateShot` 没有生产调用 | 已接入生产调用                           |
| `NvofEngine` 独立 PImpl                     | 已被扁平化                             |
| VRAM 假调度                                  | ISSUE-035 已记录移除                   |
| Audio Graph 空接线                           | ISSUE-035 已记录移除                   |
| `AuditSloc` 未扫描 CUDA/PTX                  | 当前 AuditSloc 已扫描 `.cu/.ptx/.hlsl` |
| `ShotGroupSegmenter` 整体未接线                | 已不成立，但 Bridge/Core 双重决策仍存在        |

这些旧问题不应重复进入返工任务。

# **七、NVOFA 路径建议的最终结构**

我建议不要继续在现有 PTX 上添加更多局部保护分支。

应当把 NVOFA 插帧重新定义为几个独立、可验证的步骤：

**1. Input Preparation**

NV12 直接输入；P010 转换成 NVOFA 支持的 NV12 8-bit 视图。

**2. NVOFA Flow Estimation**

产生 Forward Flow、Cost；可选 Forward + Backward Flow。

**3. Core Shot-GOP Decision**

唯一的镜头分组状态所有者，决定是否允许 Warp。

**4. Motion Field Reconstruction**

空间插值、Flow Consistency、Confidence。

**5. Pixel Warp**

按统一坐标约定处理 NV12/P010。

**6. Output Validation**

检查输出范围、边缘连续性、遮挡区域，交付后续 VSR/编码。

关键原则：

- Core 决定场景状态。
- Bridge 只负责硬件计算。
- CUDA/PTX 只有一个算法源。
- NV12/P010 尽可能共用相同的 flow field 重建与遮挡策略。
- 不存在无法解释的隐式 Crossfade 回退。
- 所有硬件 API 错误都必须显式报告。

# **八、建议的实际修复顺序**

不要并行改动以上所有模块。否则重新引入伪影时，很难知道是哪个修改导致的。

| Wave | 内容                        | 验收结果              |
| ---- | ------------------------- | ----------------- |
| A    | 禁用 P010 disagreement fade | 确认半透明重影是否明显改善     |
| B    | 增加可注入 Flow 的确定性测试         | 确认 P010 Warp 数学正确 |
| C    | Flow Grid 空间重建            | 确认块状边界是否消失        |
| D    | 双向 Flow 对照实验              | 确认单向 Flow 的遮挡误差   |
| E    | 合并 Shot-GOP 状态所有权         | Core 唯一状态决策       |
| F    | PTX/CUDA 单一来源             | 运行时和源码完全一致        |
| G    | CMake 与重复 helper 清理       | 代码与构建复杂度下降        |

**不要把 A、B、C 同时修改。** 第一轮只做 A/B，其结果非常有判别价值。

# **九、最终结论**

我对本轮审查的判断如下。

**第一，伪影最值得优先调查的是 P010 内核中的 disagreement-based occlusion fade。**

它在高亮度差、高运动边缘处主动将运动补偿结果向普通 Crossfade 拉回，具有产生半透明重影的直接机制。4×4 flow grid 的最近邻采样和硬 cost 保护则是块状伪影的重要嫌疑。

**第二，历史 P010 流向错误已经修复。**

ISSUE-039 的 `sub → add` 修复不能再次作为本轮返工内容。当前公式在单向 flow 假设下是合理的。

**第三，Phase14 最大的架构问题之一是 Core/Bridge 双重 Shot-GOP 决策。**

这直接违背 SPEC 的唯一分组状态所有权要求。应当先统一状态所有者，而不是继续增加检测器。

**第四，代码膨胀不是简单由新功能造成。**

C++/CMake 净增加约 1,987 行，其中大量增加集中在 Bridge 与运行时 PTX。多份算法实现、重复 CUDA Loader、重复辅助函数和 CMake 生成/部署逻辑，是实际可以压缩的部分。

**第五，当前分支应继续作为调试基线，不应该作为已验收交付。**

原因不只是 commit message 标记 `KNOWN-BAD`，更在于画质验证仍然缺少真正能够识别 flow warp 错误的确定性测试。

参考资料：

- [当前 debug 分支](https://github.com/zhaotong96/CineRTX/tree/wip/debug-artifacts?utm_source=chatgpt.com)
- [项目 SPEC](https://github.com/zhaotong96/CineRTX/blob/wip/debug-artifacts/docs/SPEC.md?utm_source=chatgpt.com)
- [ISSUES 历史缺陷记录](https://github.com/zhaotong96/CineRTX/blob/wip/debug-artifacts/docs/ISSUES.md?utm_source=chatgpt.com)
- [NVIDIA NVOFA Programming Guide](https://docs.nvidia.com/video-technologies/optical-flow-sdk/nvofa-programming-guide/index.html?utm_source=chatgpt.com)

**我的建议是先只处理 P010 warp 的 A/B 实验和确定性流场测试。** 在这两项确定之前，不要继续扩大 Shot-GOP、遮挡保护或 PTX 的复杂度。