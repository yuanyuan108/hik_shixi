#include "smartcoder/roi_qp.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numeric>
#include <stdexcept>
#include <vector>

namespace smartcoder {
namespace {

int align_down(int value, int alignment) {
    return value / alignment * alignment;
}

int align_up(int value, int alignment) {
    return (value + alignment - 1) / alignment * alignment;
}

} // namespace

std::vector<RoiRegion> build_roi_regions(
    const std::vector<Detection>& detections,
    int frame_width,
    int frame_height,
    float padding_ratio,
    float qoffset,
    int alignment) {
    if (frame_width <= 0 || frame_height <= 0) {
        throw std::invalid_argument("ROI frame dimensions must be positive");
    }
    if (padding_ratio < 0.0F || padding_ratio > 1.0F) {
        throw std::invalid_argument("ROI padding must be in [0, 1]");
    }
    if (qoffset < -1.0F || qoffset >= 0.0F) {
        throw std::invalid_argument("ROI qoffset must be in [-1, 0)");
    }
    if (alignment <= 0) {
        throw std::invalid_argument("ROI alignment must be positive");
    }

    std::vector<Detection> ordered = detections;
    std::stable_sort(
        ordered.begin(),
        ordered.end(),
        [](const Detection& first, const Detection& second) {
            return first.score > second.score;
        });

    constexpr int denominator = 1000;
    int numerator =
        static_cast<int>(std::lround(qoffset * denominator));
    if (numerator == 0) {
        numerator = -1;
    }
    const int divisor = std::gcd(std::abs(numerator), denominator);

    std::vector<RoiRegion> regions;
    regions.reserve(ordered.size());
    for (const Detection& detection : ordered) {
        if (detection.box.width <= 0 || detection.box.height <= 0) {
            continue;
        }

        const std::int64_t padding_x = static_cast<std::int64_t>(
            std::lround(detection.box.width * padding_ratio));
        const std::int64_t padding_y = static_cast<std::int64_t>(
            std::lround(detection.box.height * padding_ratio));
        const std::int64_t raw_left =
            static_cast<std::int64_t>(detection.box.x) - padding_x;
        const std::int64_t raw_top =
            static_cast<std::int64_t>(detection.box.y) - padding_y;
        const std::int64_t raw_right =
            static_cast<std::int64_t>(detection.box.x) +
            detection.box.width + padding_x;
        const std::int64_t raw_bottom =
            static_cast<std::int64_t>(detection.box.y) +
            detection.box.height + padding_y;

        const int clipped_left = static_cast<int>(
            std::clamp<std::int64_t>(raw_left, 0, frame_width));
        const int clipped_top = static_cast<int>(
            std::clamp<std::int64_t>(raw_top, 0, frame_height));
        const int clipped_right = static_cast<int>(
            std::clamp<std::int64_t>(raw_right, 0, frame_width));
        const int clipped_bottom = static_cast<int>(
            std::clamp<std::int64_t>(raw_bottom, 0, frame_height));

        const int left = std::max(
            0,
            align_down(clipped_left, alignment));
        const int top = std::max(
            0,
            align_down(clipped_top, alignment));
        const int right = std::min(
            frame_width,
            align_up(clipped_right, alignment));
        const int bottom = std::min(
            frame_height,
            align_up(clipped_bottom, alignment));
        if (right <= left || bottom <= top) {
            continue;
        }

        regions.push_back(RoiRegion{
            Rect{left, top, right - left, bottom - top},
            numerator / divisor,
            denominator / divisor
        });
    }
    return regions;
}

double roi_area_ratio(
    const std::vector<RoiRegion>& regions,
    int frame_width,
    int frame_height) noexcept {
    if (frame_width <= 0 || frame_height <= 0) {
        return 0.0;
    }
    std::int64_t area = 0;
    for (const RoiRegion& region : regions) {
        area += static_cast<std::int64_t>(region.box.width) *
            region.box.height;
    }
    const double frame_area =
        static_cast<double>(frame_width) * frame_height;
    return std::min(1.0, static_cast<double>(area) / frame_area);
}

} // namespace smartcoder
