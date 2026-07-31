#pragma once

#include "smartcoder/detector.hpp"

#include <memory>
#include <string>

namespace smartcoder {

class HaarDetector final : public IDetector {
public:
    HaarDetector(
        const std::string& cascade_path,
        int input_width,
        int input_height);
    ~HaarDetector() override;

    HaarDetector(HaarDetector&&) noexcept;
    HaarDetector& operator=(HaarDetector&&) noexcept;
    HaarDetector(const HaarDetector&) = delete;
    HaarDetector& operator=(const HaarDetector&) = delete;

    std::string_view name() const noexcept override;
    std::vector<Detection> detect(const cv::Mat& bgr_frame) override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace smartcoder
