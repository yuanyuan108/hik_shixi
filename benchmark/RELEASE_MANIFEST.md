# Hybrid ROI-QP v4 发布清单

发布时间：2026-07-31

## 文件校验

| 文件 | 字节 | SHA256 |
|---|---:|---|
| `smart_transcoder_hybrid_roi_v4_windows_x64.7z` | 87,850,459 | `88945CBE460FD076A2A8C3F59F84EDB33C522A630A18D4991180A7C16A60B819` |
| `smart_video_transcoder_hybrid_roi_extension_v4.7z` | 11,418,320 | `46B395DEDA1E3FA8BC466D0011E215C832CA8A90CC8385B9DAFD3D5DB4A6E5B4` |

两个压缩包均已执行 `7z t`，结果为 `Everything is Ok`。

## 便携包复测

- 运行位置：独立打包目录，不依赖源码或构建目录 DLL；
- 输入：640×480、25 fps、7 秒、175 帧；
- 输出：640×480、25 fps、7 秒、175 帧；
- 模式：严格 hybrid，有目标 3M、无目标 1.5M，并设置 `qoffset=-0.10`；
- 检出帧/高状态帧/ROI 帧：75/75/75，状态错配 0；平均 ROI 面积占比 25.33%；
- PTS：中位数/P95 间隔均为 40 ms，无大间隔、重复或非单调时间戳；
- 结论：PASS。

同一 smoke 样本中，hybrid 目标区 PSNR 为 58.82 dB，接近固定 3M 的 58.86 dB，
文件比固定 3M 小约 34.0%；相比仅全局动态码率，文件小约 11.3%，目标区 PSNR
高约 1.97 dB。

## 内容边界

仓库和压缩包不包含 WIDER FACE、CCPD 等公开数据集镜像，也不包含任何公司视频。脚本可在有网络的外网机器下载公开测试小样，传入内网时应另行完成数据许可和安全审查。
