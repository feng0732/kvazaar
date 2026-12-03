# Kvazaar 场编码 × 随机接入 GOP 不可解码问题诊断报告

- 版本：Kvazaar 2.3.2（提交 `87bc64e`）
- 日期：2026-12-03
- 范围：`--source-scan-type=tff|bff`（场编码）与随机接入 GOP（`--gop=8/16`，默认结构）组合
- 结论速览：该组合在**开放 GOP（默认）**下产出的 HEVC 码流**缺失 VPS/SPS/PPS，解码器无法初始化解码**；根因是“一帧拆两场”的适配层与按“场”工作、带 B 帧重排的编码管线之间存在输出时序错配，导致携带参数集的首个 IRAP 访问单元被丢弃。即使补回该 NAL，码流仍存在场奇偶 SEI 错标、跨奇偶参考、重排拆散场对等**场语义失配**问题。低延迟 / 无重排路径不受影响。

---

## 1. 复现与现象

### 1.1 复现命令

```sh
# 受影响：场编码 + 随机接入 GOP（开放 GOP，默认）
kvazaar -i in.yuv --input-res 264x130 -o bad.265 \
        --source-scan-type=tff --gop=8 -p16 --owf=4 --threads=1
ffmpeg -i bad.265 -f null -
# => [hevc] PPS id out of range: 0 / Error parsing NAL unit，退出码 69
```

### 1.2 实测配置矩阵（24 帧输入 → 48 个场）

| 配置 | 扫描类型 | GOP | 开放GOP | ffmpeg 解码 | 解码出场数 |
|---|---|---|---|---|---|
| `prog_ra8` | progressive | RA8 | 开 | ✅ rc=0 | 24（帧） |
| `tff_gop0` | tff | 无 GOP（`--gop=0`） | — | ✅ rc=0 | 48 |
| `tff_lpg4` | tff | 低延迟 `lp-g4d3t1` | — | ✅ rc=0 | 48 |
| `tff_ra8_open` | tff | RA8 | **开（默认）** | ❌ **rc=69** | 0 |
| `tff_ra8_owf0` | tff | RA8，`--owf=0` | 开 | ❌ **rc=69** | 0 |
| `tff_ra16_open` | tff | RA16 | 开 | ❌ rc=183（无法探测） | 0 |
| `bff_ra8_open` | bff | RA8 | 开 | ❌ rc=183（无法探测） | 0 |
| `tff_ra8_closed` | tff | RA8 | **闭（`--no-open-gop`）** | ✅ rc=0 | 48 |

对 13 / 17 / 24 / 33 帧等多种序列长度重复验证：**开放 GOP 稳定失败，闭合 GOP 稳定可解码**；tff 与 bff 表现一致，与 `owf` 取值（含 0）无关。

### 1.3 码流 NAL 单元结构对比

对输出 `.265` 做起始码扫描统计：

| 码流 | VPS | SPS | PPS | IRAP | 普通图像 NAL |
|---|---|---|---|---|---|
| `prog_gop8`（正常） | 1 | 1 | 1 | 1 IDR + 1 CRA | 15 TRAIL_R |
| `tff_gop0`（正常） | 1 | 1 | 1 | 1 IDR | 47 TRAIL_R |
| `tff_lpg4`（正常） | 1 | 1 | 1 | 6 IDR | 42 TRAIL_R |
| **`tff_gop8`（故障）** | **0** | **0** | **0** | 2 CRA（无 IDR、无参数集） | 31 TRAIL_R |
| `tff_ra8_closed`（可解码） | 1 | 1 | 1 | 3 IDR | 45 TRAIL_R |

故障码流的第一个 NAL 就是 `PREFIX_SEI`，**整段码流没有任何 VPS/SPS/PPS**，因此解码器报 `PPS id out of range: 0`。这是不可解码的直接原因。

---

## 2. 输入场序 → 编码图像次序的完整追踪

### 2.1 场的产生（输入侧）

1. 输入线程按帧读取，给每帧打上 `frame_in->interlacing = cfg.source_scan_type`
   （`encmain.c:283-286`）。
2. API 入口 `encoder_encode` 实际指向 `kvazaar_field_encoding_adapter`
   （`kvazaar.c:556`、定义于 `kvazaar.c:449`）。progressive 时它直接透传；场编码时对每一帧：
   - `yuv_io_extract_field(..., parity=0, first_field)`
   - `yuv_io_extract_field(..., parity=1, second_field)`（`kvazaar.c:483-484`）
   - 两场**共用同一 `pts/dts`**（`kvazaar.c:486-493`，注释自陈“Should the second field have higher pts and dts? It shouldn't affect anything.”）
   - 然后**串行调用两次**底层 `kvazaar_encode`，再把两段码流拼接返回（`kvazaar.c:496-519`）。
3. 几何上，场编码把图像高度减半：`kvz_encoder_control_input_init` 中
   `if (source_scan_type != 0) height /= 2;`（`encoder.c:826-827`）。

因此，送入编码管线的图像序列严格按 **场0、场1、场0、场1 …** 交替（tff 时为 顶、底、顶、底 …），缓冲插入位置 `k` 的真实场奇偶即 `k % 2`。

### 2.2 随机接入 GOP 的重排（编码侧）

- `gop_len == 0 || gop_lowdelay` 时，`kvz_encoder_feed_frame` 走“无重排”分支
  （`input_frame_buffer.c:115-134`），进来即编码。
- 随机接入 GOP 走重排分支：先把图像存入 `pic_buffer`，攒满 `gop_len` 后，按
  `cfg->gop[gop_offset].poc_offset` 挑选下一张编码（`input_frame_buffer.c:189-259`，
  关键选择在 `:219`）。
- POC 由 GOP 表的 `poc_offset` 计算（`encoderstate.c:1896-1897`），与输入次序解耦。

实测（24 帧 / 48 场，RA8，来自对源码插桩的 trace）编码序为：

```
编码num:  0   1   2   3   4   5   6   7   8   9  10  11 ...
POC:      0   8   4   2   1   3   6   5   7  16  12  10 ...
gop_off:  0   0   1   2   3   4   5   6   7   0   1   2 ...
真实场:   顶  底  底  底  顶  顶  底  顶  顶  底  底  底 ...
```

可见 B 帧重排把**同一源帧的顶/底两场拆到了编码序的不同位置**：例如源帧 0 的顶场在 num=0（POC 0），其底场直到 num=4（POC 1）才编码，中间隔着 POC 8/4/2 三张其它源帧的场。“两场为一对、连续处理”的前提在 RA 路径下不再成立。

### 2.3 参数集只挂在 `frame->num == 0`

参数集写出条件（`encoderstate.h:436-443`）：

```c
return (vps_period > 0 && frame % vps_period == 0) ||
       (vps_period >= 0 && frame == 0);
```

即 VPS/SPS/PPS 只在**第一个编码图像**（`frame->num==0`，也就是 POC 0 的 IDR，
`encoder_state-bitstream.c:1194-1197`）写出。CLI（`encmain.c`）从不调用
`encoder_headers` 主动取参数集，完全依赖这第一个访问单元把参数集带进文件。

---

## 3. 参考关系与码流时序为何失配（根因链）

### 3.1 直接根因：适配层拼接丢弃了携带参数集的首个访问单元

底层 `kvazaar_encode` 每次最多吐出一个完成的访问单元（`encode_internal`，
`kvazaar.c:251-347`），而适配层把“一帧 = 两次 encode 调用 + 一次拼接”硬绑定
（`kvazaar.c:496-519`）。重排管线的输出节奏与“每帧两次调用”并不对齐，于是出现
**一次 encode 返回 NULL、另一次返回非 NULL** 的非对称情形。拼接代码为：

```c
*data_out = first.data_out;
if (first.data_out != NULL) {        // <-- 仅当 first 非空才拼接 second
    ... chunk->next = second.data_out;
}
// 若 first.data_out == NULL 而 second.data_out != NULL：
// *data_out 被置 NULL，second 的整块码流被静默丢弃
```

对 RA8 实测 31 次适配调用的拼接统计：

```
first=NULL  second!=NULL : 1 次   <-- 被丢弃的正是 2400 字节、含 VPS/SPS/PPS 的 POC0 IDR
first!=NULL second=NULL : 1 次
两者皆 NULL             : 6 次
两者皆非 NULL           : 23 次
```

由于参数集**只**存在于 `frame->num==0` 的访问单元，而该单元恰好落在
`first=NULL / second!=NULL` 的非对称调用里被丢弃，最终文件就完全没有参数集
（见 §1.3），解码器无从初始化 → 不可解码。

对照实验：
- `--gop=0` 与低延迟 `lp-g4d3t1` 走无重排分支，输出与“两场一帧”节奏对齐，
  实测**没有任何非对称拼接**，故不丢数据、可解码。
- 闭合 GOP（`--no-open-gop`）因 IDR 周期与重排输出时机不同，实测也**不出现非对称
  拼接**，参数集得以保留，故可解码（但见 §4.3，场语义问题仍在）。

### 3.2 第二处契约破坏：`info_out` / `pic_out` 只在第一次 encode 取值

适配层只把 `pic_out`、`info_out` 传给**第一次** `kvazaar_encode`
（`kvazaar.c:496`），第二次传 NULL（`:499`）。当首个输出由第二次调用产生时
（即 §3.1 的非对称情形），`info_out` 从未被填充。验证性地仅修复拼接（让
`first==NULL` 时返回 `second`）后，CLI 在 `print_frame_info`（`cli.c:921-925`）
解引用未初始化的 `kvz_frame_info` 而**段错误**。这说明问题不是单行拼接可解，
而是适配层“1 帧 ↔ 2 编码调用 ↔ 1 组输出/info”的整体输出所有权模型与重排管线不兼容。

### 3.3 flush 次数按帧而非按场

API 契约要求用 `pic_in==NULL` 反复调用直到无输出（`kvazaar.h:875-877`）。但适配层
每收到一个 NULL 只产生**两次** encode 调用（`kvazaar.c:496-501`），而内部管线是
按 **48 个场**排队的。实测 RA8 在 EOF 阶段仅 7 次 NULL 适配调用（=14 次 encode），
依赖重排缓冲在这些调用里把剩余场排空。重排深度（`gop_len`、`owf`）与“每帧固定两场
调用”的假设耦合，是 §3.1 非对称时序的来源；无重排路径缓冲浅，不触发该问题。

### 3.4 场语义失配（即使参数集补回也不正确）

#### (a) SEI 场奇偶标记近半数错误

picture-timing SEI 的 `pic_struct` 用**编码序** `frame->num % 2` 推断场奇偶
（`encoder_state-bitstream.c:774-790`）。但重排后编码序奇偶与图像真实场奇偶已脱钩。
按缓冲插入位置还原真实场奇偶并与 SEI 比对，48 个场中 **23 个 `pic_struct` 标反**
（顶标成底 / 底标成顶）。SPS 里 `field_seq_flag=1`、
`frame_field_info_present_flag=1`（`encoder.c:342-343`），解码器据此信任 SEI 的
场序信息，错误标记会直接导致场显示次序错乱。

#### (b) DPB / 参考关系没有场奇偶维度，产生大量跨奇偶参考

参考图像列表 `image_list_t` 仅以 **POC** 为键（`imagelist.c:118-158`、
`encoderstate.c:1275-1343`），全代码无 `field_pic_flag` / `bottom_field_flag`
（已 grep 确认不存在）。RA8 GOP 表的 RPS 作用在逐场 POC 上，实测首个 GOP 内
**13 条参考边跨顶/底奇偶**，例如底场（POC 8）以顶场（POC 0/4）为参考。代码未实现
HEVC 场编码所需的“配对场（paired field）/ 场 DPB”语义，跨奇偶运动补偿在几何上
并不对应真实相邻采样行。闭合 GOP 路径同样存在这些跨奇偶参考，故其“可解码”不等于
“场语义正确”。

#### (c) 场对被重排拆散，两场共享 PTS

如 §2.2，源帧的两场被 B 帧重排分开编码；又因两场 PTS 相同（`kvazaar.c:491`），
输出/显示次序只能依赖解码序与 SEI，而 SEI 已在 (a) 中错标。三者叠加使重建序列的
场次序无法被可靠还原。

---

## 4. 受影响配置与可用路径

### 4.1 受影响（产出不可解码码流）

- `--source-scan-type=tff` 或 `bff` **且** 随机接入 GOP：`--gop=8`、`--gop=16`
  （默认 GOP 即 RA16，见 `cfg.c:141`），开放 GOP（`open_gop` 默认 true）。
- 与 `--owf` 无关：`--owf=0` 同样失败；默认/多线程同样失败。
- 直接表现：码流无 VPS/SPS/PPS，ffmpeg 报 `PPS id out of range` / 无法探测。
- 代码中**没有任何配置校验拦截该组合**（已确认不存在 `source_scan_type` 与 `gop`
  的组合检查）；现有场编码回归测试 `tests/test_interlace.sh` 只覆盖 `--gop=0`，
  因此该缺陷长期未被发现。

### 4.2 可用路径（实测可解码，48 场全部输出）

- **场编码 + 无 GOP**：`--source-scan-type=tff|bff --gop=0`（`test_interlace.sh`
  覆盖的路径）。无重排，适配层节奏对齐，不丢访问单元。
- **场编码 + 低延迟 GOP**：`--gop=lp-g4d3t1` 等 `gop_lowdelay` 结构，走无重排分支
  （`input_frame_buffer.c:115`），同样不触发非对称拼接。
- **progressive + 任意 GOP**：不经场适配层（`kvazaar.c:457-460` 直接透传），正常。

### 4.3 可解码但不建议视为“正确”的路径

- **场编码 + RA GOP + 闭合 GOP（`--no-open-gop`）**：因不出现非对称拼接而保留了
  参数集，13/17/24/33 帧各长度均可解码、48 场齐全。但 §3.4 的跨奇偶参考、SEI 场奇偶
  错标、场对拆散等**场语义缺陷依旧存在**，重建场序/画质不保证正确，只能作为缓解手段，
  不是合规的场编码实现。

### 4.4 场编码本来就被禁用的相邻特性（佐证其支持面有限）

- ABR 码控不支持场编码，自动回退 lambda（`encoder.c:247-256`）；
- lookahead 不支持场编码，强制关闭（`encoder.c:277-280`），连带 CRF/cutree/
  scenecut/mctf/adaptive-gop 在场模式下不可用；
- OWF 在场模式被强制取偶数（`encoder.c:236-242`）。

---

## 5. 修复建议（保留场语义）

按代价从低到高给出，推荐 **A 作为立即止血，B 作为正确根治方向**。

### 方案 A：立即止血——在配置层拒绝不支持的组合（最小、安全）

在场编码开启且使用带重排的随机接入 GOP 时，于 `kvz_encoder_open`（`encoder.c`）
显式报错或自动回退，复用现有“lookahead 不支持场编码”的处理风格：

```c
if (c->source_scan_type != KVZ_INTERLACING_NONE &&
    c->gop_len > 0 && !c->gop_lowdelay) {
  fprintf(stderr,
    "Interlaced coding is only supported with --gop=0 or a low-delay GOP. "
    "Falling back to --gop=0.\n");
  c->gop_len = 0;
}
```

- 优点：杜绝生成无参数集的非法码流；与既有能力边界一致；零结构风险。
- 同时应在 `tests/` 增加 `tff/bff × gop=8/16` 的回归用例（当前完全缺失）。

### 方案 B：根治——让适配层理解“场”，解除 1 帧↔2 调用的硬绑定

当前适配层（`kvazaar.c:449-548`）是问题核心，建议重构为**场流式**接口：

1. 在拆场处（`yuv_io_extract_field` 之后）给每个 `kvz_picture` 持久记录真实场奇偶
   （新增字段，如 `field_parity` / `field_pic_flag` + `bottom_field_flag`），**不要**
   依赖 `frame->num % 2` 推断。该标记随图像流经重排，最终用于：
   - picture-timing SEI 的 `pic_struct`（替换 `encoder_state-bitstream.c:774` 的
     `num%2` 逻辑），修复 §3.4(a)；
   - 两场赋予可区分的 PTS（修正 `kvazaar.c:491` 的同 PTS）。
2. 适配层不再按“一帧两次 encode + 手工拼接 chunk”工作，而是把每个场作为独立图像
   喂入，输出端**逐访问单元透传** `data_out/pic_out/info_out`，保证：
   - 任一 encode 产出的访问单元（含仅第二次产出的 IRAP）都不被丢弃——修复 §3.1；
   - `info_out/pic_out` 与实际输出的那个场对应——修复 §3.2；
   - flush 按场持续调用直到内部无输出，而非每 NULL 固定两次——修复 §3.3。
   拼接 chunk 的分支（`kvazaar.c:510-519`）应删除或改为“谁非空返回谁”的对称处理。
3. 参数集安全网：不依赖“第一个输出恰好带参数集”，CLI 或适配层在开流时显式调用
   `encoder_headers`（`kvazaar.h:860`）预置 VPS/SPS/PPS，避免任何重排/丢帧情形下
   参数集缺失。

### 方案 C：完整合规场编码（工作量最大，按需）

若要支持“场编码 + B 帧/随机接入”，需补齐 HEVC 场编码工具：

- 在 slice 层实现 `field_pic_flag` / `bottom_field_flag`，并在场模式下输出
  配套的参考场控制（当前完全缺失，见 §3.4(b)）；
- DPB 改为区分**帧/场参考**，维护配对场与场参考图像集合，使 RPS 能按场奇偶选择
  参考，避免无约束的跨奇偶参考；
- GOP/参考结构按“两场一帧”的层级重新设计（顶场/底场各自的参考链），而非把逐帧
  RA 表直接套到逐场 POC 上；
- 运动补偿、去块（`filter.c`）、TMVP 等逐行几何处理加入场垂直坐标映射。

在方案 C 落地前，应采用方案 A 把场编码的对外承诺限定在 `--gop=0` / 低延迟范围。

---

## 6. 关键代码位置索引

| 关注点 | 位置 |
|---|---|
| 场编码适配层（拆场、双次 encode、chunk 拼接） | `src/kvazaar.c:449-548` |
| 拼接丢弃条件 `if (first.data_out != NULL)` | `src/kvazaar.c:510-519` |
| `info_out` 仅取自第一次 encode | `src/kvazaar.c:496-501` |
| 两场共用 PTS/DTS | `src/kvazaar.c:486-493` |
| 拆场函数 | `src/kvazaar.c:206-239`（`yuv_io_extract_field`） |
| 参数集仅在 `frame->num==0` 写出 | `src/encoderstate.h:436-443`、`src/encoder_state-bitstream.c:1194-1197` |
| RA GOP 重排选图 | `src/input_frame_buffer.c:189-259`（`:219` 选 idx） |
| 无重排分支（gop=0 / lowdelay 安全路径） | `src/input_frame_buffer.c:115-134` |
| POC 由 GOP `poc_offset` 计算 | `src/encoderstate.c:1876-1900` |
| SEI 场奇偶用 `frame->num%2`（重排后失效） | `src/encoder_state-bitstream.c:774-790` |
| DPB 仅以 POC 为键、无场维度 | `src/imagelist.c:118-158`、`src/encoderstate.c:1267-1344` |
| 场模式高度减半 | `src/encoder.c:823-827` |
| `field_seq_flag` / `frame_field_info_present_flag` | `src/encoder.c:342-343`、`src/encoder_state-bitstream.c:366-367` |
| OWF 场模式取偶数 | `src/encoder.c:236-242` |
| 场编码禁用 ABR / lookahead | `src/encoder.c:247-256`、`:277-280` |
| 唯一的场编码回归测试（仅 gop=0） | `tests/test_interlace.sh` |
