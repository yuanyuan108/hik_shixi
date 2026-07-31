# 检测、码控与时序初步实测报告（2026-07-31）

## 1. 结论先行

1. 最终演示建议保留 **CenterFace 人脸 + LPD-YuNet 中文车牌**，YuNet 作为轻量基线，
   Haar/颜色边缘形态学作为传统算法对照。
2. WIDER FACE 小样含大量不足 10 像素的人脸，必须按目标像素高度解释结果；只报总
   Recall 会错误低估模型在中大目标上的能力。
3. 传统车牌算法约 200 FPS，但困难小样中产生约 1900 个误框；LPD-YuNet 约 60~69
   FPS，Precision 约 80%~84%，工程上明显更可用。
4. 最终主方案为“有目标 3M、无目标 1.5M + 目标区域 ROI-QP”。严格 1/1/1 模式中，
   75 个检出帧全部处于 3M 状态并携带 ROI，未检出帧全部处于 1.5M，状态错配为 0。
5. 目标框经外扩、裁剪和 16 像素块对齐后，以 FFmpeg ROI side data 送入 libx264，
   默认 `qoffset=-0.10`。平均 ROI 面积只占全帧 25.33%。
6. 同一 7 秒 smoke 视频中，最终 hybrid 文件为 1,529,744 字节，目标区 PSNR 为
   58.82 dB；比固定 3M 小约 34.0%，目标区只低 0.03 dB；比只做全局动态码率小约
   11.3%，目标区 PSNR 反而高 1.97 dB。
7. 固定 1.5M + ROI-QP 继续作为消融组：文件只增加约 0.14%，目标区 PSNR 提高
   3.15 dB，单独证明 ROI 比特重分配有效。
8. 新时间戳策略保留输入流 `time_base` 和逐帧 duration。输入/输出均为 175 帧、7 秒、
   PTS 间隔 40 ms，无大间隔、重复或非单调 PTS。离线处理慢不会自动导致成片卡顿。

## 2. 模型与传统算法对照

| 方向 | 方法 | 本地角色 | 主要优点 | 主要缺点/合规 |
|---|---|---|---|---|
| 人脸传统 | Haar cascade | 非 AI 基线 | 不需要 DNN，接口成熟 | 正侧脸、遮挡、小脸弱；本机 640×480 并不比 YuNet 快 |
| 人脸 AI | YuNet 2021dec | 轻量基线 | 约 346 KB，本机约 6 ms/图 | 320×320 对极小脸有限；旧模型用于兼容 OpenCV 4.5.4 |
| 人脸 AI | CenterFace | 默认增强版 | 中大脸召回明显更好，MIT、ONNX | 本机约 41~44 ms/图，需隔帧/跟踪/加速 |
| 人脸 AI | SCRFD/RetinaFace | 研究候选 | WIDER Hard 指标更强 | InsightFace 官方预训练模型许可限制非商用研究，不能直接产品化打包 |
| 车牌传统 | HSV + Sobel + 形态学 + 轮廓 | 非 AI 基线 | 约 4.7~5.1 ms/图，可解释 | 夜间、反光、复杂纹理和非蓝牌误检严重 |
| 车牌 AI | LPD-YuNet 2023mar | 默认车牌候选 | 中文车牌训练、Apache-2.0、约 4.1 MB | 跨国家/小牌/极端遮挡需再测；当前只定位不识字 |
| 车牌 OCR | PaddleOCR | 下一阶段 | Apache-2.0，中英文 OCR 生态完整 | 识别必须在车牌透视矫正后独立评估，不能把定位率当识别率 |

公开依据：

- YuNet/OpenCV Zoo：<https://github.com/opencv/opencv_zoo/tree/main/models/face_detection_yunet>
- CenterFace：<https://github.com/Star-Clouds/CenterFace>
- SCRFD：<https://github.com/deepinsight/insightface/tree/master/detection/scrfd>
- InsightFace 模型许可说明：<https://github.com/deepinsight/insightface/tree/master/model_zoo>
- LPD-YuNet：<https://github.com/opencv/opencv_zoo/tree/main/models/license_plate_detection_yunet>
- PaddleOCR：<https://github.com/PaddlePaddle/PaddleOCR>

公开论文/仓库指标只用于候选筛选，不能写成本机或公司场景实测值。

## 3. 真实公开小样检测结果

数据：WIDER FACE validation 镜像前 100 图，共 3612 个脸框；CCPD 镜像前 100 图，
均来自 `ccpd_fn` 困难子集。三种“evaluation size”是源图重采样尺寸，模型输入尺寸保持
固定，所以它同时反映缩放链路和目标像素尺寸的影响。

### 704×576（最接近 D1 安防分辨率）

| 方法 | GT | TP | FP | FN | Precision | Recall | 高度<16 Recall | 16~32 Recall | >32 Recall | 平均 ms |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Haar 640×480 | 3612 | 121 | 107 | 3491 | 53.07% | 3.35% | 0.00% | 2.45% | 27.67% | 70.27 |
| YuNet 320×320 | 3612 | 499 | 199 | 3113 | 71.49% | 13.82% | 1.81% | 27.33% | 63.56% | 6.63 |
| CenterFace 640×480 | 3612 | 926 | 187 | 2686 | 83.20% | 25.64% | 6.29% | 56.74% | 84.93% | 43.76 |
| 传统车牌 640×480 | 100 | 48 | 1919 | 52 | 2.44% | 48.00% | — | 52.78% | 44.44% | 5.15 |
| LPD-YuNet 320×240 | 100 | 45 | 9 | 55 | 83.33% | 45.00% | — | 16.67% | 61.90% | 14.70 |

这里的总体人脸 Recall 低，主要是 3612 个标注中包含大量远小于模型有效输入的脸。
对码率控制还应看“本帧是否至少发现一个目标”：CenterFace 在 100 张图中的目标存在帧
Recall 为 90.91%，YuNet 为 87.88%，比目标级 Recall 更贴近码率开关用途。

完整 15 组原始结果：`results/detection_matrix/detection_matrix_summary.csv`。

## 4. 固定码率、ROI-QP 与全局动态码率 A/B

共同条件：640×480、25 fps、175 帧；CenterFace 640×480；所有候选和参考都叠加同一
检测框；参考码流为 20M 目标；ROI 为 `263:159:182:214`，只统计目标出现的 2~5 秒。

| 方案 | 文件字节 | 平均视频码率 | 全帧 PSNR | 全帧 SSIM | 目标 ROI PSNR | ROI SSIM |
|---|---:|---:|---:|---:|---:|---:|
| 固定 1.5M | 1,436,209 | 1,639,557 bps | 51.5666 | 0.998142 | 50.9644 | 0.997139 |
| ROI-QP 1.5M | 1,438,228 | 1,641,865 bps | 51.7155 | 0.998200 | 54.1166 | 0.998600 |
| 固定 3M | 2,319,641 | 2,649,176 bps | 59.2721 | 0.999621 | 58.8556 | 0.999509 |
| 动态 1.5/3M | 1,723,696 | 1,968,105 bps | 52.9866 | 0.998968 | 56.8537 | 0.999268 |
| 动态 1.5/3M + ROI-QP（严格） | 1,529,744 | 1,746,454 bps | 52.8538 | 0.998956 | 58.8222 | 0.999585 |

ROI-QP 相对固定 1.5M：

- 文件只增加 2,019 字节，即 0.14%；
- ROI PSNR 提高 3.15 dB，ROI SSIM 从 0.997139 提升到 0.998600；
- 75 个检出帧都携带 ROI，平均 ROI 面积占全帧 25.33%；
- 单编码器即可完成，没有双热备切换成本。

最终 hybrid 严格模式：

- 75 个检出帧全部处于 3M 状态并携带 ROI，状态错配为 0；
- 无目标帧全部处于 1.5M 状态，切换 2 次（第 50、125 帧）；
- 相对固定 3M 文件小约 34.0%，目标 ROI PSNR 只低 0.03 dB；
- 相对仅全局动态方案文件小约 11.3%，ROI PSNR 高约 1.97 dB；
- 全帧 PSNR 仍明显低于固定 3M，是因为背景和无目标时段有意维持低码率。

实际一秒码率不会严格等于目标。原因包括无 filler、静态内容、VBV、GOP 和切换处 IDR。
验收应同时检查状态日志、包级窗口码率与 ROI 质量，不能只看容器平均码率。

这组结果证明了实现链路和方向，但只是一段 640×480 工程 smoke 样本，不能外推成
4K 安防产品结论。4K 应重新标定基础码率、GOP、ROI 偏移与运动场景质量。

## 5. “卡顿/跳跃”定位结论

### 输入尺寸什么时候有关

- 对运行窗口/实时预览：有关。25 fps 的单帧预算是 40 ms，当前 CenterFace 平均约
  41~44 ms，还未计入解码、YUV→BGR 和双路编码；1080p 色彩转换和编码会进一步增加。
- 对离线输出播放：处理耗时本身无关。即使转码只有 10 fps，只要每个输出帧 PTS 仍按
  输入 25 fps 排列，播放器仍应以 25 fps 平滑播放。

### 输出文件卡顿优先排查

1. VFR 被强制写成猜测 CFR；
2. PTS 重复、倒退或大间隔；
3. 主动丢帧但 PTS 未补偿；
4. 输入/输出帧数、时长或音视频起点不一致；
5. 播放器或容器索引问题。

一键命令：

```powershell
.\scripts\analyze_timestamps.ps1 `
  -InputFile input.mp4 -OutputFile output.mp4 `
  -ReportPath timestamp_diagnosis.md `
  -TimelineCsv timestamp_timeline.csv
```

当前 smoke 的 ROI-QP、动态与 hybrid 输出均为 175/175 帧、7.000/7.000 秒、输入输出
`time_base=1/12800`、PTS 中位/P95 均为 40 ms，诊断 PASS。

## 6. 仍需在公司数据上补齐

- ChokePoint 人脸视频；UA-DETRAC 汽车白天/夜间/雨天；获批的中国车牌、字牌和电瓶车
  短片各至少 3 段；
- 每段分别跑固定 1.5M、ROI-QP 1.5M、固定 3M、动态 1.5/3M、动态 + ROI-QP，
  统一 preset/GOP/B 帧/像素格式；
- 汽车和电瓶车拖尾除 PSNR/SSIM 外，保存同帧 ROI 裁剪和关键帧接触表；
- 阈值在 calibration 片段调一次，最终 test 片段只评估一次；
- 报告 Precision、Recall、F1、FP/分钟、目标存在帧 Recall、P95 耗时、文件大小和
  每秒实际码率。

本报告是工程小样的可复现初步结论，不冒充完整数据集或产品验收结论。
