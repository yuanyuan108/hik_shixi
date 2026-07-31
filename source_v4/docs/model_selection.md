# 模型选型：从可运行基线到最终候选

## 1. 名称先说清

项目中没有“YUVNet”。**YuNet** 是轻量人脸检测模型；**YUV** 是视频像素格式。
本工程先用 YuNet 跑通，再接入 CenterFace；两者都只检测人脸位置，不做身份识别。

## 2. 为什么第一版用 YuNet

- OpenCV 直接提供 `FaceDetectorYN` C++ 接口，接入风险低；
- 模型只有约 227 KB，适合先验证 FFmpeg/YUV/AI/编码完整闭环；
- OpenCV Zoo 模型目录许可清晰；
- 作为小模型基线，能量化“换更强模型增加了多少精度和耗时”。

YuNet 的定位是工程基线，不是未经本地测试就宣称的最终模型。

## 3. 为什么增强版选择 CenterFace

CenterFace 是单阶段、anchor-free 的人脸检测与五点定位模型。官方仓库提供 ONNX、
OpenCV C++ 示例和 MIT 许可证，模型约 7.3 MB，适合 PC CPU 原型和后续
OpenVINO/GPU 优化。

官方论文/仓库公开数据（用于候选筛选，不代替本地测试）：

| 数据/配置 | Easy | Medium | Hard |
|---|---:|---:|---:|
| WIDER FACE Val，多尺度 + flip | 0.935 | 0.924 | 0.875 |
| 官方仓库原图单次推理示例 | 0.922 | 0.911 | 0.782 |

官方仓库还给出 640×480 在 RTX 2080 Ti 约 5.5 ms 的参考值。硬件和推理后端不同，
不能把它写成本机结果；本项目会从 CSV 统计当前 PC 的平均/P95。

CenterFace 作为默认最终候选的原因是：公开精度明显、模型大小适中、ONNX 可移植、
权重和代码许可相对清晰，而且输出解析/NMS 能展示真实工程能力。

公开依据：

- CenterFace 官方仓库：<https://github.com/Star-Clouds/CenterFace>
- CenterFace 论文：<https://arxiv.org/abs/1911.03599>
- YuNet / OpenCV Zoo：<https://github.com/opencv/opencv_zoo/tree/main/models/face_detection_yunet>

## 4. 为什么不直接打包 SCRFD 权重

SCRFD 的公开精度更高。例如官方表中 SCRFD-2.5G 在 WIDER FACE
easy/medium/hard 为 93.78/92.16/77.87，SCRFD-10G 为
95.16/93.87/83.05。但 InsightFace 官方说明：代码为 MIT，官方提供的训练数据和
预训练模型仅限非商业研究。

公司场景不能只看 mAP 就捆绑权重。必须同时确认代码、权重、训练数据和商用许可。
因此工程保留可替换接口，等导师确认合规或接入公司模型后再做 SCRFD/公司模型 A/B。

许可说明来源：<https://github.com/deepinsight/insightface/tree/master/model_zoo>

## 5. 最终模型由数据决定

同一批按“视频片段”划分的数据上对比 YuNet、CenterFace、公司模型：

| 维度 | 必测指标 |
|---|---|
| 检测精度 | Precision、Recall、F1、FP/分钟、帧级目标存在召回率 |
| 分场景 | 白天、夜晚、遮挡、运动模糊、小脸、多人脸 |
| 性能 | 720p/1080p 平均和 P95 推理耗时、处理 FPS、CPU、内存 |
| 编码价值 | 漏升/误升高码率秒数、码率切换次数、空间节省 |
| 工程性 | ONNX 算子兼容、模型大小、长视频稳定性 |
| 合规 | 代码、权重、训练数据、再分发与商用权限 |

建议初始阈值：

| 模型 | 输入 | 阈值 | 用途 |
|---|---|---:|---|
| YuNet | 320×320 | 0.90 | 低误检轻量基线 |
| CenterFace | 640×480 | 0.35 | 增强版起点 |

阈值不是常量真理，应在校准集上画 Precision-Recall 曲线，最终测试集只评估一次。

## 6. 可替换架构

```cpp
class IDetector {
public:
    virtual std::string_view name() const noexcept = 0;
    virtual std::vector<Detection> detect(const cv::Mat& bgr) = 0;
};
```

模型适配器只负责预处理、推理、输出解析和 NMS；FFmpeg 解码、YUV 叠框、码率
状态机、编码、封装和日志完全复用。后续接 `CompanyDetector` 或已授权的车牌 ONNX
时不需要重写视频主链路。
