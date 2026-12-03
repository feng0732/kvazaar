# Kvazaar 块级 VAQ、CU-tree 与 ROI 增量 QP 对画质分配与码率预测的联合影响分析

> 分析基于当前工作区源码（分支 `task/359`，HEAD `87bc64e`）。所有结论均给出 `文件:行号` 依据，便于复核。

## 1. 三个机制各自做什么

### 1.1 块级 VAQ（Variance Adaptive Quantization）

VAQ 在每帧开始时、码控选完帧级 QP **之前**计算，产物是每个 CTU（及可选的每个 32×32 量化组）的空间 QP 偏移，存入 `frame->aq_offsets[]`（`encoderstate.h:218`）。

有两种方差口径（`encoderstate.c:1742-1833`）：

- `KVZ_VAQ_CTU`（默认）：对整个 64×64 CTU 求方差，
  `offset = 0.1·vaq · (log(lcu_var) − log(frame_var))`（`encoderstate.c:1828`）。
- `KVZ_VAQ_BLOCK`（`--vaq-mode block`）：对 16×16 小块求 `log(1+var)`，CTU 偏移取其覆盖块的均值与全帧均值之差，强度同为 `d = 0.1·vaq`（`encoderstate.c:1467-1517`）；同时填充 32×32 版本 `vaq_offsets32[]`。

语义：纹理/方差高于全帧均值的块得到**正偏移（更高 QP、更少码率）**，平坦区域得到负偏移（更低 QP）。VAQ 偏移只做空间再分配，**没有做零均值约束**，因此可能改变整帧的平均 QP（见第 4 节）。

### 1.2 CU-tree（时域块重要性传播）

CU-tree 在 lookahead 线程中完成，需要 `--lookahead`（`encoder.c:273-300`：启用 CRF/ABR/显式 cutree 时 lookahead 自动置 20；lookahead=0 时 cutree 被强制关闭）。

1. 低分辨率（半分辨率、8×8 低清块 ≈ 全分辨率 16×16）做廉价 intra/inter 搜索，得到每块 `intra`、`inter` 代价与运动向量（`lookahead.c:736-759`）。
2. 沿运动向量把"后继块从参考块继承的信息量"反向传播：
   `amount = (intra + prop)·(intra−inter)/intra`，按亚像素位置双线性加权累加到参考帧的 `prop[]`（`lookahead.c:1004-1050`）。
3. 每个 CTU 的偏移为
   `offset = −cutree_strength · mean(log2((intra+prop)/intra))`，
   然后**减去全帧均值并裁剪到 ±4.0**（`LA_CUTREE_MAX_OFFSET`，`lookahead.c:1056-1094`）。被大量引用的块 `prop` 大 → 负偏移 → 更低 QP。
4. `--cutree-qg32` 时额外生成 32×32 粒度的 `qg_offsets[]`（`lookahead.c:1219-1225`）。

两个关键性质：

- **零均值**：减均值操作（`lookahead.c:1086-1092`）使 CU-tree 在设计上只改变帧内码率分布、不改变帧级 QP。注释明确说明帧级时域适配已由 GOP QP offset 承担，叠加帧级分量反而损害效率。
- **只作用于参考帧**：合并偏移时检查 `is_ref`（`encoderstate.c:1957-1964`）。非参考图片（含 adaptive-GOP 的 flash 图片）的 `ctu_offsets` 不被加入，这些块拿不到时域重要性偏移。

### 1.3 ROI 增量 QP

ROI 是应用通过 `kvz_picture.roi.roi_array`（或 `--roi` 文件）提供的、按 CTU 网格索引的 **int8 增量 QP 表**（`kvazaar.h:622-623`，读取在 `encoderstate.c:1627-1695`，值域裁剪到 ±51）。它是用户显式意图，优先级最高（见第 2 节）。360 ERP 的 `--erp-aqp` 也复用同一条 ROI 数组通路（`encoderstate.c:1573-1624`）。

## 2. 实际 QP 与率失真代价是如何被共同决定的

### 2.1 偏移的合并顺序（帧初始化阶段）

`encoder_state_init_new_frame()` 中的顺序（`encoderstate.c:1741-1992`）：

1. 先算 VAQ，写入 `aq_offsets[]`（两种模式之一）。
2. 若启用 cutree：
   - 未启用 VAQ 时先把 `aq_offsets[]` 清零（`encoderstate.c:1954-1956`）；
   - 参考帧再把 `la->ctu_offsets[i]` **逐项相加**到 `aq_offsets[i]`（`encoderstate.c:1960-1964`）。
   - 即 CTU 级最终偏移 = **VAQ 空间偏移 + CU-tree 时域偏移（仅参考帧）**，两者是线性叠加，没有联合归一化。
3. `cutree_qg32` 下构造 `aq_offsets32[]`：VAQ 的 32×32 分量 + CU-tree 分量；其中 CU-tree 分量取 CTU 与 32×32 偏移的中点 `ctu + 0.5·(q−ctu)` 以抑制噪声（`encoderstate.c:1965-1991`）。
4. 然后才调用帧级码控选 `frame->QP` / `frame->lambda`（`encoderstate.c:1999-2012`）。

### 2.2 每个 LCU/CTU 的最终 QP：两条互斥的代码路径

worker 线程按 `rc_algorithm` 分流（`encoderstate.c:673-684`）：

| rc_algorithm | 每块入口 | ROI 是否生效 |
|---|---|---|
| `no-rc` / `lambda` / `abr` | `kvz_set_lcu_lambda_and_qp` | 是，且抢占码控分支 |
| `oba` | `kvz_set_ctu_qp_lambda` | **否（ROI 被静默忽略）** |

**路径 A：`kvz_set_lcu_lambda_and_qp`（`rate_control.c:1506-1597`）**

- 若存在 ROI 数组（`rate_control.c:1512-1529`）：直接 `state->qp = frame->QP + dqp`，再由 `qp_to_lambda` 反算 lambda。**整个 R-lambda 逐 LCU 码控分支被跳过**——目标码率在这一层不再参与该 CTU 的 QP 决策。
- 否则若为 lambda 码控：用该 LCU 自己的 `rc_alpha/rc_beta` 与分配到的目标比特算 lambda（`rate_control.c:1530-1566`）；ABR/无码控则直接继承帧级 QP/lambda。
- 最后（`rate_control.c:1578-1596`），无论上面哪条分支，只要 `vaq || cutree`，都再叠加 `round(aq_offsets[id])`，裁剪到 `frame->QP ± KVZ_QP_DELTA_MAX/2`（8bit 下约 ±12/±13，`global.h:473-474`）与 [0,51]，并**用最终 QP 重新计算 lambda**：`lambda = 0.57·2^((qp−12)/3)`（`rate_control.c:681-694`）。

因此在 ROI + VAQ/cutree 组合下，单个 CTU 的实际 QP 是三层之和：
`qp = frame->QP + roi_dqp + vaq_offset + cutree_offset`（ROI 与 aq 偏移都会生效，逐层相加）。

**路径 B：`kvz_set_ctu_qp_lambda`（OBA，`rate_control.c:696-830`）**

- 先用 R-lambda 模型解出该 CTU 的目标比特 `get_ctu_bits()` 与 `est_lambda/est_qp`，含邻块/帧级 lambda 裁剪（`rate_control.c:736-799`）。
- 然后同样在 `vaq || cutree` 时叠加 `aq_offsets` 并重算 lambda（`rate_control.c:809-829`）。
- **该函数没有任何 ROI 判断**。OBA 模式下 ROI 数组唯一的间接影响是把 `max_qp_delta_depth` 置 0（`encoderstate.c:1835-1841`）以及在 PPS 里打开 `cu_qp_delta_enabled_flag`（`encoder_state-bitstream.c:601-605`），但 dqp 数值本身从不被读取。

**32×32 量化组路径 `kvz_set_qg_qp_lambda`（`rate_control.c:1400-1418`）**：在 `search_cu()` 进入 depth-1 CU 时调用（`search.c:1252-1266`），但开头三条件之一就是 ROI 存在即 `return`（`rate_control.c:1403-1406`）。即 **ROI 与 cutree-qg32 互斥**：有 ROI 时 qg32 在帧初始化阶段就不会开启（`encoderstate.c:1835`）。

### 2.3 率失真代价用的是哪个 lambda

RDO 代价 `J = D + λ·R` 中的 λ 一律取 `state->lambda`（`search.c:390, 488, 661, 1080`；`rdo.c:510-567, 954-1019` 等），而 `state->lambda` 在 AQ/ROI 调整后已被 `qp_to_lambda()` 用最终 QP 覆盖（`rate_control.c:822, 1591, 1416`）。`lambda_sqrt` 也同步重算，psy-rd/系数代价随之改变（`rdo.c:426-427`）。

结论：**实际参与模式决策的 λ 与最终量化 QP 严格对应（同源于 `qp_to_lambda`），但它不再等于码控模型输出的那个 λ**（模型 λ 经 `lambda_to_qp` 取整成 QP 后又被偏移改写，见第 3 节的量不一致问题）。最终 QP 还通过 HEVC 的 `cu_qp_delta` 语法写入码流（`encode_coding_tree.c:567-590`），QP 预测值由相邻量化组导出（`encoderstate.c:2203-2224`）。

## 3. 码率模型使用的量与实际编码量是否相同

**核心结论：三套码率/质量模型在参数拟合与预测时使用的都是 AQ/ROI 调整之前的 λ，而实际 RDO 与量化用的是调整之后的 λ/QP。模型看到的"控制量"和编码器真正执行的"控制量"不是同一个量。**

### 3.1 OBA 的 R-lambda 模型（`--rc-algorithm oba`）

模型形式（每 CTU、每 GOP 层一组 C、K，初值 C=5.0、K=−0.1，`rate_control.c:77-83`）：

- 比特—失真关系 `D = C·bpp^K`，拟合公式 `K = −bpp·λ/D`、`C = D/bpp^K`（`rate_control.c:864-892`）。
- 帧级同形式 `update_pic_ck`（`rate_control.c:833-861`）。

帧后更新 `kvz_update_after_picture()`（`rate_control.c:911-1015`）取的是：

- `bpp`：该 CTU **实际**产生的比特 `ctu->bits`（`encoderstate.c:794` 记录的真实码流字节）；
- `distortion`：源与重建的**实际** MSE（`rate_control.c:944-953`）；
- `lambda`：`ctu->lambda`——这是调整前、模型自己算出的 `est_lambda`（赋值在 `rate_control.c:805`，AQ 改写发生在其后的 809-829 行，改写结果只存入 `adjust_lambda`）。

于是拟合在 `(真实 bpp, 真实 D, 未调整 λ)` 三元组上进行。启用 VAQ/cutree 后，真实 bpp/D 是用 `adjust_lambda` 编码得到的，模型却把它们归因到 `ctu->lambda`，K、C 被拟合到一个系统性偏差的工作点上。帧级层面同样：`lambda` 取各 CTU **未调整** λ 的平均（`rate_control.c:955`），与整帧实际平均 QP 不符。

统计文件的差异也佐证了这一点：写出的 QP/lambda 在有调整时记录 `adjust_qp/adjust_lambda`，否则记录 `qp/lambda`（`rate_control.c:959-960`），而模型训练固定用后者。

预测方向同样脱节：`kvz_estimate_pic_lambda()` 的逐 CTU 比特分配权重 `calculate_weights()`（`rate_control.c:478-492, 556-596`）和 `get_ctu_bits()`（`rate_control.c:603-679`）完全基于 C/K 模型，**不读取 `aq_offsets`**。AQ 在比特分配完成之后才改 QP，因此模型预期的每块比特与 AQ 重分配后的实际比特之间没有闭环，只能靠下一帧的 C/K 自适应被动吸收。

### 3.2 传统 lambda 码控（`--rc-algorithm lambda`）

模型 `λ = α·bpp^β`（`rate_control.c:1439, 1548`），参数更新 `update_parameters()`（`rate_control.c:145-160`）。逐 LCU 更新传入的是 `lcu->lambda`（`rate_control.c:1535-1539`）——同样是 AQ 调整前的值（AQ 段在 `rate_control.c:1578` 之后）。ROI 分支下 `lcu->lambda` 在 1527 行被设为 ROI 反算值、随后又在 1591 行被 AQ 覆盖，存入 `lcu->lambda` 的是"ROI 后、VAQ/cutree 前"的中间值，与真实 RDO λ 仍不一致。帧级 `update_parameters`（`rate_control.c:1430-1434`）用 `frame->lambda`（帧级、无任何块偏移）对比特流总长度拟合，块级再分配对它完全不可见。

### 3.3 ABR 模型（默认 `--rc-algorithm abr`）与 CRF

这是唯一在文档注释中显式声明的模型（`rate_control.c:1090-1102`）：

`bits = k · complexity / qscale^γ`，γ=`ABR_GAMMA`=1.3（`rate_control.c:1062`）。

- 复杂度 `complexity` 来自 lookahead 的低清 inter/intra 代价 `la->cost / la->intra_cost / la->blurred_cost`（`rate_control.c:1202, 1246-1247`），是**帧级标量**，不含任何块内空间分布信息。
- `qscale` 只由**帧基 QP** 转换：`abr_qscale = qp_to_qscale(base_qp)`（`rate_control.c:1198`），`base_qp` 产生于 `kvz_set_picture_qp_abr()`（`rate_control.c:1288-1397`）。VAQ/cutree/ROI 对块 QP 的修改都发生在更下游的 per-LCU 阶段，**不进入 `qscale`，也不进入 k 的拟合**：`k = bits·qscale^γ/cost`（`rate_control.c:1132`）。
- 模型自适应只靠每帧一个 k（按 GOP 位置分类，EMA 速度 0.3，`rate_control.c:1118-1153`）。块级 AQ 造成的码率漂移被笼统吸收进对应 GOP 类别的 k 中，VBV 仿真（`vbv_limit_qscale`，`rate_control.c:1230-1285`）同样只用帧级 cost/qscale 预测，对块级偏移无感知。

CRF（无 bitrate）的帧 QP 为 `crf + 6(1−qcomp)·log2(blurred_cost/base)`（`lookahead.c:1231-1234`），也是纯帧级量；其 VBV 路径复用 ABR 模型（`rate_control.c:1453-1461`），块级 AQ 同样不在模型内。

### 3.4 量一致性汇总

| 模型 | 预测/拟合使用的 λ 或 QP 量 | 是否包含 VAQ | 是否包含 CU-tree | 是否包含 ROI | 实际 RDO 用量 |
|---|---|---|---|---|---|
| OBA R-lambda（C/K） | `ctu->lambda` / `frame->lambda`（调整前） | 否 | 否 | 否（ROI 路径不存在） | `adjust_lambda` |
| lambda（α/β） | `lcu->lambda`（调整前/中间值） | 否 | 否 | 部分（中间值） | 重算后的 `state->lambda` |
| ABR（k, qscale） | 帧基 QP 的 qscale | 否 | 否 | 否 | 块级最终 QP |
| CRF | lookahead 复杂度 → 帧 QP | 否 | 否（帧级仅 GOP offset） | 否 | 块级最终 QP |

即：**没有任何一套码率模型把 VAQ/CU-tree/ROI 产生的实际块 QP 作为自变量**。真实比特与失真会回流，但被归因到错误的（调整前）控制量上，模型靠逐帧/逐 GOP 的参数自适应间接收敛，而非显式建模这些偏移。

## 4. 不同启用组合下无法同时保证的目标

### 4.1 ROI + OBA：ROI 质量目标失效（静默，无告警）

`cfg.c:1951-1959` 只校验 bitrate 与 rc_algorithm 的配对，**没有任何配置拒绝 ROI+OBA**。但 OBA 的 per-CTU 入口 `kvz_set_ctu_qp_lambda` 不读 ROI 数组，dqp 被完全忽略。用户以为 ROI 区域被降 QP 增质，实际码流中该区域 QP 只由 R-lambda + VAQ/cutree 决定。
→ **"ROI 主观画质保证"与"OBA 精确码率控制"无法同时得到**；要 ROI 必须用 no-rc/lambda/abr 路径。

### 4.2 ROI + 任意码率控制：区域质量目标与帧/ GOP 码率目标无闭环

在 lambda 路径下 ROI 分支直接返回（`rate_control.c:1512-1529`），该 CTU 的 R-lambda 比特分配被旁路。整帧目标比特仍由帧级 α/β 决定，但 ROI dqp（最大 ±51）不受 `KVZ_QP_DELTA` 裁剪保护——注意 ROI 分支只做 `CLIP_TO_QP`，没有做 AQ 段那种相对 `frame->QP` 的半幅裁剪（对比 `rate_control.c:1526` 与 `1589`）。大面积强负 dqp 可显著超支，码控只能在**后续帧**通过 α/β 或 ABR 的 rate_factor 纠正（`rate_control.c:1430, 1349-1369`），当前帧的码率/VBV 合规性没有任何机制保证。
→ **"逐 ROI 区域的画质下限"与"当前帧码率上限/VBV 不溢出"不能同时严格保证**，只能事后补偿。此外 ROI dqp 与 VAQ/cutree 在线性叠加（第 2.2 节），三者方向冲突时没有仲裁，区域实际 QP 可能偏离用户意图。

### 4.3 VAQ/cutree + OBA/lambda：模型失配下的码率精度与 AQ 画质再分配互相拖累

如第 3 节，模型在调整前 λ 上拟合、在调整后 λ 上编码。CU-tree 偏移零均值（`lookahead.c:1086-1092`），对整帧总码率近似中性，主要损害**逐 CTU 比特预测精度**（`get_ctu_bits` 的权重与 AQ 后的实际花费系统性不符，靠 `solve_cubic_equation` 迭代与邻块裁剪 `rate_control.c:744-798` 兜底）。VAQ 偏移**不零均值**，会平移整帧平均 QP，直接污染帧级码率预测，且偏差方向随内容（纹理占比）变化，固定的 EMA/学习率（0.1/0.05、`ABR_K_ALPHA=0.3`）无法完全跟踪。
→ **"块级 AQ 带来的空间/时域画质优化"与"CTU 级、甚至帧级码率预测的无偏性"不可兼得**；AQ 强度越大，模型工作点偏移越大。

### 4.4 cutree-qg32 + ROI：32×32 粒度目标不可用

`encoderstate.c:1835` 与 `rate_control.c:1403-1406` 双重保证：存在 ROI 时 qg32 关闭并回退到 CTU 粒度（`max_qp_delta_depth=0`）。
→ **"ROI 增量 QP"与"32×32 量化组的细粒度时域 QP"无法同时启用**。

### 4.5 CU-tree 的参考帧限制：非参考帧的时域画质目标不存在

CU-tree 偏移只加到 `is_ref` 图片（`encoderstate.c:1957-1964`）。adaptive-GOP 中的 flash/非参考图片、低时延 GOP 中不被引用的图片只拿到 VAQ 空间偏移。
→ 对非参考图片，**"按时域传播重要性分配码率"这一目标本身不生效**，无法保证这些图片中被未来间接依赖的区域获得优待（结构上它们也不会被依赖，属设计取舍，但意味着 cutree 的画质承诺仅覆盖参考帧）。

### 4.6 CRF/ABR + VBV + 强块级 AQ：恒定质量与缓冲安全边际冲突

VBV 仿真只认识帧级 qscale 与帧级 cost（`rate_control.c:1230-1285`），对 VAQ/cutree/ROI 引起的帧内码率聚集无感知。平坦/ROI 区域集中花费比特时，实际峰值可超出仿真预测；`VBV_UNCERTAINTY` 乘子（`rate_control.c:1244`）只在模型观测样本少时给保守余量，不针对块级偏移。
→ **"CRF 恒定质量/ROI 增质"与"严格 VBV 不下溢"在强 AQ 组合下只能靠加大缓冲或事后抬 QP 折中，无法同时严格满足**。CRF 与 bitrate 本身也被配置互斥（`cfg.c:1971-1974`），恒定质量与目标码率两个目标从入口就不能同选。

### 4.7 QP 语法层的硬约束

所有块级偏移最终都被裁剪到 `frame->QP + [KVZ_QP_DELTA_MIN/2, KVZ_QP_DELTA_MAX/2]`（`rate_control.c:820, 1589, 1414`），8bit 下约为帧 QP ±12/±13。这意味着即便 ROI dqp 要求 +51/−51、或 VAQ+cutree 叠加值更大，**相对帧 QP 的块级调整幅度有硬上限**：极端区域画质差/码率节省目标无法实现；多层偏移叠加时还可能相互顶到裁剪边界而失真。

## 5. 总体结论

1. **决策链**：VAQ（空间）与 CU-tree（时域、仅参考帧、零均值）在帧初始化时线性叠加进 `aq_offsets[]`；ROI 以最高优先级在 per-LCU 阶段以 `frame->QP+dqp` 介入；最终块 QP 经统一裁剪后由 `qp_to_lambda` 反算 λ，RDO 全程使用这个最终 λ。
2. **模型链**：OBA（C/K）、lambda（α/β）、ABR/CRF（k/qscale、复杂度）三套模型的自变量都停留在 AQ/ROI 调整之前，且 ABR/CRF 只有帧级标量、完全不含块内分布；真实比特/失真虽回流，却被归因到未调整的控制量上。**码率模型与 RDO 使用的不是同一个 λ/QP 量**，两者靠逐帧参数自适应被动弥合。
3. **根本矛盾**：VAQ/CU-tree/ROI 是开环施加在码控输出之后的画质再分配，没有任何模型把它们闭环进码率预测。因此凡是"块级显式画质意图（尤其 ROI）"与"精确/即时码率或缓冲约束"并列的组合，都无法同时严格保证；其中 ROI+OBA 为完全失效（静默忽略），ROI+lambda/abr 为当前帧开环、后续帧补偿，VAQ/cutree+码控为系统性模型失配。
