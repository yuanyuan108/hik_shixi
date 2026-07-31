#pragma once

#include "smartcoder/bitrate_controller.hpp"
#include "smartcoder/types.hpp"

#include <cstdint>
#include <fstream>
#include <string>
#include <vector>

namespace smartcoder {

struct FrameMetrics {
    std::int64_t frame_index{};
    std::int64_t pts{};
    double pts_seconds{};
    int detection_count{};
    float max_score{};
    BitrateState bitrate_state{BitrateState::Low};
    std::int64_t target_bitrate_bps{};
    bool state_changed{};
    double convert_ms{};
    double inference_ms{};
    double overlay_ms{};
    double encode_submit_ms{};
    int roi_count{};
    double roi_area_ratio{};
    float roi_qoffset{};
    std::vector<Detection> detections;
};

class MetricsLogger {
public:
    explicit MetricsLogger(const std::string& path);

    void write(const FrameMetrics& metrics);
    void flush();

private:
    std::ofstream output_;
};

} // namespace smartcoder
