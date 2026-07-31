# 第三方依赖登记

进入公司内网前填写准确版本、来源地址和 SHA256。不要只写“最新版”。

| 名称 | 版本/提交 | 用途 | 来源 | SHA256 | 许可证 | 备注 |
|---|---|---|---|---|---|---|
| FFmpeg | 8.1.2 full shared | 解复用/解码/编码/封装 | gyan.dev 官方构建页 | `cba748...9d2d`（下载包） | GPL 构建 | `ffmpeg -buildconf` 归档 |
| x264 | 随上述 FFmpeg 构建 | H.264 动态码率基线 | FFmpeg 构建内 | 随包 | GPL 或商业许可 | 产品化需合规评审 |
| OpenCV | 4.5.4 Windows x64 动态库 | DNN 和图像处理 | 本机已有官方 Windows 包 | 见 `package_sha256.csv` | Apache-2.0 | vc15 二进制供 VS2019 使用 |
| YuNet ONNX | `face_detection_yunet_2021dec.onnx` | 第一版人脸检测 | OpenCV Zoo 固定提交 | `b0e63e...15f3` | MIT（模型目录） | 与 OpenCV 4.5.4 兼容 |
| CenterFace ONNX | 官方仓库 `centerface.onnx` | 最终人脸检测候选 | Star-Clouds/CenterFace | 见 `package_sha256.csv` | MIT | 7.3 MB，需本地 A/B |
| Haar cascade | OpenCV 4.x 固定提交 | 传统人脸基线 | OpenCV data | `0f7d45...afb0` | Apache-2.0 | 不是 AI 模型 |
| LPD-YuNet ONNX | `2023mar` | 中文车牌检测 | OpenCV Zoo 固定提交 | `6d4978...39c7` | Apache-2.0 | 4.1 MB，仅做定位 |
| CMake | 3.30.1 | 构建系统 | cmake.org | 未打入运行包 | BSD-3-Clause | |

建议在蓝网打包目录执行：

```powershell
Get-ChildItem -File -Recurse | Get-FileHash -Algorithm SHA256 |
    Select-Object Path, Hash |
    Export-Csv package_sha256.csv -NoTypeInformation -Encoding UTF8
```
