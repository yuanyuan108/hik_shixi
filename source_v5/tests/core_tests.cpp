#include "smartcoder/bitrate_controller.hpp"
#include "smartcoder/cli.hpp"
#include "smartcoder/roi_qp.hpp"
#include "smartcoder/yuv_overlay.hpp"

#include <algorithm>
#include <cstdint>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void test_bitrate_hysteresis() {
    smartcoder::BitrateController controller({
        1'500'000,
        3'000'000,
        2,
        3,
        3
    });

    require(controller.current().state == smartcoder::BitrateState::Low,
            "controller must start low");
    require(controller.update(true).state == smartcoder::BitrateState::Low,
            "one hit must not switch high");

    const auto high = controller.update(true);
    require(high.state == smartcoder::BitrateState::High,
            "two hits must switch high");
    require(high.state_changed, "high transition must be reported");
    require(high.target_bitrate_bps == 3'000'000,
            "high bitrate mismatch");

    require(controller.update(false).state == smartcoder::BitrateState::High,
            "one miss must keep high");
    require(controller.update(false).state == smartcoder::BitrateState::High,
            "two misses must keep high");

    const auto low = controller.update(false);
    require(low.state == smartcoder::BitrateState::Low,
            "three misses must switch low");
    require(low.state_changed, "low transition must be reported");
    require(low.target_bitrate_bps == 1'500'000,
            "low bitrate mismatch");
}

void test_detection_window_is_rolling() {
    smartcoder::BitrateController controller({
        1'500'000,
        3'000'000,
        2,
        3,
        2
    });

    controller.update(true);
    controller.update(false);
    const auto decision = controller.update(true);
    require(decision.state == smartcoder::BitrateState::High,
            "two hits within rolling window must switch high");
}

void test_yuv_overlay() {
    constexpr int width = 8;
    constexpr int height = 6;
    std::vector<std::uint8_t> y(width * height, 16);
    std::vector<std::uint8_t> u(width * height / 4, 90);
    std::vector<std::uint8_t> v(width * height / 4, 240);

    smartcoder::Yuv420pView frame{
        y.data(), u.data(), v.data(),
        width, width / 2, width / 2,
        width, height
    };
    smartcoder::draw_boxes_yuv420p(
        frame,
        {{{1, 1, 5, 4}, 0.95F}},
        1);

    require(y[1 * width + 1] == 235, "top-left luma pixel not drawn");
    require(y[2 * width + 3] == 16, "box interior must stay unchanged");
    require(u[0] == 128 && v[0] == 128,
            "chroma for white box must be neutral");
}

void test_yuv_overlay_clamps_boxes() {
    constexpr int width = 4;
    constexpr int height = 4;
    std::vector<std::uint8_t> y(width * height, 16);
    std::vector<std::uint8_t> u(width * height / 4, 128);
    std::vector<std::uint8_t> v(width * height / 4, 128);

    smartcoder::Yuv420pView frame{
        y.data(), u.data(), v.data(),
        width, width / 2, width / 2,
        width, height
    };
    smartcoder::draw_boxes_yuv420p(
        frame,
        {{{-2, -2, 4, 4}, 0.9F}},
        1);

    require(std::count(y.begin(), y.end(), static_cast<std::uint8_t>(235)) > 0,
            "partially visible box must be drawn");
}

void test_roi_regions_are_padded_aligned_and_prioritized() {
    const std::vector<smartcoder::Detection> detections{
        {{13, 17, 31, 29}, 0.50F},
        {{80, 60, 30, 30}, 0.90F}
    };
    const auto regions = smartcoder::build_roi_regions(
        detections,
        100,
        80,
        0.10F,
        -0.10F,
        16);

    require(regions.size() == 2, "ROI region count mismatch");
    require(regions[0].box.x == 64 && regions[0].box.y == 48,
            "highest-score ROI must be first and aligned");
    require(regions[0].box.width == 36 &&
                regions[0].box.height == 32,
            "edge ROI must be clipped to the frame");
    require(regions[1].box.x == 0 && regions[1].box.y == 0 &&
                regions[1].box.width == 48 &&
                regions[1].box.height == 64,
            "ROI padding/alignment mismatch");
    require(regions[0].qoffset_numerator == -1 &&
                regions[0].qoffset_denominator == 10,
            "ROI qoffset rational mismatch");

    const double area_ratio =
        smartcoder::roi_area_ratio(regions, 100, 80);
    require(area_ratio > 0.52 && area_ratio < 0.53,
            "ROI area ratio mismatch");
}

void test_command_line_stages_and_bitrates() {
    const char* arguments[] = {
        "smart_transcoder",
        "--stage", "dynamic",
        "--input", "input.mp4",
        "--output", "output.mp4",
        "--model", "yunet.onnx",
        "--low-bitrate", "1.5M",
        "--high-bitrate", "3000k",
        "--detector-size", "320x240"
    };

    auto* mutable_arguments = const_cast<char**>(arguments);
    const auto options = smartcoder::parse_command_line(
        static_cast<int>(sizeof(arguments) / sizeof(arguments[0])),
        mutable_arguments);

    require(options.stage == smartcoder::PipelineStage::Dynamic,
            "CLI stage mismatch");
    require(options.low_bitrate_bps == 1'500'000,
            "CLI low bitrate mismatch");
    require(options.high_bitrate_bps == 3'000'000,
            "CLI high bitrate mismatch");
    require(options.detector_width == 320 && options.detector_height == 240,
            "CLI detector size mismatch");
}

void test_traditional_plate_does_not_require_model() {
    const char* arguments[] = {
        "smart_transcoder",
        "--stage", "detect",
        "--input", "input.mp4",
        "--output", "output.mp4",
        "--detector", "traditional_plate",
        "--high-bitrate", "1.5M"
    };
    auto* mutable_arguments = const_cast<char**>(arguments);
    const auto options = smartcoder::parse_command_line(
        static_cast<int>(sizeof(arguments) / sizeof(arguments[0])),
        mutable_arguments);
    require(options.model_path.empty(),
            "traditional plate baseline must not require a model");
    require(options.detector_name == "traditional_plate",
            "traditional plate detector name mismatch");
}

void test_roi_command_line_options() {
    const char* arguments[] = {
        "smart_transcoder",
        "--stage", "roi",
        "--input", "input.mp4",
        "--output", "output.mp4",
        "--detector", "centerface",
        "--model", "centerface.onnx",
        "--fixed-bitrate", "3M",
        "--roi-qoffset", "-0.125",
        "--roi-padding", "0.2",
        "--roi-alignment", "16"
    };
    auto* mutable_arguments = const_cast<char**>(arguments);
    const auto options = smartcoder::parse_command_line(
        static_cast<int>(sizeof(arguments) / sizeof(arguments[0])),
        mutable_arguments);
    require(options.stage == smartcoder::PipelineStage::Roi,
            "ROI CLI stage mismatch");
    require(options.fixed_bitrate_bps == 3'000'000,
            "ROI CLI bitrate mismatch");
    require(options.roi_qoffset < -0.124F &&
                options.roi_qoffset > -0.126F,
            "ROI CLI qoffset mismatch");
    require(options.roi_padding > 0.199F &&
                options.roi_padding < 0.201F,
            "ROI CLI padding mismatch");
    require(options.roi_alignment == 16,
            "ROI CLI alignment mismatch");
}

void test_hybrid_command_line_options() {
    const char* arguments[] = {
        "smart_transcoder",
        "--stage", "hybrid",
        "--input", "input.mp4",
        "--output", "output.mp4",
        "--detector", "centerface",
        "--model", "centerface.onnx",
        "--low-bitrate", "1.5M",
        "--high-bitrate", "3M",
        "--roi-qoffset", "-0.10",
        "--enter-hits", "1",
        "--enter-window", "1",
        "--exit-misses", "1"
    };
    auto* mutable_arguments = const_cast<char**>(arguments);
    const auto options = smartcoder::parse_command_line(
        static_cast<int>(sizeof(arguments) / sizeof(arguments[0])),
        mutable_arguments);
    require(options.stage == smartcoder::PipelineStage::Hybrid,
            "hybrid CLI stage mismatch");
    require(options.low_bitrate_bps == 1'500'000 &&
                options.high_bitrate_bps == 3'000'000,
            "hybrid CLI bitrate mismatch");
    require(options.enter_hits == 1 &&
                options.enter_window == 1 &&
                options.exit_misses == 1,
            "hybrid strict switching options mismatch");
}

} // namespace

int main() {
    try {
        test_bitrate_hysteresis();
        test_detection_window_is_rolling();
        test_yuv_overlay();
        test_yuv_overlay_clamps_boxes();
        test_roi_regions_are_padded_aligned_and_prioritized();
        test_command_line_stages_and_bitrates();
        test_traditional_plate_does_not_require_model();
        test_roi_command_line_options();
        test_hybrid_command_line_options();
        std::cout << "All smartcoder core tests passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Test failed: " << error.what() << '\n';
        return 1;
    }
}
