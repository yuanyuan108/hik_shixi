# 海康实习：PC 端 AI 智能动态码率转码器

Windows/MSVC C++17 项目，基于 FFmpeg、OpenCV DNN 和开源检测模型实现：

- 录像解复用、逐帧解码并统一为 YUV420P；
- CenterFace / YuNet 人脸检测，LPD-YuNet 车牌检测；
- Haar 人脸和 HSV/Sobel/形态学车牌传统算法基线；
- 检测框直接叠加到 Y/U/V 平面；
- 有目标按 3 Mbps、无目标按 1.5 Mbps 动态编码；
- H.264 编码、MP4/MKV 封装和音频流复制；
- 逐帧检测、码率状态及性能 CSV；
- 检测模型三分辨率对比、码率 A/B、PSNR/SSIM/ROI 和时间戳诊断；
- MSVC 构建、自动测试、依赖下载和离线打包。

## 最新下载（benchmark v2.2）

| 文件 | 用途 | 大小 | SHA256 |
|---|---|---:|---|
| `smart_transcoder_benchmark_v2_2_windows_x64.7z` | 免编译便携包：EXE、全部运行 DLL、4 个模型、FFmpeg 工具、文档与实测结果 | 87,813,178 bytes | `C52A93C5F081459AD79E09D407C242D8867EA2E41E629A488D2B55BDBEACD454` |
| `smart_video_transcoder_benchmark_extension_v2_2.7z` | 在已有源码 SDK 上覆盖的源码、模型、脚本、文档和结果增量包 | 11,386,641 bytes | `078FB9984364613D71074C146B91FE021EF2348C1799AF7E4D1D825F31FE3D3E` |

便携包已在脱离源码和构建目录的情况下复测：7 秒/175 帧输入输出均为 25 fps，时长与帧数一致，PTS 单调，动态码率发生 2 次切换。详见 [便携包验证报告](benchmark/results/portable_v2_2/timestamp_diagnosis.md)。

可直接在线查看：

- [模型、传统算法与三分辨率对比报告](benchmark/docs/benchmark_report_2026-07-31.md)
- [公开数据集选择和合规说明](benchmark/docs/public_dataset_guide.md)
- [一周逐步实现与优化记录](benchmark/docs/one_week_plan.md)
- [15 组检测原始汇总 CSV](benchmark/results/detection_matrix/detection_matrix_summary.csv)
- [固定/动态码率画质汇总 CSV](benchmark/results/rate_control/video_quality_summary.csv)
- [动态码率窗口分析](benchmark/results/rate_control/dynamic_rate_control_report.md)

## 第一版归档

| 文件 | 用途 | 大小 | SHA256 |
|---|---|---:|---|
| `smart_transcoder_windows_x64.7z` | 免编译便携运行包，包含 EXE、DLL、模型和文档 | 55,350,017 bytes | `A820E28EA949777111E68ED031C14CB6B0D3F4A7B9878F4C98A24DAABFCBBE5A` |
| `smart_video_transcoder_source_sdk.7z` | 完整源码及 FFmpeg/OpenCV 离线开发 SDK | 107,637,417 bytes | `CDEC7B6D96B750308BFA526DD5ADB17DA96076B446A298DCDBDB462172911DA9` |

两个压缩包使用 Git LFS 存储。克隆仓库后如未自动取得大文件，执行：

```powershell
git lfs install
git lfs pull
```

## 快速运行

解压 `smart_transcoder_benchmark_v2_2_windows_x64.7z`，把输入录像命名为 `input.mp4` 放到程序目录，
然后运行：

```text
run_dynamic_example.cmd
```

默认使用 CenterFace 640×480，检测到目标升至 3 Mbps，连续 15 帧未检出后降至
1.5 Mbps。详细架构、模型选型、一周实施过程和实测报告均在压缩包 `docs/` 中。

## 说明

- CenterFace/YuNet 在本项目中用于人脸检测，不做身份识别；
- 公开模型指标不能代替公司场景 Precision、Recall、FP/分钟和性能实测；
- FFmpeg/x264/OpenCV/模型许可证已经随包登记，产品化前仍需走公司合规流程。
