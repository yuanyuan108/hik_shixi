#include "smartcoder/metrics_logger.hpp"

#include <iomanip>
#include <stdexcept>

namespace smartcoder {

MetricsLogger::MetricsLogger(const std::string& path)
    : output_(path, std::ios::out | std::ios::trunc) {
    if (!output_) {
        throw std::runtime_error("cannot create metrics file: " + path);
    }
    output_
        << "frame_index,pts,pts_seconds,detection_count,max_score,"
        << "bitrate_state,target_bitrate_bps,state_changed,"
        << "convert_ms,inference_ms,overlay_ms,encode_submit_ms,"
        << "roi_count,roi_area_ratio,roi_qoffset,boxes_xywh\n";
}

void MetricsLogger::write(const FrameMetrics& metrics) {
    output_
        << metrics.frame_index << ','
        << metrics.pts << ','
        << std::fixed << std::setprecision(6) << metrics.pts_seconds << ','
        << metrics.detection_count << ','
        << std::setprecision(5) << metrics.max_score << ','
        << to_string(metrics.bitrate_state) << ','
        << metrics.target_bitrate_bps << ','
        << (metrics.state_changed ? 1 : 0) << ','
        << std::setprecision(3)
        << metrics.convert_ms << ','
        << metrics.inference_ms << ','
        << metrics.overlay_ms << ','
        << metrics.encode_submit_ms << ','
        << metrics.roi_count << ','
        << std::setprecision(6) << metrics.roi_area_ratio << ','
        << std::setprecision(4) << metrics.roi_qoffset << ',';
    for (std::size_t index = 0; index < metrics.detections.size(); ++index) {
        if (index != 0) {
            output_ << '|';
        }
        const Detection& detection = metrics.detections[index];
        output_
            << detection.box.x << ':'
            << detection.box.y << ':'
            << detection.box.width << ':'
            << detection.box.height << ':'
            << std::setprecision(5) << detection.score;
    }
    output_ << '\n';

    if (!output_) {
        throw std::runtime_error("failed to write metrics file");
    }
}

void MetricsLogger::flush() {
    output_.flush();
}

} // namespace smartcoder
