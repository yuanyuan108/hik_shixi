# 公开测试数据集选型与使用边界

## 1. 推荐组合

不要强求一个数据集同时覆盖人脸、车牌、拖尾、夜间和码控。建议分成“检测精度集”与
“视频工程集”，最后再补一小批经公司批准的本地录像。

| 数据集 | 内容与规模 | 适合验证 | 不适合/限制 | 本项目用法 |
|---|---|---|---|---|
| WIDER FACE | 32,203 张图、393,703 张脸，事件、尺度、遮挡和姿态丰富 | 人脸 Precision/Recall、极小脸 | 静态图，不验证时序和拖尾 | 先跑 100 图小样，再跑官方 val |
| CCPD | 超过 30 万张中国车牌图，含 DB/Blur/FN/Rotate/Tilt/Challenge/Green | 中文车牌定位、模糊/旋转/倾斜 | 主要是单图，每图一块牌 | 小样用 IoU 0.7；完整测试按官方子集分组 |
| ChokePoint | 48 段、800×600、30 fps、64,204 张人脸 | 安防入口、遮挡、姿态、清晰度和检测时序 | CC BY-NC 4.0，不能直接用于商用训练/产品 | 只用于研究评测，不随包再分发 |
| UA-DETRAC | 100 个交通监控序列、14 万余帧，天气/遮挡/车辆框 | 汽车拖尾、固定相机、昼夜/雨天、码控 | 标注是车辆，不是车牌；原始数据较大 | 转为短片，评估运动区质量和文件大小 |
| BDD100K | 10 万段约 40 秒、720p/30 fps 行车视频，昼夜/天气多样 | 夜间、雨天、运动复杂度、编码压力 | 不是固定安防机位；无脸/车牌精确框 | 作为补充运动与夜间视频，不做车牌检出率 |
| UFPR-ALPR | 4,500 张、150 辆车，车辆与相机都运动，牌和字符标注 | 移动车牌、汽车/摩托车 | 巴西车牌域不同，下载前需接受协议 | 只做跨域补充，不替代 CCPD |

权威入口：

- WIDER FACE：<https://mmlab.ie.cuhk.edu.hk/projects/WIDERFace/>
- CCPD：<https://github.com/detectRecog/CCPD>
- ChokePoint：<https://zenodo.org/records/815657>
- UA-DETRAC 论文：<https://arxiv.org/abs/1511.04136>
- BDD100K：<https://www.bdd100k.com/>
- UFPR-ALPR：<https://web.inf.ufpr.br/vri/databases/ufpr-alpr/>

## 2. 本工程的一键小样

```powershell
.\scripts\download_public_mini_datasets.ps1 -FaceImages 100 -PlateImages 100
.\scripts\run_detection_matrix.ps1
```

下载脚本通过 Hugging Face dataset server 获取 WIDER FACE validation 与 CCPD 的前
100 条镜像记录。它只用于验证评测代码和得到初步方向，**不是随机抽样，也不是正式
排行榜结果**。原图不会进入源码包或 GitHub，仓库只保存脚本与聚合结果。

完整测试时，把官方数据解压到 D 盘，再转换成统一清单：

```text
image_path,scene,object_type,x,y,width,height
images/00001.jpg,night,face,120,80,42,47
```

`smart_detector_benchmark.exe` 支持一图多框、IoU 一对一匹配、三种安防分辨率重采样、
逐图耗时、目标存在帧指标以及按目标高度 `<16 / 16~32 / >32` 分桶召回率。

## 3. 安防场景采样表

每个目标类型至少覆盖：

| 维度 | 建议分组 |
|---|---|
| 源分辨率 | 704×576、1280×720、1920×1080，可选 2560×1440 |
| 光照 | 白天、逆光、夜间补光、低照度噪声 |
| 目标尺度 | 高度 `<16`、`16~32`、`>32` 像素，并保留原始高度 |
| 运动 | 静止、慢速、汽车高速、电瓶车横穿、相机抖动 |
| 遮挡/姿态 | 正面、侧面、倾斜、部分遮挡、多人/多车 |
| 编码难度 | 静态背景、树叶/雨雪、噪声、快速纹理和场景切换 |

训练/阈值校准/最终测试必须按“视频片段”划分，不能把相邻帧拆到不同集合。公开人脸和
车牌属于敏感数据，下载、使用、留存和再分发仍需服从公司制度与各数据集许可。
