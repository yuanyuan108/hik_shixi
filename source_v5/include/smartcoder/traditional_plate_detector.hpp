#pragma once

#include "smartcoder/detector.hpp"

#include <memory>

namespace smartcoder {

class TraditionalPlateDetector final : public IDetector {
public:
    TraditionalPlateDetector(
        int input_width,
        int input_height,
        float score_threshold,
        float nms_threshold,
        int top_k);
    ~TraditionalPlateDetector() override;

    TraditionalPlateDetector(TraditionalPlateDetector&&) noexcept;
    TraditionalPlateDetector& operator=(TraditionalPlateDetector&&) noexcept;
    TraditionalPlateDetector(const TraditionalPlateDetector&) = delete;
    TraditionalPlateDetector& operator=(const TraditionalPlateDetector&) = delete;

    std::string_view name() const noexcept override;
    std::vector<Detection> detect(const cv::Mat& bgr_frame) override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace smartcoder
