# 本机验证报告

验证日期：2026-07-24  
工程路径：`D:\HikvisionIntern\smart_video_transcoder`

## 1. 构建环境

| 项目 | 实测值 |
|---|---|
| 编译器 | Visual Studio 2019 / MSVC 19.29 x64 |
| CMake | 3.30.1 |
| FFmpeg | 8.1.2 full shared |
| OpenCV | 4.5.4 Windows x64 动态库 |
| 编码器 | libx264 |
| 基线模型 | YuNet 2021dec，345,535 bytes |
| 最终候选 | CenterFace ONNX，7,532,772 bytes |

FFmpeg 下载包 SHA256：

```text
cba748035c21ce1431d0823c7a3a711f38616f89f87a265dceddf9b7f6749d2d
```

CenterFace 模型 SHA256：

```text
77e394b51108381b4c4f7b4baf1c64ca9f4aba73e5e803b2636419578913b5fe
```

YuNet 模型 SHA256：

```text
b0e63eddb7fad35ad1a23f066507b4f3d49de64ad82a3d2ec1e6bf3ba25815f3
```

## 2. 自动测试

MSVC Release 构建成功。CTest 两项全部通过：

```text
smartcoder_detector_smoke  Passed
smartcoder_core_tests      Passed
100% tests passed, 0 tests failed
```

覆盖内容：

- CenterFace、YuNet ONNX 均可由当前 OpenCV 加载并完成一次前向推理；
- 码率迟滞状态机进入/退出逻辑；
- YUV420P 叠框和越界裁剪；
- 命令行阶段、码率和检测尺寸解析。

## 3. 三阶段端到端测试

输入为 7 秒、640×480、25 fps、175 帧的短片：

```text
0～2 s   无人脸测试图
2～5 s   单人脸
5～7 s   无人脸测试图
```

这只是功能 smoke test，不是检出率结论。测试图片不进入最终压缩包。

| 阶段 | 结果 |
|---|---|
| `fixed` | 175/175 帧完成解码、YUV420P、3 Mbps 目标编码和 MP4 封装 |
| `detect` | YuNet 检出 75 帧，输出框位置正确，始终使用 3 Mbps 目标 |
| `dynamic` | CenterFace 检出 75 帧；码率在第 51 帧升高、第 139 帧降低 |

动态阶段时序与预期一致：

- 人脸从第 50 帧开始出现；
- 默认最近 3 帧中 2 帧命中，因此第 51 帧进入高码率；
- 人脸在第 124 帧结束；
- 连续 15 帧未检出，因此第 139 帧返回低码率；
- 高码率状态 88 帧，切换 2 次。

## 4. 本机性能与文件结果

| 模型/阶段 | 检出帧 | 平均推理 ms | P95 推理 ms |
|---|---:|---:|---:|
| YuNet 320×320 | 75/175 | 10.160 | 13.882 |
| CenterFace 640×480 | 75/175 | 56.126 | 64.119 |

| 输出 | 大小 |
|---|---:|
| 固定 3 Mbps | 2,318,456 bytes |
| YuNet 检测 + 固定 3 Mbps | 2,318,589 bytes |
| CenterFace 动态 1.5/3 Mbps | 1,727,947 bytes |

在这个 7 秒 smoke test 上，动态文件相对固定 3 Mbps 小约 25.5%。由于片段很短、
内容复杂度和强制 I 帧影响明显，这个比例不能作为产品收益结论。

## 5. 音频复制测试

另生成 3 秒 H.264 + AAC 输入，经过固定码率转码后 `ffprobe` 结果：

```text
video: h264, duration=3.000000
audio: aac,  duration=3.000000
```

说明音频包的流映射、时间戳换算和重新封装工作正常。

## 6. 已知解释

- 码率是编码器窗口目标。静态画面在未启用 filler 时可能低于目标，切换后的实际
  码率也受 VBV/GOP 历史影响，因此不能用单帧字节数验收；
- 当前 PC 上 CenterFace 640×480 单线程推理约 56 ms，离 25 fps 实时还有差距，
  这正好形成后续 OpenVINO、GPU、隔帧检测/跟踪和流水线并行的优化依据；
- 本报告的 75/75 与 0/100 只说明测试序列工作正常，不能写成模型检出率。真实
  Precision/Recall/FP 每分钟必须按 `experiment_template.md` 使用独立标注集评估；
- OpenCV 4.5.4 与 YuNet 2021dec 配套。实验中已确认 2023mar 权重在该版本
  `FaceDetectorYN` 前向不兼容，因此交付包使用已实测通过的固定版本。

## 7. 可复现命令

```powershell
.\scripts\build_msvc.ps1 -Config Release

.\build-msvc\Release\smart_transcoder.exe `
  --stage dynamic `
  --input .\samples\smoke_input.mp4 `
  --output .\samples\smoke_dynamic.mp4 `
  --detector centerface `
  --model .\third_party\models\centerface.onnx `
  --detector-size 640x480 `
  --score-threshold 0.35 `
  --low-bitrate 1.5M `
  --high-bitrate 3M `
  --metrics .\samples\smoke_metrics.csv
```
