#include "smartcoder/yuv_overlay.hpp"

#include <algorithm>
#include <stdexcept>

namespace smartcoder {
namespace {

constexpr std::uint8_t kWhiteLuma = 235;
constexpr std::uint8_t kNeutralChroma = 128;

void set_white_pixel(const Yuv420pView& frame, int x, int y) {
    if (x < 0 || y < 0 || x >= frame.width || y >= frame.height) {
        return;
    }

    frame.y[y * frame.y_stride + x] = kWhiteLuma;
    const int chroma_x = x / 2;
    const int chroma_y = y / 2;
    frame.u[chroma_y * frame.u_stride + chroma_x] = kNeutralChroma;
    frame.v[chroma_y * frame.v_stride + chroma_x] = kNeutralChroma;
}

Rect clamp_rect(Rect rect, int width, int height) {
    const int left = std::clamp(rect.x, 0, width);
    const int top = std::clamp(rect.y, 0, height);
    const int right = std::clamp(rect.x + rect.width, 0, width);
    const int bottom = std::clamp(rect.y + rect.height, 0, height);
    return Rect{left, top, std::max(0, right - left), std::max(0, bottom - top)};
}

} // namespace

void draw_boxes_yuv420p(
    const Yuv420pView& frame,
    const std::vector<Detection>& detections,
    int thickness) {
    if (!frame.y || !frame.u || !frame.v ||
        frame.width <= 0 || frame.height <= 0 ||
        frame.y_stride < frame.width ||
        frame.u_stride < frame.width / 2 ||
        frame.v_stride < frame.width / 2) {
        throw std::invalid_argument("invalid YUV420P frame view");
    }
    if (thickness <= 0) {
        throw std::invalid_argument("box thickness must be positive");
    }

    for (const Detection& detection : detections) {
        const Rect box = clamp_rect(detection.box, frame.width, frame.height);
        if (box.width <= 0 || box.height <= 0) {
            continue;
        }

        const int left = box.x;
        const int top = box.y;
        const int right = box.x + box.width - 1;
        const int bottom = box.y + box.height - 1;
        const int effective_thickness =
            std::min({thickness, box.width, box.height});

        for (int offset = 0; offset < effective_thickness; ++offset) {
            for (int x = left; x <= right; ++x) {
                set_white_pixel(frame, x, top + offset);
                set_white_pixel(frame, x, bottom - offset);
            }
            for (int y = top; y <= bottom; ++y) {
                set_white_pixel(frame, left + offset, y);
                set_white_pixel(frame, right - offset, y);
            }
        }
    }
}

} // namespace smartcoder

