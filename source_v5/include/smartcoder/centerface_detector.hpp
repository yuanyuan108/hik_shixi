#pragma once

#include "smartcoder/detector.hpp"

#include <memory>
#include <string>
#include <vector>

namespace cv {
class Mat;
} // namespace cv

namespace smartcoder {

class CenterfaceDetector final : public IDetector {
public:
    CenterfaceDetector(
        const std::string& model_path,
        int input_width,
        int input_height,
        float score_threshold,
        float nms_threshold,
        int top_k);
    ~CenterfaceDetector();

    CenterfaceDetector(const CenterfaceDetector&) = delete;
    CenterfaceDetector& operator=(const CenterfaceDetector&) = delete;
    CenterfaceDetector(CenterfaceDetector&&) noexcept;
    CenterfaceDetector& operator=(CenterfaceDetector&&) noexcept;

    std::string_view name() const noexcept override;
    std::vector<Detection> detect(const cv::Mat& bgr_frame) override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace smartcoder
