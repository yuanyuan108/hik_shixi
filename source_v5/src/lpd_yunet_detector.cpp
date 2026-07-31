#include "smartcoder/lpd_yunet_detector.hpp"

#include <opencv2/core.hpp>
#include <opencv2/dnn.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <utility>
#include <vector>

namespace smartcoder {
namespace {

struct Prior {
    float center_x{};
    float center_y{};
    float width{};
    float height{};
};

std::vector<Prior> generate_priors(int width, int height) {
    const int feature_map_2_height = ((height + 1) / 2) / 2;
    const int feature_map_2_width = ((width + 1) / 2) / 2;
    const std::array<std::array<int, 2>, 4> feature_maps{{
        {{feature_map_2_height / 2, feature_map_2_width / 2}},
        {{feature_map_2_height / 4, feature_map_2_width / 4}},
        {{feature_map_2_height / 8, feature_map_2_width / 8}},
        {{feature_map_2_height / 16, feature_map_2_width / 16}}
    }};
    const std::array<std::vector<int>, 4> minimum_sizes{{
        {10, 16, 24},
        {32, 48},
        {64, 96},
        {128, 192, 256}
    }};
    constexpr std::array<int, 4> steps{{8, 16, 32, 64}};

    std::vector<Prior> priors;
    for (std::size_t level = 0; level < feature_maps.size(); ++level) {
        for (int row = 0; row < feature_maps[level][0]; ++row) {
            for (int column = 0; column < feature_maps[level][1]; ++column) {
                for (int minimum_size : minimum_sizes[level]) {
                    priors.push_back(Prior{
                        (static_cast<float>(column) + 0.5F) *
                            steps[level] / static_cast<float>(width),
                        (static_cast<float>(row) + 0.5F) *
                            steps[level] / static_cast<float>(height),
                        minimum_size / static_cast<float>(width),
                        minimum_size / static_cast<float>(height)
                    });
                }
            }
        }
    }
    return priors;
}

cv::Mat rows_view(const cv::Mat& tensor, int rows, int minimum_columns) {
    if (tensor.empty() || tensor.depth() != CV_32F) {
        throw std::runtime_error("LPD-YuNet output must contain float tensors");
    }
    if (rows <= 0 || tensor.total() % static_cast<std::size_t>(rows) != 0) {
        throw std::runtime_error("unexpected LPD-YuNet output element count");
    }
    cv::Mat view = tensor.reshape(1, rows);
    if (view.cols < minimum_columns) {
        throw std::runtime_error("unexpected LPD-YuNet output shape");
    }
    return view;
}

} // namespace

struct LpdYunetDetector::Impl {
    cv::dnn::Net network;
    cv::Size input_size;
    float score_threshold{};
    float nms_threshold{};
    int top_k{};
    std::vector<Prior> priors;
};

LpdYunetDetector::LpdYunetDetector(
    const std::string& model_path,
    int input_width,
    int input_height,
    float score_threshold,
    float nms_threshold,
    int top_k)
    : impl_(std::make_unique<Impl>()) {
    if (model_path.empty()) {
        throw std::invalid_argument("LPD-YuNet model path is empty");
    }
    if (input_width <= 0 || input_height <= 0) {
        throw std::invalid_argument("LPD-YuNet input size must be positive");
    }
    impl_->input_size = cv::Size(input_width, input_height);
    impl_->score_threshold = score_threshold;
    impl_->nms_threshold = nms_threshold;
    impl_->top_k = top_k;
    impl_->priors = generate_priors(input_width, input_height);
    impl_->network = cv::dnn::readNetFromONNX(model_path);
    if (impl_->network.empty()) {
        throw std::runtime_error("failed to load LPD-YuNet ONNX model");
    }
    impl_->network.setPreferableBackend(cv::dnn::DNN_BACKEND_OPENCV);
    impl_->network.setPreferableTarget(cv::dnn::DNN_TARGET_CPU);
}

LpdYunetDetector::~LpdYunetDetector() = default;
LpdYunetDetector::LpdYunetDetector(LpdYunetDetector&&) noexcept = default;
LpdYunetDetector& LpdYunetDetector::operator=(
    LpdYunetDetector&&) noexcept = default;

std::string_view LpdYunetDetector::name() const noexcept {
    return "lpd_yunet";
}

std::vector<Detection> LpdYunetDetector::detect(
    const cv::Mat& bgr_frame) {
    if (bgr_frame.empty() || bgr_frame.type() != CV_8UC3) {
        throw std::invalid_argument(
            "LPD-YuNet input must be a non-empty BGR8 image");
    }

    cv::Mat resized;
    cv::resize(
        bgr_frame,
        resized,
        impl_->input_size,
        0.0,
        0.0,
        cv::INTER_LINEAR);
    impl_->network.setInput(cv::dnn::blobFromImage(resized));

    std::vector<cv::Mat> outputs;
    impl_->network.forward(outputs, {"loc", "conf", "iou"});
    if (outputs.size() != 3) {
        throw std::runtime_error("LPD-YuNet must expose loc/conf/iou outputs");
    }
    const int prior_count = static_cast<int>(impl_->priors.size());
    const cv::Mat locations = rows_view(outputs[0], prior_count, 14);
    const cv::Mat confidences = rows_view(outputs[1], prior_count, 2);
    const cv::Mat ious = rows_view(outputs[2], prior_count, 1);

    std::vector<cv::Rect> boxes;
    std::vector<float> scores;
    boxes.reserve(256);
    scores.reserve(256);
    constexpr std::array<int, 4> x_columns{{4, 6, 10, 12}};
    constexpr std::array<int, 4> y_columns{{5, 7, 11, 13}};
    constexpr float variance = 0.1F;
    for (int index = 0; index < prior_count; ++index) {
        const float classification =
            std::max(0.0F, confidences.at<float>(index, 1));
        const float predicted_iou =
            std::clamp(ious.at<float>(index, 0), 0.0F, 1.0F);
        const float score = std::sqrt(classification * predicted_iou);
        if (score < impl_->score_threshold) {
            continue;
        }

        const Prior& prior = impl_->priors[static_cast<std::size_t>(index)];
        float minimum_x = static_cast<float>(impl_->input_size.width);
        float minimum_y = static_cast<float>(impl_->input_size.height);
        float maximum_x = 0.0F;
        float maximum_y = 0.0F;
        for (std::size_t point = 0; point < x_columns.size(); ++point) {
            const float x =
                (prior.center_x +
                 locations.at<float>(index, x_columns[point]) *
                     variance * prior.width) *
                impl_->input_size.width;
            const float y =
                (prior.center_y +
                 locations.at<float>(index, y_columns[point]) *
                     variance * prior.height) *
                impl_->input_size.height;
            minimum_x = std::min(minimum_x, x);
            minimum_y = std::min(minimum_y, y);
            maximum_x = std::max(maximum_x, x);
            maximum_y = std::max(maximum_y, y);
        }
        const int left = std::clamp(
            static_cast<int>(std::floor(minimum_x)),
            0,
            impl_->input_size.width);
        const int top = std::clamp(
            static_cast<int>(std::floor(minimum_y)),
            0,
            impl_->input_size.height);
        const int right = std::clamp(
            static_cast<int>(std::ceil(maximum_x)),
            0,
            impl_->input_size.width);
        const int bottom = std::clamp(
            static_cast<int>(std::ceil(maximum_y)),
            0,
            impl_->input_size.height);
        if (right > left && bottom > top) {
            boxes.emplace_back(left, top, right - left, bottom - top);
            scores.push_back(score);
        }
    }

    std::vector<int> kept_indices;
    cv::dnn::NMSBoxes(
        boxes,
        scores,
        impl_->score_threshold,
        impl_->nms_threshold,
        kept_indices,
        1.0F,
        impl_->top_k);

    const float scale_x =
        static_cast<float>(bgr_frame.cols) / impl_->input_size.width;
    const float scale_y =
        static_cast<float>(bgr_frame.rows) / impl_->input_size.height;
    std::vector<Detection> detections;
    detections.reserve(kept_indices.size());
    for (int index : kept_indices) {
        const cv::Rect& box = boxes[static_cast<std::size_t>(index)];
        const int left = std::clamp(
            static_cast<int>(std::lround(box.x * scale_x)),
            0,
            bgr_frame.cols);
        const int top = std::clamp(
            static_cast<int>(std::lround(box.y * scale_y)),
            0,
            bgr_frame.rows);
        const int right = std::clamp(
            static_cast<int>(std::lround((box.x + box.width) * scale_x)),
            0,
            bgr_frame.cols);
        const int bottom = std::clamp(
            static_cast<int>(std::lround((box.y + box.height) * scale_y)),
            0,
            bgr_frame.rows);
        if (right > left && bottom > top) {
            detections.push_back(Detection{
                Rect{left, top, right - left, bottom - top},
                scores[static_cast<std::size_t>(index)]
            });
        }
    }
    return detections;
}

} // namespace smartcoder
