#include "smartcoder/detector_factory.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <numeric>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using smartcoder::Detection;
using smartcoder::Rect;
using Clock = std::chrono::steady_clock;

struct Options {
    std::filesystem::path manifest;
    std::filesystem::path dataset_root;
    std::filesystem::path output_prefix;
    std::string detector;
    std::string model;
    int detector_width{640};
    int detector_height{480};
    int evaluation_width{};
    int evaluation_height{};
    float score_threshold{0.35F};
    float nms_threshold{0.3F};
    float iou_threshold{0.5F};
    int top_k{5000};
};

struct ImageItem {
    std::string relative_path;
    std::string scene;
    std::string object_type;
    std::vector<Rect> ground_truth;
};

struct Counts {
    std::int64_t images{};
    std::int64_t ground_truth{};
    std::int64_t predictions{};
    std::int64_t true_positives{};
    std::int64_t false_positives{};
    std::int64_t false_negatives{};
    std::int64_t presence_true_positives{};
    std::int64_t presence_false_positives{};
    std::int64_t presence_false_negatives{};
    std::int64_t small_ground_truth{};
    std::int64_t small_true_positives{};
    std::int64_t medium_ground_truth{};
    std::int64_t medium_true_positives{};
    std::int64_t large_ground_truth{};
    std::int64_t large_true_positives{};
    std::vector<double> latencies_ms;
};

struct MatchResult {
    int true_positives{};
    int false_positives{};
    std::vector<bool> matched_ground_truth;
};

std::vector<std::string> split(const std::string& value, char separator) {
    std::vector<std::string> fields;
    std::size_t begin = 0;
    while (true) {
        const std::size_t end = value.find(separator, begin);
        fields.push_back(value.substr(begin, end - begin));
        if (end == std::string::npos) {
            break;
        }
        begin = end + 1;
    }
    return fields;
}

void parse_size(const std::string& value, int& width, int& height) {
    const std::size_t separator = value.find_first_of("xX");
    if (separator == std::string::npos) {
        throw std::invalid_argument("size must look like 1280x720");
    }
    width = std::stoi(value.substr(0, separator));
    height = std::stoi(value.substr(separator + 1));
    if (width <= 0 || height <= 0) {
        throw std::invalid_argument("size must be positive");
    }
}

std::string require_value(int& index, int argc, char** argv) {
    if (index + 1 >= argc) {
        throw std::invalid_argument("missing option value");
    }
    return argv[++index];
}

Options parse_options(int argc, char** argv) {
    Options options;
    for (int index = 1; index < argc; ++index) {
        const std::string argument = argv[index];
        if (argument == "--manifest") {
            options.manifest = require_value(index, argc, argv);
        } else if (argument == "--dataset-root") {
            options.dataset_root = require_value(index, argc, argv);
        } else if (argument == "--output-prefix") {
            options.output_prefix = require_value(index, argc, argv);
        } else if (argument == "--detector") {
            options.detector = require_value(index, argc, argv);
        } else if (argument == "--model") {
            options.model = require_value(index, argc, argv);
        } else if (argument == "--detector-size") {
            parse_size(
                require_value(index, argc, argv),
                options.detector_width,
                options.detector_height);
        } else if (argument == "--evaluation-size") {
            parse_size(
                require_value(index, argc, argv),
                options.evaluation_width,
                options.evaluation_height);
        } else if (argument == "--score-threshold") {
            options.score_threshold = std::stof(require_value(index, argc, argv));
        } else if (argument == "--nms-threshold") {
            options.nms_threshold = std::stof(require_value(index, argc, argv));
        } else if (argument == "--iou-threshold") {
            options.iou_threshold = std::stof(require_value(index, argc, argv));
        } else if (argument == "--top-k") {
            options.top_k = std::stoi(require_value(index, argc, argv));
        } else if (argument == "--help" || argument == "-h") {
            std::cout
                << "smart_detector_benchmark --manifest labels.csv "
                << "--dataset-root data --detector centerface "
                << "--model centerface.onnx --output-prefix results/run "
                << "[--detector-size 640x480] [--evaluation-size 1920x1080] "
                << "[--score-threshold 0.35] [--iou-threshold 0.5]\n";
            std::exit(0);
        } else {
            throw std::invalid_argument("unknown option: " + argument);
        }
    }
    if (options.manifest.empty() || options.dataset_root.empty() ||
        options.output_prefix.empty() || options.detector.empty()) {
        throw std::invalid_argument(
            "--manifest, --dataset-root, --output-prefix and --detector are required");
    }
    if (!smartcoder::is_supported_detector(options.detector)) {
        throw std::invalid_argument("unsupported detector: " + options.detector);
    }
    if (smartcoder::detector_requires_model(options.detector) &&
        options.model.empty()) {
        throw std::invalid_argument("--model is required for this detector");
    }
    return options;
}

std::vector<ImageItem> load_manifest(const std::filesystem::path& path) {
    std::ifstream input(path);
    if (!input) {
        throw std::runtime_error("cannot open manifest: " + path.string());
    }
    std::vector<ImageItem> items;
    std::map<std::string, std::size_t> index_by_path;
    std::string line;
    bool first_line = true;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            continue;
        }
        const std::vector<std::string> fields = split(line, ',');
        if (first_line && !fields.empty() && fields[0] == "image_path") {
            first_line = false;
            continue;
        }
        first_line = false;
        if (fields.size() < 7) {
            throw std::runtime_error(
                "manifest row must have 7 columns: " + line);
        }
        auto found = index_by_path.find(fields[0]);
        if (found == index_by_path.end()) {
            found = index_by_path.emplace(fields[0], items.size()).first;
            items.push_back(ImageItem{fields[0], fields[1], fields[2], {}});
        }
        const int width = std::stoi(fields[5]);
        const int height = std::stoi(fields[6]);
        if (width > 0 && height > 0) {
            items[found->second].ground_truth.push_back(Rect{
                std::stoi(fields[3]),
                std::stoi(fields[4]),
                width,
                height
            });
        }
    }
    if (items.empty()) {
        throw std::runtime_error("manifest contains no images");
    }
    return items;
}

double intersection_over_union(const Rect& first, const Rect& second) {
    const int left = std::max(first.x, second.x);
    const int top = std::max(first.y, second.y);
    const int right = std::min(
        first.x + first.width,
        second.x + second.width);
    const int bottom = std::min(
        first.y + first.height,
        second.y + second.height);
    const double intersection = static_cast<double>(
        std::max(0, right - left) * std::max(0, bottom - top));
    const double union_area = static_cast<double>(
        first.width * first.height + second.width * second.height) - intersection;
    return union_area > 0.0 ? intersection / union_area : 0.0;
}

MatchResult match_detections(
    const std::vector<Rect>& ground_truth,
    const std::vector<Detection>& predictions,
    double threshold) {
    struct Pair {
        double iou{};
        std::size_t ground_truth_index{};
        std::size_t prediction_index{};
    };
    std::vector<Pair> pairs;
    for (std::size_t gt = 0; gt < ground_truth.size(); ++gt) {
        for (std::size_t prediction = 0; prediction < predictions.size(); ++prediction) {
            const double iou = intersection_over_union(
                ground_truth[gt],
                predictions[prediction].box);
            if (iou >= threshold) {
                pairs.push_back(Pair{iou, gt, prediction});
            }
        }
    }
    std::sort(pairs.begin(), pairs.end(), [](const Pair& first, const Pair& second) {
        return first.iou > second.iou;
    });
    std::vector<bool> used_ground_truth(ground_truth.size());
    std::vector<bool> used_predictions(predictions.size());
    int true_positives = 0;
    for (const Pair& pair : pairs) {
        if (!used_ground_truth[pair.ground_truth_index] &&
            !used_predictions[pair.prediction_index]) {
            used_ground_truth[pair.ground_truth_index] = true;
            used_predictions[pair.prediction_index] = true;
            ++true_positives;
        }
    }
    return MatchResult{
        true_positives,
        static_cast<int>(predictions.size()) - true_positives,
        std::move(used_ground_truth)
    };
}

double percentile(std::vector<double> values, double quantile) {
    if (values.empty()) {
        return 0.0;
    }
    std::sort(values.begin(), values.end());
    const double position = quantile * static_cast<double>(values.size() - 1);
    const std::size_t lower = static_cast<std::size_t>(std::floor(position));
    const std::size_t upper = static_cast<std::size_t>(std::ceil(position));
    const double fraction = position - static_cast<double>(lower);
    return values[lower] * (1.0 - fraction) + values[upper] * fraction;
}

double safe_ratio(std::int64_t numerator, std::int64_t denominator) {
    return denominator > 0
        ? static_cast<double>(numerator) / static_cast<double>(denominator)
        : 0.0;
}

void add_counts(Counts& destination, const Counts& source) {
    destination.images += source.images;
    destination.ground_truth += source.ground_truth;
    destination.predictions += source.predictions;
    destination.true_positives += source.true_positives;
    destination.false_positives += source.false_positives;
    destination.false_negatives += source.false_negatives;
    destination.presence_true_positives += source.presence_true_positives;
    destination.presence_false_positives += source.presence_false_positives;
    destination.presence_false_negatives += source.presence_false_negatives;
    destination.small_ground_truth += source.small_ground_truth;
    destination.small_true_positives += source.small_true_positives;
    destination.medium_ground_truth += source.medium_ground_truth;
    destination.medium_true_positives += source.medium_true_positives;
    destination.large_ground_truth += source.large_ground_truth;
    destination.large_true_positives += source.large_true_positives;
    destination.latencies_ms.insert(
        destination.latencies_ms.end(),
        source.latencies_ms.begin(),
        source.latencies_ms.end());
}

void write_summary_row(
    std::ostream& output,
    const Options& options,
    const std::string& scene,
    const Counts& counts) {
    const double precision = safe_ratio(
        counts.true_positives,
        counts.true_positives + counts.false_positives);
    const double recall = safe_ratio(
        counts.true_positives,
        counts.true_positives + counts.false_negatives);
    const double f1 = precision + recall > 0.0
        ? 2.0 * precision * recall / (precision + recall)
        : 0.0;
    const double average_ms = counts.latencies_ms.empty()
        ? 0.0
        : std::accumulate(
              counts.latencies_ms.begin(),
              counts.latencies_ms.end(),
              0.0) / counts.latencies_ms.size();
    const double presence_precision = safe_ratio(
        counts.presence_true_positives,
        counts.presence_true_positives + counts.presence_false_positives);
    const double presence_recall = safe_ratio(
        counts.presence_true_positives,
        counts.presence_true_positives + counts.presence_false_negatives);
    output
        << options.detector << ','
        << options.detector_width << 'x' << options.detector_height << ','
        << options.evaluation_width << 'x' << options.evaluation_height << ','
        << scene << ','
        << counts.images << ','
        << counts.ground_truth << ','
        << counts.predictions << ','
        << counts.true_positives << ','
        << counts.false_positives << ','
        << counts.false_negatives << ','
        << std::fixed << std::setprecision(6)
        << precision << ',' << recall << ',' << f1 << ','
        << presence_precision << ',' << presence_recall << ','
        << safe_ratio(
               counts.small_true_positives,
               counts.small_ground_truth) << ','
        << safe_ratio(
               counts.medium_true_positives,
               counts.medium_ground_truth) << ','
        << safe_ratio(
               counts.large_true_positives,
               counts.large_ground_truth) << ','
        << std::setprecision(3)
        << average_ms << ','
        << percentile(counts.latencies_ms, 0.5) << ','
        << percentile(counts.latencies_ms, 0.95) << ','
        << (average_ms > 0.0 ? 1000.0 / average_ms : 0.0) << '\n';
}

int run(const Options& options) {
    const std::vector<ImageItem> items = load_manifest(options.manifest);
    const auto detector = smartcoder::create_detector(
        options.detector,
        options.model,
        options.detector_width,
        options.detector_height,
        options.score_threshold,
        options.nms_threshold,
        options.top_k);

    std::filesystem::create_directories(options.output_prefix.parent_path());
    std::ofstream per_image(options.output_prefix.string() + ".images.csv");
    std::ofstream predictions_file(
        options.output_prefix.string() + ".predictions.csv");
    if (!per_image || !predictions_file) {
        throw std::runtime_error("cannot create benchmark output files");
    }
    per_image
        << "image_path,scene,object_type,width,height,ground_truth,predictions,"
        << "tp,fp,fn,presence_correct,latency_ms\n";
    predictions_file
        << "image_path,scene,x,y,width,height,score\n";

    std::map<std::string, Counts> by_scene;
    for (const ImageItem& item : items) {
        cv::Mat image = cv::imread(
            (options.dataset_root / item.relative_path).string(),
            cv::IMREAD_COLOR);
        if (image.empty()) {
            throw std::runtime_error("cannot read image: " + item.relative_path);
        }
        std::vector<Rect> scaled_ground_truth = item.ground_truth;
        if (options.evaluation_width > 0 && options.evaluation_height > 0) {
            const float scale_x = static_cast<float>(options.evaluation_width) /
                static_cast<float>(image.cols);
            const float scale_y = static_cast<float>(options.evaluation_height) /
                static_cast<float>(image.rows);
            cv::resize(
                image,
                image,
                cv::Size(options.evaluation_width, options.evaluation_height),
                0.0,
                0.0,
                cv::INTER_LINEAR);
            for (Rect& box : scaled_ground_truth) {
                box.x = static_cast<int>(std::lround(box.x * scale_x));
                box.y = static_cast<int>(std::lround(box.y * scale_y));
                box.width = static_cast<int>(std::lround(box.width * scale_x));
                box.height = static_cast<int>(std::lround(box.height * scale_y));
            }
        }

        const Clock::time_point begin = Clock::now();
        const std::vector<Detection> predictions = detector->detect(image);
        const double latency_ms = std::chrono::duration<double, std::milli>(
            Clock::now() - begin).count();
        const MatchResult match = match_detections(
            scaled_ground_truth,
            predictions,
            options.iou_threshold);
        const int true_positives = match.true_positives;
        const int false_positives = match.false_positives;
        const int false_negatives =
            static_cast<int>(scaled_ground_truth.size()) - true_positives;
        const bool has_ground_truth = !scaled_ground_truth.empty();
        const bool has_prediction = !predictions.empty();

        Counts& counts = by_scene[item.scene];
        ++counts.images;
        counts.ground_truth += scaled_ground_truth.size();
        counts.predictions += predictions.size();
        counts.true_positives += true_positives;
        counts.false_positives += false_positives;
        counts.false_negatives += false_negatives;
        counts.latencies_ms.push_back(latency_ms);
        for (std::size_t index = 0; index < scaled_ground_truth.size(); ++index) {
            const int height = scaled_ground_truth[index].height;
            if (height < 16) {
                ++counts.small_ground_truth;
                if (match.matched_ground_truth[index]) {
                    ++counts.small_true_positives;
                }
            } else if (height <= 32) {
                ++counts.medium_ground_truth;
                if (match.matched_ground_truth[index]) {
                    ++counts.medium_true_positives;
                }
            } else {
                ++counts.large_ground_truth;
                if (match.matched_ground_truth[index]) {
                    ++counts.large_true_positives;
                }
            }
        }
        if (has_ground_truth && has_prediction) {
            ++counts.presence_true_positives;
        } else if (!has_ground_truth && has_prediction) {
            ++counts.presence_false_positives;
        } else if (has_ground_truth && !has_prediction) {
            ++counts.presence_false_negatives;
        }

        per_image
            << item.relative_path << ',' << item.scene << ',' << item.object_type << ','
            << image.cols << ',' << image.rows << ','
            << scaled_ground_truth.size() << ',' << predictions.size() << ','
            << true_positives << ',' << false_positives << ',' << false_negatives << ','
            << (has_ground_truth == has_prediction ? 1 : 0) << ','
            << std::fixed << std::setprecision(3) << latency_ms << '\n';
        for (const Detection& prediction : predictions) {
            predictions_file
                << item.relative_path << ',' << item.scene << ','
                << prediction.box.x << ',' << prediction.box.y << ','
                << prediction.box.width << ',' << prediction.box.height << ','
                << std::fixed << std::setprecision(6) << prediction.score << '\n';
        }
    }

    Counts total;
    for (const auto& [scene, counts] : by_scene) {
        (void)scene;
        add_counts(total, counts);
    }
    std::ofstream summary(options.output_prefix.string() + ".summary.csv");
    if (!summary) {
        throw std::runtime_error("cannot create benchmark summary");
    }
    summary
        << "detector,detector_size,evaluation_size,scene,images,ground_truth,"
        << "predictions,tp,fp,fn,precision,recall,f1,presence_precision,"
        << "presence_recall,recall_height_lt16,recall_height_16_32,"
        << "recall_height_gt32,avg_ms,p50_ms,p95_ms,fps\n";
    write_summary_row(summary, options, "ALL", total);
    for (const auto& [scene, counts] : by_scene) {
        write_summary_row(summary, options, scene, counts);
    }
    write_summary_row(std::cout, options, "ALL", total);
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    try {
        return run(parse_options(argc, argv));
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
        return 1;
    }
}
