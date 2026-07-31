# ROI-QP 编码设计与验证

## 1. 为什么动态码率还要叠加 ROI-QP

原始题意要求“有目标 3 Mbps、无目标 1.5 Mbps”，但目标通常只占画面的一小部分。
整帧升到 3 Mbps 会同时提高背景质量，不能把有限码率集中给人脸和车牌；双编码器
热备还能带来接近两倍的编码计算量。

最终方案不是在二者中二选一，而是组合：

```text
有目标 3M / 无目标 1.5M
       +
有目标帧的检测区域负 QP 偏移
       =
满足题面全局码率要求，同时让人脸/车牌优先使用高码率
```

`roi` 模式的固定 1.5M + ROI-QP 仍然保留，用于单独验证局部比特分配收益；最终
交付使用 `hybrid` 模式。

## 2. FFmpeg/libx264 实现

每个检测框按以下顺序转换成 `AVRegionOfInterest`：

1. 按置信度降序排列；
2. 四周外扩 `roi-padding`，默认 15%；
3. 裁剪到原始视频边界；
4. 向外对齐到 `roi-alignment`，默认 16 像素；
5. 设置 `qoffset`，默认 `-0.10`；
6. 通过 `AV_FRAME_DATA_REGIONS_OF_INTEREST` 附加到送编码器的 `AVFrame`。

`qoffset` 不是固定“减几个 QP”，而是相对编码器 QP 范围的有理数偏移。FFmpeg 定义
负值为更好质量；对于常见 8-bit H.264 范围，`-0.10` 大致相当于降低 5 个 QP。
libx264 的 ROI quant offset 依赖 AQ，所以 ROI 模式显式设置 `aq-mode=1`。

核心入口：

- `build_roi_regions()`：几何扩框、裁剪、对齐、优先级和有理数偏移；
- `attach_roi_regions()`：分配 side data 并填充 `AVRegionOfInterest`；
- `VideoPipeline --stage roi`：单编码器 ROI 独立对照；
- `VideoPipeline --stage hybrid`：1.5M/3M 动态状态与 ROI-QP 集成。

官方接口说明：

- <https://ffmpeg.org/doxygen/7.0/structAVRegionOfInterest.html>
- <https://ffmpeg.org/pipermail/ffmpeg-devel/2018-December/238135.html>

## 3. 命令

```powershell
.\build\Release\smart_transcoder.exe `
  --stage hybrid `
  --input .\input.mp4 `
  --output .\output_hybrid.mp4 `
  --model .\third_party\models\centerface.onnx `
  --detector centerface `
  --low-bitrate 1500000 `
  --high-bitrate 3000000 `
  --roi-qoffset -0.10 `
  --roi-padding 0.15 `
  --roi-alignment 16 `
  --enter-hits 1 `
  --enter-window 1 `
  --exit-misses 1 `
  --metrics .\hybrid_metrics.csv
```

严格 1/1/1 模式保证检测状态映射：有目标帧选 3M 并携带 ROI，无目标帧选 1.5M。
产品模式可以使用默认 2/3/15 迟滞降低检测抖动。码率是编码器时间窗口目标，不是
单帧精确字节配额。

## 4. 7 秒 smoke 实测

共同条件：640×480、25 fps、175 帧、GOP 25、CenterFace，目标出现 75 帧。ROI-QP
帧的平均 ROI 面积占全帧 25.33%。

| 方案 | 文件字节 | 目标 ROI PSNR | ROI SSIM | 编码器数 |
|---|---:|---:|---:|---:|
| 固定 1.5M | 1,436,209 | 50.9644 dB | 0.997139 | 1 |
| ROI-QP 1.5M | 1,438,228 | 54.1166 dB | 0.998600 | 1 |
| 全局动态 1.5/3M | 1,723,696 | 56.8537 dB | 0.999268 | 2 |
| 动态 1.5/3M + ROI-QP（严格） | 1,529,744 | 58.8222 dB | 0.999585 | 2 |
| 固定 3M | 2,319,641 | 58.8556 dB | 0.999509 | 1 |

最终 hybrid 严格模式：

- 75 个检出帧、75 个 3M 状态、75 个 ROI 帧，状态错配为 0；
- 目标区 PSNR 58.82 dB，与固定 3M 仅差 0.03 dB；
- 文件比固定 3M 小约 34.0%；
- 文件比只做全局动态码率小约 11.3%，目标区 PSNR 反而高约 1.97 dB。

这不是产品化结论。样本短、分辨率低、目标类型单一，必须在公司获批的 4K 白天、夜间、
人脸、车牌、汽车拖尾和电瓶车拖尾视频上重复验证。

## 5. 分辨率与码率标定

1.5/3 Mbps 只适合当前实验，不是与分辨率无关的固定答案。4K 像素数约为 640×480
的 27 倍；直接用 1.5M 会把每像素可用比特压得很低，模糊和拖尾并不意外。

公司数据上的建议步骤：

1. 先用固定码率扫描找到可接受的 4K 基础档位；
2. 固定编码器、preset、GOP、B 帧、像素格式；
3. 再扫描 ROI `qoffset`，不能同时改多项参数；
4. 同时看容器大小、每秒码率、全帧质量、目标 ROI 质量和主观裁剪；
5. 为人脸、车牌、字牌、汽车/电瓶车拖尾和夜间场景分别报告结果。

## 6. 当前边界与下一步

- 当前软件路径只对 libx264 启用 ROI，其他编码器需逐个验证 side data 支持；
- 检测漏一帧时，该帧没有 ROI；下一步应加检测隔帧、跟踪和短时 ROI 保持；
- 多个重叠 ROI 当前按检测分数排序，后续可合并区域并设置人脸/车牌不同优先级；
- 硬件编码器通常使用厂商 ROI/QP-map 接口，不能假设与 libx264 完全相同；
- 4K 实时化应继续做 NV12 零拷贝、GPU/DSP 推理和 SIMD 后处理。
