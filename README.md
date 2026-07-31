# 海康实习：PC 端 AI 智能动态码率转码器

Windows/MSVC C++17 项目，基于 FFmpeg、OpenCV DNN 和开源检测模型实现：

- 录像解复用、逐帧解码并统一为 YUV420P；
- CenterFace / YuNet 人脸检测，LPD-YuNet 车牌检测；
- Haar 人脸和 HSV/Sobel/形态学车牌传统算法基线；
- 检测框直接叠加到 Y/U/V 平面；
- 最终 `hybrid`：有目标选 3 Mbps、无目标选 1.5 Mbps，同时对目标区域降低 QP；
- 固定码率、仅 ROI-QP、仅全局动态码率均保留为可复现 A/B；
- H.264 编码、MP4/MKV 封装和音频流复制；
- 逐帧检测、码率状态及性能 CSV；
- 检测模型三分辨率对比、码率 A/B、PSNR/SSIM/ROI 和时间戳诊断；
- MSVC 构建、自动测试、依赖下载和离线打包。

## 最新下载（增强验证 v5）

| 文件 | 用途 | 大小 | SHA256 |
|---|---|---:|---|
| `smart_transcoder_validation_v5_windows_x64.7z` | 免编译运行包：3 个 EXE、动态库、4 个模型、FFmpeg、完整文档与 CSV 结果 | 88,011,780 bytes | `94574AFA17A9AF913CA0895CBE5B90F45F18F35299E1062E3F767A90B9F0DED0` |
| `smart_video_transcoder_validation_v5_source_sdk.7z` | 完整源码 + FFmpeg/OpenCV 离线开发 SDK，可在内网重新编译 | 112,846,972 bytes | `46EDA4E607E903AD54685484F18E953D13EDAAFC8C25F9232E14865B29534ACD` |
| `smart_video_transcoder_validation_results_v5.7z` | 4.27 MB 轻量结果包：报告、CSV、同帧 ROI 图和人脸/车牌并排视频 | 4,267,166 bytes | `1BCBB3FB543F40DB82DE5788EBE084D494B1278D0BFBF14F4BA87086717FD520` |

v5 将验证扩展到 720p 人脸、720p 车牌、原生 1080p 多人脸、1080p 合成低照
和 4K 管线压力，共 25 组正式编码 A/B，并增加 6 组码率滞回消融。主结果：

- 同一低码率下，ROI-QP 的逐帧移动目标区 Y-PSNR 跨场景提升 2.26~3.03 dB；
- 人脸进出片段中，Hybrid 比固定高码率小 21.37%，移动 ROI 高 2.48 dB；
- 五个严格模式输出的“检出状态 ↔ 高码率状态”错配均为 0；
- 车牌 `2/3/15` 滞回把 10 秒内的 23 次切换降为 1 次；
- 五个输出时间戳均通过；当前 CPU 版 1080p/4K 仍不能宣称 30fps 实时。

在线入口：

- [v5 完整增强验证报告](source_v5/docs/enhanced_validation_report_2026-07-31.md)
- [25 组统一汇总 CSV](validation_v5/results/enhanced_validation_summary.csv)
- [码率状态滞回消融 CSV](validation_v5/results/state_hysteresis/hysteresis_summary.csv)
- [人脸/车牌可视化对比和分场景原始结果](validation_v5/results)
- [可在线浏览的 v5 C++ 源码](source_v5)

## 上一版下载（Hybrid ROI-QP v4）

| 文件 | 用途 | 大小 | SHA256 |
|---|---|---:|---|
| `smart_transcoder_hybrid_roi_v4_windows_x64.7z` | 免编译便携包：EXE、全部运行 DLL、4 个模型、FFmpeg 工具、文档与实测结果 | 87,850,459 bytes | `88945CBE460FD076A2A8C3F59F84EDB33C522A630A18D4991180A7C16A60B819` |
| `smart_video_transcoder_hybrid_roi_extension_v4.7z` | 可覆盖到已有工程的 v4 源码、脚本、模型、文档和原始结果 | 11,418,320 bytes | `46B395DEDA1E3FA8BC466D0011E215C832CA8A90CC8385B9DAFD3D5DB4A6E5B4` |

v4 最终方案是“有目标 3M、无目标 1.5M + 目标区域 ROI-QP”。严格模式实测中，
75 个检出帧 = 75 个 3M 状态 = 75 个 ROI 帧，状态错配为 0；目标区 PSNR 为
58.82 dB，接近固定 3M 的 58.86 dB，但文件小约 34.0%。便携包独立复测为
175/175 帧、7 秒、25 fps，PTS 无重复、倒退或大间隔。

可直接在线查看：

- [ROI-QP 设计、FFmpeg 接口与实测](benchmark/docs/roi_qp_design.md)
- [整体架构、分辨率、帧率与 GOP 说明](benchmark/docs/architecture.md)
- [模型、传统算法与三分辨率对比报告](benchmark/docs/benchmark_report_2026-07-31.md)
- [公开数据集选择和合规说明](benchmark/docs/public_dataset_guide.md)
- [一周逐步实现与优化记录](benchmark/docs/one_week_plan.md)
- [Hybrid 五组画质汇总 CSV](benchmark/results/rate_control_hybrid_v4/video_quality_summary.csv)
- [严格状态映射报告](benchmark/results/rate_control_hybrid_v4/hybrid_rate_control_report.md)
- [v4 便携包时间戳验证](benchmark/results/portable_hybrid_v4/timestamp_diagnosis.md)
- [可在线浏览的 v4 C++ 源码](source_v4)

## 上一版归档（benchmark v2.2）

| 文件 | 用途 | 大小 | SHA256 |
|---|---|---:|---|
| `smart_transcoder_benchmark_v2_2_windows_x64.7z` | 免编译便携包：EXE、全部运行 DLL、4 个模型、FFmpeg 工具、文档与实测结果 | 87,813,178 bytes | `C52A93C5F081459AD79E09D407C242D8867EA2E41E629A488D2B55BDBEACD454` |
| `smart_video_transcoder_benchmark_extension_v2_2.7z` | 在已有源码 SDK 上覆盖的源码、模型、脚本、文档和结果增量包 | 11,386,641 bytes | `078FB9984364613D71074C146B91FE021EF2348C1799AF7E4D1D825F31FE3D3E` |

便携包已在脱离源码和构建目录的情况下复测：7 秒/175 帧输入输出均为 25 fps，时长与帧数一致，PTS 单调，动态码率发生 2 次切换。详见 [便携包验证报告](benchmark/results/portable_v2_2/timestamp_diagnosis.md)。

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

解压 `smart_transcoder_hybrid_roi_v4_windows_x64.7z`，把输入录像命名为 `input.mp4` 放到程序目录，
然后运行：

```text
run_hybrid_example.cmd
```

默认使用 CenterFace 640×480，严格执行有目标 3M、无目标 1.5M，并设置
`qoffset=-0.10`、15% 扩框和 16 像素块对齐。`run_dynamic_example.cmd` 和
`run_roi_example.cmd` 用于拆分对照。详细架构、模型选型、一周实施过程和实测报告
均在压缩包 `docs/` 中。

## 说明

- CenterFace/YuNet 在本项目中用于人脸检测，不做身份识别；
- 公开模型指标不能代替公司场景 Precision、Recall、FP/分钟和性能实测；
- FFmpeg/x264/OpenCV/模型许可证已经随包登记，产品化前仍需走公司合规流程。
