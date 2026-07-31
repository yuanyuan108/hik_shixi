#pragma once

#include "smartcoder/types.hpp"

#include <string_view>
#include <vector>

namespace cv {
class Mat;
} // namespace cv

namespace smartcoder {

class IDetector {
public:
    virtual ~IDetector() = default;

    virtual std::string_view name() const noexcept = 0;
    virtual std::vector<Detection> detect(const cv::Mat& bgr_frame) = 0;
};

} // namespace smartcoder

