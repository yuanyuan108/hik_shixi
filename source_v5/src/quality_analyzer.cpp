#include "smartcoder/roi_qp.hpp"

#include <opencv2/imgproc.hpp>
#include <opencv2/videoio.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

struct Options {
    std::string reference_path;
    std::string candidate_path;
    std::string metrics_path;
    std::string output_path;
    std::string per_frame_path;
    float roi_padding{0.15F};
    int roi_alignment{16};
};

struct PixelStats {
    std::uint64_t count{};
    long double squared_error{};
    long double sum_reference{};
    long double sum_candidate{};
    long double sum_reference_squared{};
    long double sum_candidate_squared{};
    long double sum_product{};

    void add(std::uint8_t reference, std::uint8_t candidate) {
        const long double first = reference;
        const long double second = candidate;
        const long double difference = first - second;
        ++count;
        squared_error += difference * difference;
        sum_reference += first;
        sum_candidate += second;
        sum_reference_squared += first * first;
        sum_candidate_squared += second * second;
        sum_product += first * second;
    }

    void merge(const PixelStats& other) {
        count += other.count;
        squared_error += other.squared_error;
        sum_reference += other.sum_reference;
        sum_candidate += other.sum_candidate;
        sum_reference_squared += other.sum_reference_squared;
        sum_candidate_squared += other.sum_candidate_squared;
        sum_product += other.sum_product;
    }

    double psnr() const {
        if (count == 0) {
            return std::numeric_limits<double>::quiet_NaN();
        }
        const long double mse =
            squared_error / static_cast<long double>(count);
        if (mse <= 0.0L) {
            return 100.0;
        }
        return static_cast<double>(
            10.0L * std::log10((255.0L * 255.0L) / mse));
    }

    double ssim() const {
        if (count < 2) {
            return std::numeric_limits<double>::quiet_NaN();
        }
        const long double divisor = static_cast<long double>(count);
        const long double mean_reference = sum_reference / divisor;
        const long double mean_candidate = sum_candidate / divisor;
        const long double variance_reference =
            std::max(
                0.0L,
                sum_reference_squared / divisor -
                    mean_reference * mean_reference);
        const long double variance_candidate =
            std::max(
                0.0L,
                sum_candidate_squared / divisor -
                    mean_candidate * mean_candidate);
        const long double covariance =
            sum_product / divisor -
            mean_reference * mean_candidate;
        constexpr long double c1 = 6.5025L;
        constexpr long double c2 = 58.5225L;
        const long double numerator =
            (2.0L * mean_reference * mean_candidate + c1) *
            (2.0L * covariance + c2);
        const long double denominator =
            (mean_reference * mean_reference +
             mean_candidate * mean_candidate + c1) *
            (variance_reference + variance_candidate + c2);
        if (denominator <= 0.0L) {
            return 1.0;
        }
        return static_cast<double>(numerator / denominator);
    }
};

struct FrameResult {
    std::size_t frame_index{};
    int roi_count{};
    std::uint64_t roi_pixels{};
    double full_psnr{};
    double full_ssim{};
    double roi_psnr{};
    double roi_ssim{};
    double background_psnr{};
    double background_ssim{};
};

std::vector<std::string> split_csv(const std::string& line) {
    std::vector<std::string> fields;
    std::string current;
    bool quoted = false;
    for (std::size_t index = 0; index < line.size(); ++index) {
        const char character = line[index];
        if (character == '"') {
            if (quoted && index + 1 < line.size() &&
                line[index + 1] == '"') {
                current.push_back('"');
                ++index;
            } else {
                quoted = !quoted;
            }
        } else if (character == ',' && !quoted) {
            fields.push_back(current);
            current.clear();
        } else {
            current.push_back(character);
        }
    }
    fields.push_back(current);
    return fields;
}

std::vector<std::string> split(const std::string& text, char separator) {
    std::vector<std::string> values;
    std::size_t begin = 0;
    while (begin <= text.size()) {
        const std::size_t end = text.find(separator, begin);
        values.push_back(
            text.substr(
                begin,
                end == std::string::npos
                    ? std::string::npos
                    : end - begin));
        if (end == std::string::npos) {
            break;
        }
        begin = end + 1;
    }
    return values;
}

std::vector<smartcoder::Detection> parse_boxes(const std::string& value) {
    std::vector<smartcoder::Detection> detections;
    if (value.empty()) {
        return detections;
    }
    for (const std::string& encoded_box : split(value, '|')) {
        const std::vector<std::string> parts = split(encoded_box, ':');
        if (parts.size() < 4) {
            throw std::runtime_error(
                "invalid boxes_xywh value: " + encoded_box);
        }
        detections.push_back(smartcoder::Detection{
            smartcoder::Rect{
                std::stoi(parts[0]),
                std::stoi(parts[1]),
                std::stoi(parts[2]),
                std::stoi(parts[3])
            },
            1.0F
        });
    }
    return detections;
}

std::unordered_map<std::size_t, std::vector<smartcoder::Detection>>
load_detections(const std::string& path) {
    std::ifstream input(path);
    if (!input) {
        throw std::runtime_error("cannot open metrics CSV: " + path);
    }
    std::string line;
    if (!std::getline(input, line)) {
        throw std::runtime_error("metrics CSV is empty: " + path);
    }
    const std::vector<std::string> header = split_csv(line);
    const auto frame_iterator =
        std::find(header.begin(), header.end(), "frame_index");
    const auto boxes_iterator =
        std::find(header.begin(), header.end(), "boxes_xywh");
    if (frame_iterator == header.end() || boxes_iterator == header.end()) {
        throw std::runtime_error(
            "metrics CSV must contain frame_index and boxes_xywh");
    }
    const std::size_t frame_column =
        static_cast<std::size_t>(frame_iterator - header.begin());
    const std::size_t boxes_column =
        static_cast<std::size_t>(boxes_iterator - header.begin());

    std::unordered_map<std::size_t, std::vector<smartcoder::Detection>>
        detections;
    while (std::getline(input, line)) {
        if (line.empty()) {
            continue;
        }
        const std::vector<std::string> fields = split_csv(line);
        if (fields.size() <= std::max(frame_column, boxes_column)) {
            throw std::runtime_error("malformed metrics CSV row");
        }
        detections[static_cast<std::size_t>(
            std::stoull(fields[frame_column]))] =
            parse_boxes(fields[boxes_column]);
    }
    return detections;
}

std::string require_value(
    int& index,
    int argc,
    char** argv,
    const std::string& option) {
    if (index + 1 >= argc) {
        throw std::invalid_argument("missing value for " + option);
    }
    return argv[++index];
}

Options parse_options(int argc, char** argv) {
    Options options;
    for (int index = 1; index < argc; ++index) {
        const std::string argument = argv[index];
        if (argument == "--reference") {
            options.reference_path =
                require_value(index, argc, argv, argument);
        } else if (argument == "--candidate") {
            options.candidate_path =
                require_value(index, argc, argv, argument);
        } else if (argument == "--metrics") {
            options.metrics_path =
                require_value(index, argc, argv, argument);
        } else if (argument == "--output") {
            options.output_path =
                require_value(index, argc, argv, argument);
        } else if (argument == "--per-frame") {
            options.per_frame_path =
                require_value(index, argc, argv, argument);
        } else if (argument == "--roi-padding") {
            options.roi_padding = std::stof(
                require_value(index, argc, argv, argument));
        } else if (argument == "--roi-alignment") {
            options.roi_alignment = std::stoi(
                require_value(index, argc, argv, argument));
        } else if (argument == "--help" || argument == "-h") {
            std::cout
                << "Usage: smart_quality_analyzer"
                << " --reference ref.mp4 --candidate candidate.mp4"
                << " --metrics frame_metrics.csv --output summary.csv"
                << " [--per-frame frames.csv]"
                << " [--roi-padding 0.15] [--roi-alignment 16]\n";
            std::exit(0);
        } else {
            throw std::invalid_argument("unknown option: " + argument);
        }
    }
    if (options.reference_path.empty() ||
        options.candidate_path.empty() ||
        options.metrics_path.empty() ||
        options.output_path.empty()) {
        throw std::invalid_argument(
            "--reference, --candidate, --metrics and --output are required");
    }
    if (options.roi_padding < 0.0F || options.roi_padding > 1.0F) {
        throw std::invalid_argument("--roi-padding must be in [0, 1]");
    }
    if (options.roi_alignment <= 0) {
        throw std::invalid_argument("--roi-alignment must be positive");
    }
    return options;
}

std::string csv_escape(const std::string& value) {
    std::string escaped{"\""};
    for (const char character : value) {
        if (character == '"') {
            escaped += "\"\"";
        } else {
            escaped.push_back(character);
        }
    }
    escaped.push_back('"');
    return escaped;
}

double percentile(std::vector<double> values, double quantile) {
    values.erase(
        std::remove_if(
            values.begin(),
            values.end(),
            [](double value) { return !std::isfinite(value); }),
        values.end());
    if (values.empty()) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    std::sort(values.begin(), values.end());
    const double position =
        quantile * static_cast<double>(values.size() - 1);
    const std::size_t lower =
        static_cast<std::size_t>(std::floor(position));
    const std::size_t upper =
        static_cast<std::size_t>(std::ceil(position));
    if (lower == upper) {
        return values[lower];
    }
    const double fraction = position - static_cast<double>(lower);
    return values[lower] * (1.0 - fraction) +
           values[upper] * fraction;
}

void write_optional(std::ostream& output, double value) {
    if (std::isfinite(value)) {
        output << std::fixed << std::setprecision(6) << value;
    }
}

} // namespace

int main(int argc, char** argv) {
    try {
        const Options options = parse_options(argc, argv);
        const auto detections = load_detections(options.metrics_path);

        cv::VideoCapture reference(options.reference_path);
        cv::VideoCapture candidate(options.candidate_path);
        if (!reference.isOpened()) {
            throw std::runtime_error(
                "cannot open reference video: " + options.reference_path);
        }
        if (!candidate.isOpened()) {
            throw std::runtime_error(
                "cannot open candidate video: " + options.candidate_path);
        }

        PixelStats total_full;
        PixelStats total_roi;
        PixelStats total_background;
        std::vector<FrameResult> frame_results;
        std::vector<double> roi_frame_psnr;
        std::size_t frame_index = 0;
        int width = 0;
        int height = 0;

        while (true) {
            cv::Mat reference_bgr;
            cv::Mat candidate_bgr;
            const bool have_reference = reference.read(reference_bgr);
            const bool have_candidate = candidate.read(candidate_bgr);
            if (have_reference != have_candidate) {
                throw std::runtime_error(
                    "reference and candidate frame counts differ");
            }
            if (!have_reference) {
                break;
            }
            if (reference_bgr.size() != candidate_bgr.size()) {
                throw std::runtime_error(
                    "reference and candidate resolutions differ");
            }
            if (reference_bgr.type() != CV_8UC3 ||
                candidate_bgr.type() != CV_8UC3) {
                throw std::runtime_error(
                    "expected 8-bit three-channel decoded frames");
            }
            width = reference_bgr.cols;
            height = reference_bgr.rows;

            cv::Mat reference_ycrcb;
            cv::Mat candidate_ycrcb;
            cv::cvtColor(
                reference_bgr,
                reference_ycrcb,
                cv::COLOR_BGR2YCrCb);
            cv::cvtColor(
                candidate_bgr,
                candidate_ycrcb,
                cv::COLOR_BGR2YCrCb);

            cv::Mat roi_mask(height, width, CV_8UC1, cv::Scalar(0));
            std::vector<smartcoder::RoiRegion> regions;
            const auto detection_iterator = detections.find(frame_index);
            if (detection_iterator != detections.end()) {
                regions = smartcoder::build_roi_regions(
                    detection_iterator->second,
                    width,
                    height,
                    options.roi_padding,
                    -0.10F,
                    options.roi_alignment);
                for (const smartcoder::RoiRegion& region : regions) {
                    cv::rectangle(
                        roi_mask,
                        cv::Rect(
                            region.box.x,
                            region.box.y,
                            region.box.width,
                            region.box.height),
                        cv::Scalar(255),
                        cv::FILLED);
                }
            }

            PixelStats frame_full;
            PixelStats frame_roi;
            PixelStats frame_background;
            for (int row = 0; row < height; ++row) {
                const auto* reference_row =
                    reference_ycrcb.ptr<cv::Vec3b>(row);
                const auto* candidate_row =
                    candidate_ycrcb.ptr<cv::Vec3b>(row);
                const auto* mask_row = roi_mask.ptr<std::uint8_t>(row);
                for (int column = 0; column < width; ++column) {
                    const std::uint8_t reference_luma =
                        reference_row[column][0];
                    const std::uint8_t candidate_luma =
                        candidate_row[column][0];
                    frame_full.add(reference_luma, candidate_luma);
                    if (mask_row[column] != 0) {
                        frame_roi.add(reference_luma, candidate_luma);
                    } else {
                        frame_background.add(
                            reference_luma,
                            candidate_luma);
                    }
                }
            }
            total_full.merge(frame_full);
            total_roi.merge(frame_roi);
            total_background.merge(frame_background);
            if (frame_roi.count > 0) {
                roi_frame_psnr.push_back(frame_roi.psnr());
            }
            frame_results.push_back(FrameResult{
                frame_index,
                static_cast<int>(regions.size()),
                frame_roi.count,
                frame_full.psnr(),
                frame_full.ssim(),
                frame_roi.psnr(),
                frame_roi.ssim(),
                frame_background.psnr(),
                frame_background.ssim()
            });
            ++frame_index;
        }

        if (frame_results.empty()) {
            throw std::runtime_error("videos contain no decoded frames");
        }

        const std::uintmax_t candidate_bytes =
            std::filesystem::file_size(options.candidate_path);
        const double fps =
            candidate.get(cv::CAP_PROP_FPS);
        const double duration_seconds =
            fps > 0.0
                ? static_cast<double>(frame_results.size()) / fps
                : 0.0;
        const double average_bitrate =
            duration_seconds > 0.0
                ? static_cast<double>(candidate_bytes) * 8.0 /
                      duration_seconds
                : 0.0;

        std::ofstream summary(options.output_path);
        if (!summary) {
            throw std::runtime_error(
                "cannot create summary CSV: " + options.output_path);
        }
        summary
            << "candidate,bytes,duration_seconds,average_bitrate_bps,"
            << "width,height,frames,roi_frames,roi_pixels,"
            << "full_psnr_y_db,full_global_ssim_y_proxy,"
            << "roi_psnr_y_db,roi_global_ssim_y_proxy,"
            << "roi_psnr_frame_p05_db,roi_psnr_frame_p50_db,"
            << "roi_psnr_frame_p95_db,"
            << "background_psnr_y_db,background_global_ssim_y_proxy\n";
        const std::size_t roi_frames =
            static_cast<std::size_t>(std::count_if(
                frame_results.begin(),
                frame_results.end(),
                [](const FrameResult& result) {
                    return result.roi_pixels > 0;
                }));
        summary
            << csv_escape(options.candidate_path) << ','
            << candidate_bytes << ','
            << std::fixed << std::setprecision(6)
            << duration_seconds << ','
            << std::llround(average_bitrate) << ','
            << width << ',' << height << ','
            << frame_results.size() << ','
            << roi_frames << ','
            << total_roi.count << ',';
        write_optional(summary, total_full.psnr());
        summary << ',';
        write_optional(summary, total_full.ssim());
        summary << ',';
        write_optional(summary, total_roi.psnr());
        summary << ',';
        write_optional(summary, total_roi.ssim());
        summary << ',';
        write_optional(summary, percentile(roi_frame_psnr, 0.05));
        summary << ',';
        write_optional(summary, percentile(roi_frame_psnr, 0.50));
        summary << ',';
        write_optional(summary, percentile(roi_frame_psnr, 0.95));
        summary << ',';
        write_optional(summary, total_background.psnr());
        summary << ',';
        write_optional(summary, total_background.ssim());
        summary << '\n';

        if (!options.per_frame_path.empty()) {
            std::ofstream per_frame(options.per_frame_path);
            if (!per_frame) {
                throw std::runtime_error(
                    "cannot create per-frame CSV: " +
                    options.per_frame_path);
            }
            per_frame
                << "frame_index,roi_count,roi_pixels,"
                << "full_psnr_y_db,full_global_ssim_y_proxy,"
                << "roi_psnr_y_db,roi_global_ssim_y_proxy,"
                << "background_psnr_y_db,"
                << "background_global_ssim_y_proxy\n";
            for (const FrameResult& result : frame_results) {
                per_frame
                    << result.frame_index << ','
                    << result.roi_count << ','
                    << result.roi_pixels << ',';
                write_optional(per_frame, result.full_psnr);
                per_frame << ',';
                write_optional(per_frame, result.full_ssim);
                per_frame << ',';
                write_optional(per_frame, result.roi_psnr);
                per_frame << ',';
                write_optional(per_frame, result.roi_ssim);
                per_frame << ',';
                write_optional(per_frame, result.background_psnr);
                per_frame << ',';
                write_optional(per_frame, result.background_ssim);
                per_frame << '\n';
            }
        }

        std::cout
            << "Quality analysis complete\n"
            << "  Frames: " << frame_results.size() << '\n'
            << "  ROI frames: " << roi_frames << '\n'
            << "  Full Y-PSNR: " << total_full.psnr() << " dB\n"
            << "  Moving ROI Y-PSNR: " << total_roi.psnr() << " dB\n"
            << "  Background Y-PSNR: " << total_background.psnr()
            << " dB\n"
            << "  Summary: " << options.output_path << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Quality analyzer failed: " << error.what() << '\n';
        return 1;
    }
}
