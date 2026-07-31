#pragma once

#include "smartcoder/types.hpp"

#include <vector>

namespace smartcoder {

struct RoiRegion {
    Rect box;
    int qoffset_numerator{};
    int qoffset_denominator{1000};
};

std::vector<RoiRegion> build_roi_regions(
    const std::vector<Detection>& detections,
    int frame_width,
    int frame_height,
    float padding_ratio,
    float qoffset,
    int alignment);

double roi_area_ratio(
    const std::vector<RoiRegion>& regions,
    int frame_width,
    int frame_height) noexcept;

} // namespace smartcoder
