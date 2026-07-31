#pragma once

#include "smartcoder/detector.hpp"

#include <memory>
#include <string>
#include <string_view>

namespace smartcoder {

inline bool is_supported_detector(std::string_view name) noexcept {
    return name == "haar" ||
        name == "yunet" ||
        name == "centerface" ||
        name == "lpd_yunet" ||
        name == "traditional_plate";
}

inline bool detector_requires_model(std::string_view name) noexcept {
    return name != "traditional_plate";
}

std::unique_ptr<IDetector> create_detector(
    const std::string& name,
    const std::string& model_path,
    int input_width,
    int input_height,
    float score_threshold,
    float nms_threshold,
    int top_k);

} // namespace smartcoder
