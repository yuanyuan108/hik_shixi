#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace smartcoder {

struct Rect {
    int x{};
    int y{};
    int width{};
    int height{};
};

struct Detection {
    Rect box;
    float score{};
};

enum class PipelineStage {
    Fixed,
    Detect,
    Dynamic,
    Roi,
    Hybrid
};

inline const char* to_string(PipelineStage stage) noexcept {
    switch (stage) {
    case PipelineStage::Fixed:
        return "fixed";
    case PipelineStage::Detect:
        return "detect";
    case PipelineStage::Dynamic:
        return "dynamic";
    case PipelineStage::Roi:
        return "roi";
    case PipelineStage::Hybrid:
        return "hybrid";
    }
    return "unknown";
}

struct PipelineOptions {
    std::string input_path;
    std::string output_path;
    std::string model_path;
    std::string metrics_path{"frame_metrics.csv"};
    std::string encoder_name{"libx264"};
    std::string preset{"veryfast"};
    std::string detector_name{"centerface"};
    PipelineStage stage{PipelineStage::Hybrid};

    std::int64_t fixed_bitrate_bps{3'000'000};
    std::int64_t high_bitrate_bps{3'000'000};
    std::int64_t low_bitrate_bps{1'500'000};

    int detector_width{640};
    int detector_height{480};
    float score_threshold{0.35F};
    float nms_threshold{0.3F};
    int top_k{5000};

    int enter_hits{2};
    int enter_window{3};
    int exit_misses{15};
    int box_thickness{3};
    int gop_size{0};
    int roi_alignment{16};
    float roi_qoffset{-0.10F};
    float roi_padding{0.15F};
    bool copy_audio{true};
    bool force_keyframe_on_switch{true};
};

} // namespace smartcoder
