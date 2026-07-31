#pragma once

#include "smartcoder/types.hpp"

#include <cstdint>
#include <vector>

namespace smartcoder {

struct Yuv420pView {
    std::uint8_t* y{};
    std::uint8_t* u{};
    std::uint8_t* v{};
    int y_stride{};
    int u_stride{};
    int v_stride{};
    int width{};
    int height{};
};

void draw_boxes_yuv420p(
    const Yuv420pView& frame,
    const std::vector<Detection>& detections,
    int thickness = 3);

} // namespace smartcoder

