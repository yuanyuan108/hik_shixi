#include "smartcoder/cli.hpp"

#include "smartcoder/detector_factory.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

namespace smartcoder {
namespace {

std::string lower_copy(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return value;
}

std::int64_t parse_bitrate(const std::string& text) {
    const std::string value = lower_copy(text);
    std::size_t used = 0;
    const double number = std::stod(value, &used);
    if (number <= 0.0) {
        throw std::invalid_argument("bitrate must be positive: " + text);
    }

    const std::string suffix = value.substr(used);
    double multiplier = 1.0;
    if (suffix.empty() || suffix == "bps") {
        multiplier = 1.0;
    } else if (suffix == "k" || suffix == "kbps") {
        multiplier = 1'000.0;
    } else if (suffix == "m" || suffix == "mbps") {
        multiplier = 1'000'000.0;
    } else {
        throw std::invalid_argument("unsupported bitrate suffix: " + text);
    }

    const double result = number * multiplier;
    if (result > static_cast<double>(std::numeric_limits<std::int64_t>::max())) {
        throw std::out_of_range("bitrate is too large: " + text);
    }
    return static_cast<std::int64_t>(std::llround(result));
}

int parse_positive_int(const std::string& text, const char* name) {
    std::size_t used = 0;
    const int value = std::stoi(text, &used);
    if (used != text.size() || value <= 0) {
        throw std::invalid_argument(std::string(name) + " must be a positive integer");
    }
    return value;
}

float parse_probability(const std::string& text, const char* name) {
    std::size_t used = 0;
    const float value = std::stof(text, &used);
    if (used != text.size() || value <= 0.0F || value > 1.0F) {
        throw std::invalid_argument(std::string(name) + " must be in (0, 1]");
    }
    return value;
}

float parse_roi_qoffset(const std::string& text) {
    std::size_t used = 0;
    const float value = std::stof(text, &used);
    if (used != text.size() || value < -1.0F || value >= 0.0F) {
        throw std::invalid_argument("ROI qoffset must be in [-1, 0)");
    }
    return value;
}

float parse_roi_padding(const std::string& text) {
    std::size_t used = 0;
    const float value = std::stof(text, &used);
    if (used != text.size() || value < 0.0F || value > 1.0F) {
        throw std::invalid_argument("ROI padding must be in [0, 1]");
    }
    return value;
}

void parse_detector_size(const std::string& text, int& width, int& height) {
    const std::size_t separator = text.find_first_of("xX");
    if (separator == std::string::npos) {
        throw std::invalid_argument("detector size must look like 320x320");
    }
    width = parse_positive_int(text.substr(0, separator), "detector width");
    height = parse_positive_int(text.substr(separator + 1), "detector height");
}

PipelineStage parse_stage(const std::string& text) {
    const std::string value = lower_copy(text);
    if (value == "fixed") {
        return PipelineStage::Fixed;
    }
    if (value == "detect") {
        return PipelineStage::Detect;
    }
    if (value == "dynamic") {
        return PipelineStage::Dynamic;
    }
    if (value == "roi") {
        return PipelineStage::Roi;
    }
    if (value == "hybrid") {
        return PipelineStage::Hybrid;
    }
    throw std::invalid_argument(
        "stage must be fixed, detect, dynamic, roi, or hybrid");
}

std::string require_value(int& index, int argc, char** argv, const char* option) {
    if (index + 1 >= argc) {
        throw std::invalid_argument(std::string("missing value for ") + option);
    }
    return argv[++index];
}

void validate_options(const PipelineOptions& options) {
    if (options.input_path.empty()) {
        throw std::invalid_argument("--input is required");
    }
    if (options.output_path.empty()) {
        throw std::invalid_argument("--output is required");
    }
    if (options.stage != PipelineStage::Fixed &&
        !is_supported_detector(options.detector_name)) {
        throw std::invalid_argument(
            "unsupported detector adapter: " + options.detector_name);
    }
    if (options.stage != PipelineStage::Fixed &&
        detector_requires_model(options.detector_name) &&
        options.model_path.empty()) {
        throw std::invalid_argument(
            "--model is required for detect/dynamic/roi/hybrid stage");
    }
    if ((options.stage == PipelineStage::Dynamic ||
         options.stage == PipelineStage::Hybrid) &&
        options.low_bitrate_bps >= options.high_bitrate_bps) {
        throw std::invalid_argument("--low-bitrate must be less than --high-bitrate");
    }
    if (options.enter_hits > options.enter_window) {
        throw std::invalid_argument("--enter-hits cannot exceed --enter-window");
    }
}

} // namespace

PipelineOptions parse_command_line(int argc, char** argv) {
    PipelineOptions options;

    for (int index = 1; index < argc; ++index) {
        const std::string argument = argv[index];
        if (argument == "--help" || argument == "-h") {
            print_usage(std::cout, argv[0]);
            std::exit(0);
        } else if (argument == "--input" || argument == "-i") {
            options.input_path = require_value(index, argc, argv, argument.c_str());
        } else if (argument == "--output" || argument == "-o") {
            options.output_path = require_value(index, argc, argv, argument.c_str());
        } else if (argument == "--model") {
            options.model_path = require_value(index, argc, argv, argument.c_str());
        } else if (argument == "--detector") {
            options.detector_name =
                lower_copy(require_value(index, argc, argv, argument.c_str()));
        } else if (argument == "--metrics") {
            options.metrics_path = require_value(index, argc, argv, argument.c_str());
        } else if (argument == "--stage") {
            options.stage = parse_stage(require_value(index, argc, argv, argument.c_str()));
        } else if (argument == "--fixed-bitrate") {
            options.fixed_bitrate_bps =
                parse_bitrate(require_value(index, argc, argv, argument.c_str()));
        } else if (argument == "--high-bitrate") {
            options.high_bitrate_bps =
                parse_bitrate(require_value(index, argc, argv, argument.c_str()));
        } else if (argument == "--low-bitrate") {
            options.low_bitrate_bps =
                parse_bitrate(require_value(index, argc, argv, argument.c_str()));
        } else if (argument == "--detector-size") {
            parse_detector_size(
                require_value(index, argc, argv, argument.c_str()),
                options.detector_width,
                options.detector_height);
        } else if (argument == "--score-threshold") {
            options.score_threshold = parse_probability(
                require_value(index, argc, argv, argument.c_str()),
                "score threshold");
        } else if (argument == "--nms-threshold") {
            options.nms_threshold = parse_probability(
                require_value(index, argc, argv, argument.c_str()),
                "NMS threshold");
        } else if (argument == "--top-k") {
            options.top_k = parse_positive_int(
                require_value(index, argc, argv, argument.c_str()), "top-k");
        } else if (argument == "--enter-hits") {
            options.enter_hits = parse_positive_int(
                require_value(index, argc, argv, argument.c_str()), "enter-hits");
        } else if (argument == "--enter-window") {
            options.enter_window = parse_positive_int(
                require_value(index, argc, argv, argument.c_str()), "enter-window");
        } else if (argument == "--exit-misses") {
            options.exit_misses = parse_positive_int(
                require_value(index, argc, argv, argument.c_str()), "exit-misses");
        } else if (argument == "--box-thickness") {
            options.box_thickness = parse_positive_int(
                require_value(index, argc, argv, argument.c_str()), "box-thickness");
        } else if (argument == "--gop") {
            options.gop_size = parse_positive_int(
                require_value(index, argc, argv, argument.c_str()), "gop");
        } else if (argument == "--roi-qoffset") {
            options.roi_qoffset = parse_roi_qoffset(
                require_value(index, argc, argv, argument.c_str()));
        } else if (argument == "--roi-padding") {
            options.roi_padding = parse_roi_padding(
                require_value(index, argc, argv, argument.c_str()));
        } else if (argument == "--roi-alignment") {
            options.roi_alignment = parse_positive_int(
                require_value(index, argc, argv, argument.c_str()),
                "roi-alignment");
        } else if (argument == "--encoder") {
            options.encoder_name = require_value(index, argc, argv, argument.c_str());
        } else if (argument == "--preset") {
            options.preset = require_value(index, argc, argv, argument.c_str());
        } else if (argument == "--no-audio") {
            options.copy_audio = false;
        } else if (argument == "--no-keyframe-on-switch") {
            options.force_keyframe_on_switch = false;
        } else {
            throw std::invalid_argument("unknown option: " + argument);
        }
    }

    validate_options(options);
    return options;
}

void print_usage(std::ostream& output, const char* program_name) {
    output
        << "Smart video transcoder\n\n"
        << "Usage:\n"
        << "  " << program_name
        << " --stage <fixed|detect|dynamic|roi|hybrid>"
        << " --input in.mp4 --output out.mp4"
        << " [options]\n\n"
        << "Stages:\n"
        << "  fixed    FFmpeg decode -> fixed-bitrate encode; model not required\n"
        << "  detect   fixed 3 Mbps + AI detection + YUV boxes\n"
        << "  dynamic  dual-encoder baseline; target present=3 Mbps, absent=1.5 Mbps\n"
        << "  roi      single encoder + AI-driven ROI-QP + YUV boxes\n\n"
        << "  hybrid   dynamic 1.5/3 Mbps + ROI-QP; final integrated mode\n\n"
        << "Main options:\n"
        << "  --model <path>                ONNX/XML; not used by traditional_plate\n"
        << "  --detector <name>             centerface, yunet, haar, lpd_yunet,\n"
        << "                                traditional_plate\n"
        << "  --fixed-bitrate <3M>          Fixed stage target bitrate\n"
        << "  --high-bitrate <3M>           Dynamic high target bitrate\n"
        << "  --low-bitrate <1.5M>          Dynamic low target bitrate\n"
        << "  --score-threshold <0.35>      Detector confidence threshold\n"
        << "  --detector-size <640x480>     Inference input size\n"
        << "  --enter-hits <2>              Hits needed to enter high state\n"
        << "  --enter-window <3>            Rolling detection window\n"
        << "  --exit-misses <15>            Misses needed to return low\n"
        << "  --metrics <frame_metrics.csv> Per-frame decision log\n"
        << "  --encoder <libx264>           FFmpeg encoder name\n"
        << "  --preset <veryfast>           Encoder preset\n"
        << "  --gop <frames>                GOP size; default is about one second\n"
        << "  --roi-qoffset <-0.10>         ROI quality offset in [-1, 0)\n"
        << "  --roi-padding <0.15>          Expand each target box by this ratio\n"
        << "  --roi-alignment <16>          ROI block alignment in pixels\n"
        << "  --no-audio                    Do not remux input audio\n";
}

} // namespace smartcoder
