# PC 端 AI 智能动态码率转码器

一个可在 Windows/MSVC x64 上构建的 C++17 完整工程：

```text
录像文件
  → FFmpeg 解复用/解码
  → 统一为 YUV420P
  → OpenCV DNN 人脸检测
  → 直接在 Y/U/V 平面叠加检测框
  → 有目标选择 3 Mbps、无目标选择 1.5 Mbps
  → 检测框扩边并对齐为编码 ROI
  → ROI 内降低 QP，目标区优先分配 3M 中的比特
  → FFmpeg/libx264 编码并写入新录像
```

项目默认使用 **CenterFace**，同时保留 **YuNet** 作为第一版轻量基线。这里没有
“YUVNet”模型：YuNet 是人脸检测网络，YUV 是视频像素格式。

## 已实现功能

- MP4/MKV 等常见文件的解复用、视频逐帧解码；
- 对不同解码输出像素格式做转换，编码输入统一为 YUV420P；
- `IDetector` 可替换检测接口：
  - `HaarDetector`：传统人脸检测基线；
  - `YunetDetector`：第一版，OpenCV `FaceDetectorYN`；
  - `CenterfaceDetector`：最终公开模型候选，OpenCV DNN + 手工输出解析/NMS；
  - `TraditionalPlateDetector`：HSV/边缘/形态学车牌基线；
  - `LpdYunetDetector`：OpenCV Zoo 中文车牌 ONNX；
- BGR 只供 AI 推理，检测框直接画入 YUV420P，避免画框后的整帧回转；
- ROI-QP：检测框扩边、裁剪、按置信度排序并对齐到 16×16，
  通过 `AV_FRAME_DATA_REGIONS_OF_INTEREST` 传给 libx264；
- 动态码率状态机：默认最近 3 帧中 2 帧检出升至 3 Mbps，连续 15 帧未检出
  降至 1.5 Mbps；
- `hybrid` 最终集成模式：用 1.5M/3M 双编码器保证可验证的全局码率状态，同时把
  ROI-QP 附加到目标帧；切换时强制 I 帧，关闭 B 帧以简化逐帧对应；
- 音频默认直接复制，时间戳统一换算；
- 输出逐帧 CSV：框数、最高置信度、目标码率、状态切换和各阶段耗时；
- 核心单元测试、MSVC 构建脚本、实际码率分析脚本、离线 SDK 与运行包打包脚本。

## 五个可运行里程碑

同一套代码用 `--stage` 保留实现过程，方便演示“先实现什么，再优化什么”。

| 阶段 | 功能 | 目的 |
|---|---|---|
| `fixed` | 解码、YUV420P、固定码率编码、封装 | 先验证纯视频链路 |
| `detect` | 固定 3 Mbps + YuNet + YUV 叠框 | 打通 AI 与视频帧 |
| `dynamic` | CenterFace + 双编码器 + 1.5/3 Mbps | 题面要求与整帧码率基线 |
| `roi` | 单编码器 + 固定 1.5M + ROI-QP | 验证局部比特分配的独立贡献 |
| `hybrid` | 1.5/3M 动态码率 + ROI-QP | 最终集成方案 |

详细叙事见 `docs/one_week_plan.md`。

## 工程结构

```text
include/smartcoder/
  detector.hpp               检测器抽象接口
  yunet_detector.hpp         YuNet 基线适配器
  centerface_detector.hpp    CenterFace 增强适配器
  lpd_yunet_detector.hpp     中文车牌 AI 适配器
  haar_detector.hpp          传统人脸基线
  traditional_plate_detector.hpp 传统车牌基线
  bitrate_controller.hpp     可单测的迟滞码率状态机
  roi_qp.hpp                 检测框扩边、优先级和宏块对齐
  yuv_overlay.hpp            YUV420P 直接叠框
  metrics_logger.hpp         逐帧 CSV
  video_pipeline.hpp         总流水线入口
src/
  video_pipeline.cpp         FFmpeg 解码、编码、时间戳和封装
  centerface_detector.cpp    OpenCV DNN、CenterFace 解码和 NMS
  yunet_detector.cpp         FaceDetectorYN 封装
tests/core_tests.cpp         状态机、YUV 边界和 CLI 测试
src/detector_benchmark.cpp   带标注图片的 Precision/Recall 基准工具
docs/
  architecture.md            架构和关键取舍
  roi_qp_design.md           ROI-QP 接口、参数、实测和边界
  model_selection.md         模型数据、许可和 A/B 决策
  one_week_plan.md           一周分阶段汇报过程
  experiment_template.md     检出率/误检率/性能验收表
  public_dataset_guide.md    公开数据集、许可与测试矩阵
  benchmark_report_2026-07-31.md 真实小样/码控/时序报告
scripts/
  bootstrap_dependencies.ps1 下载固定版本依赖
  build_msvc.ps1             MSVC Release 构建和测试
  analyze_bitrate.ps1        按一秒窗口统计实际码率
  analyze_timestamps.ps1     输入/输出 PTS、帧数、时长和卡顿诊断
  run_detection_matrix.ps1   5 种算法 × 3 种分辨率检测矩阵
  run_rate_control_matrix.ps1 固定/动态码率和 ROI 画质 A/B
  package_release.ps1        运行包及源码+离线 SDK 压缩包
```

## 依赖布局

仓库使用项目内依赖，不要求公司内网重新联网：

```text
third_party/
  ffmpeg/    include/、lib/、bin/（Shared/Dev 动态库）
  opencv/    build/include、x64/vc*/lib、x64/vc*/bin
  models/
    face_detection_yunet_2021dec.onnx
    centerface.onnx
    license_plate_detection_lpd_yunet_2023mar.onnx
    haarcascade_frontalface_default.xml
    对应许可证
```

只有 `ffmpeg.exe` 的 Essentials 包不能用于 C++ 编译，必须有头文件、`.lib` 导入库
和运行 DLL。OpenCV 也使用 `opencv_world*.lib + opencv_world*.dll` 动态版本。

若依赖目录为空，在可联网电脑运行：

```powershell
.\scripts\bootstrap_dependencies.ps1 -SevenZip D:\7-Zip\7z.exe
```

脚本下载 FFmpeg 8.1.2 full shared、OpenCV Windows 动态开发包、YuNet 和
CenterFace，并生成依赖文件 SHA256 清单。

## MSVC 构建

本项目路径建议保持纯英文且放在 D 盘，例如本机使用：

```text
D:\HikvisionIntern\smart_video_transcoder
```

一键构建：

```powershell
.\scripts\build_msvc.ps1 -Config Release
```

等价命令：

```powershell
cmake -S . -B build-msvc -G "Visual Studio 16 2019" -A x64
cmake --build build-msvc --config Release --parallel
ctest --test-dir build-msvc -C Release --output-on-failure
```

CMake 自动发现项目内 FFmpeg/OpenCV，构建后把所需 DLL 和模型复制到
`build-msvc\Release`。

## 分阶段运行

### 1. 固定码率基线

```powershell
.\smart_transcoder.exe `
  --stage fixed `
  --input input.mp4 `
  --output 01_fixed.mp4 `
  --fixed-bitrate 3M `
  --metrics 01_fixed.csv
```

### 2. YuNet 检测与 YUV 叠框

```powershell
.\smart_transcoder.exe `
  --stage detect `
  --input input.mp4 `
  --output 02_yunet.mp4 `
  --detector yunet `
  --model models\face_detection_yunet_2021dec.onnx `
  --detector-size 320x320 `
  --score-threshold 0.9 `
  --high-bitrate 3M `
  --metrics 02_yunet.csv
```

### 3. CenterFace + 单编码器 ROI-QP

```powershell
.\smart_transcoder.exe `
  --stage roi `
  --input input.mp4 `
  --output 03_roi.mp4 `
  --detector centerface `
  --model models\centerface.onnx `
  --detector-size 640x480 `
  --score-threshold 0.35 `
  --fixed-bitrate 1.5M `
  --roi-qoffset -0.10 `
  --roi-padding 0.15 `
  --roi-alignment 16 `
  --metrics 03_roi.csv
```

`roi-qoffset=-0.10` 对 8-bit H.264 大致表示 ROI 比背景低约 5 个 QP，实际换算由
编码器决定。libx264 ROI 依赖 AQ，本模式会显式设置 `aq-mode=1`。

### 4. CenterFace + 整帧动态码率对照

```powershell
.\smart_transcoder.exe `
  --stage dynamic `
  --input input.mp4 `
  --output 04_dynamic.mp4 `
  --detector centerface `
  --model models\centerface.onnx `
  --detector-size 640x480 `
  --score-threshold 0.35 `
  --low-bitrate 1.5M `
  --high-bitrate 3M `
  --enter-hits 2 `
  --enter-window 3 `
  --exit-misses 15 `
  --metrics 04_dynamic.csv
```

如验收要求严格逐帧切换，使用：

```text
--enter-hits 1 --enter-window 1 --exit-misses 1
```

默认迟滞策略更接近产品思路，可抑制临界置信度、偶发误检/漏检引起的码率抖动。

### 5. 最终集成：1.5/3M 动态码率 + ROI-QP

```powershell
.\smart_transcoder.exe `
  --stage hybrid `
  --input input.mp4 `
  --output 05_hybrid.mp4 `
  --detector centerface `
  --model models\centerface.onnx `
  --detector-size 640x480 `
  --score-threshold 0.35 `
  --low-bitrate 1.5M `
  --high-bitrate 3M `
  --roi-qoffset -0.10 `
  --roi-padding 0.15 `
  --roi-alignment 16 `
  --enter-hits 1 `
  --enter-window 1 `
  --exit-misses 1 `
  --metrics 05_hybrid.csv
```

这里的 1/1/1 表示严格逐帧映射：检出目标的 75 帧全部处于 3M 状态并携带 ROI，
未检出帧全部处于 1.5M 状态。产品化时可改回 2/3/15 迟滞，抵抗检测抖动。

## 实际码率验证

3 Mbps/1.5 Mbps 是编码器时间窗口目标，不是每帧字节数的硬限制。完成后按一秒
窗口读取视频包：

```powershell
.\scripts\analyze_bitrate.ps1 `
  -InputFile .\04_dynamic.mp4 `
  -OutputCsv .\04_dynamic_bitrate_1s.csv
```

至少对照五组：固定 1.5 Mbps、ROI-QP 1.5 Mbps、固定 3 Mbps、整帧动态
1.5/3 Mbps、动态 + ROI-QP，并记录文件大小、PSNR/SSIM、目标区主观质量、处理 FPS
和码率命中情况。

完整自动 A/B：

```powershell
.\scripts\run_rate_control_matrix.ps1 -InputFile .\input.mp4
```

检测精度初步矩阵：

```powershell
.\scripts\download_public_mini_datasets.ps1
.\scripts\run_detection_matrix.ps1
```

ROI-QP 设计、数据集选择、正式评估边界与当前实测结果分别见
`docs/roi_qp_design.md`、`docs/public_dataset_guide.md`、
`docs/benchmark_report_2026-07-31.md`。

## 打包

```powershell
.\scripts\package_release.ps1 -SevenZip D:\7-Zip\7z.exe
```

输出：

```text
dist/
  smart_transcoder_windows_x64.7z
    exe + DLL + 模型 + 许可证 + 文档 + 运行脚本
  smart_video_transcoder_source_sdk.7z
    源码 + CMake + 测试 + FFmpeg/OpenCV 开发依赖 + 模型
```

单个压缩包若超过 190 MB，脚本会额外生成 `.transfer.001/.002/...`，适配 200 MB
单文件限制。GitHub 可直接上传未分卷的 `.7z`；如果后续要推到 GitHub 仓库，建议
源码入库，较大的运行包放 Release，并确认公司外传政策。

## 技术亮点与下一步

当前版本已经有可讲的工程亮点：YUV 平面直接叠框、检测器插件化、宏块对齐
ROI-QP、动态码率状态机、严格逐帧模式、逐帧性能数据和离线可复现交付。当前
7 秒样本中，最终 `hybrid` 模式的 75 个检出帧与 3M 状态零错配，目标区 PSNR
为 58.82 dB，接近固定 3M 的 58.86 dB；文件比固定 3M 小约 34.0%。

后续按收益/风险排序：

1. 自建公司场景测试集，报告 Precision、Recall、F1、FP/分钟及场景分组；
2. 解码/推理/编码三线程有界队列，记录吞吐和端到端延迟；
3. 检测隔帧 + 跟踪，降低 AI 计算量；
4. NVDEC/NVENC + CUDA/OpenVINO，或在嵌入式端做 DSP/NEON/RVV 优化；
5. NVENC/VAAPI 等硬件编码器 ROI/QP-map 适配；
6. 车牌透视矫正、OCR 与跟踪。

## 当前边界

- 处理第一路视频，音频默认复制，字幕/数据流暂不复制；
- 输入中途改变分辨率暂不支持；
- CenterFace/YuNet 做的是人脸**检测**，不是身份识别；
- 随包 OpenCV 4.5.4 使用兼容的 YuNet 2021dec 基线；2023mar 模型需要升级
  OpenCV 后重新验证；
- ROI-QP 和双编码器动态模式均以 FFmpeg `libx264` 为验证目标，其他编码器需单独验证；
- 公开模型指标只能作为候选依据，最终可用性必须由公司场景数据和合规评审决定；
- x264 及所下载 FFmpeg 构建的许可证必须在产品化前按公司流程确认。

## v5 增强验证入口

v5 已从单一 smoke 样本扩展到 720p 人脸、720p 车牌、原生 1080p 多人脸、
1080p 合成低照和 4K 管线压力，共 25 组编码 A/B，并增加严格/平衡/稳定三档
码率滞回消融。主要新增：

- 逐帧跟随检测框的移动 ROI Y-PSNR，不再用固定裁剪框代表移动目标；
- FFmpeg 标准全帧 PSNR/SSIM + libvmaf 交叉验证；
- 分辨率自适应码率档位和约 1 秒 GOP；
- 状态错配、切换频率、P50/P95 耗时与时间戳完整性；
- 人脸/车牌 2×2 并排视频及同帧 ROI 裁剪图；
- 公开/派生/压力数据的性质和许可证边界。

完整结论见
[`docs/enhanced_validation_report_2026-07-31.md`](docs/enhanced_validation_report_2026-07-31.md)，
汇总原始数据见
`results/enhanced_validation_v5/enhanced_validation_summary.csv`。
