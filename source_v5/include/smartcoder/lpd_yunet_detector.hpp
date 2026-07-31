#pragma once

#include "smartcoder/detector.hpp"

#include <memory>
#include <string>

namespace smartcoder {

class LpdYunetDetector final : public IDetector {
public:
    LpdYunetDetector(
        const std::string& model_path,
        int input_width,
        int input_height,
        float score_threshold,
        float nms_threshold,
        int top_k);
    ~LpdYunetDetector() override;

    LpdYunetDetector(LpdYunetDetector&&) noexcept;
    LpdYunetDetector& operator=(LpdYunetDetector&&) noexcept;
    LpdYunetDetector(const LpdYunetDetector&) = delete;
    LpdYunetDetector& operator=(const LpdYunetDetector&) = delete;

    std::string_view name() const noexcept override;
    std::vector<Detection> detect(const cv::Mat& bgr_frame) override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace smartcoder
