#include "smartcoder/centerface_detector.hpp"

#include <opencv2/core.hpp>
#include <opencv2/dnn.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>
#include <vector>

namespace smartcoder {
namespace {

int round_up_to_stride(int value, int stride) {
    return ((value + stride - 1) / stride) * stride;
}

float output_at(const cv::Mat& output, int channel, int row, int column) {
    const int indices[4]{0, channel, row, column};
    return output.at<float>(indices);
}

} // namespace

struct CenterfaceDetector::Impl {
    cv::dnn::Net network;
    cv::Size input_size;
    float score_threshold{};
    float nms_threshold{};
    int top_k{};
};

CenterfaceDetector::CenterfaceDetector(
    const std::string& model_path,
    int input_width,
    int input_height,
    float score_threshold,
    float nms_threshold,
    int top_k)
    : impl_(std::make_unique<Impl>()) {
    if (model_path.empty()) {
        throw std::invalid_argument("CenterFace model path is empty");
    }
    if (input_width <= 0 || input_height <= 0) {
        throw std::invalid_argument("CenterFace input size must be positive");
    }

    impl_->input_size = cv::Size(
        round_up_to_stride(input_width, 32),
        round_up_to_stride(input_height, 32));
    impl_->score_threshold = score_threshold;
    impl_->nms_threshold = nms_threshold;
    impl_->top_k = top_k;
    impl_->network = cv::dnn::readNetFromONNX(model_path);
    if (impl_->network.empty()) {
        throw std::runtime_error("failed to load CenterFace ONNX model");
    }
    impl_->network.setPreferableBackend(cv::dnn::DNN_BACKEND_OPENCV);
    impl_->network.setPreferableTarget(cv::dnn::DNN_TARGET_CPU);
}

CenterfaceDetector::~CenterfaceDetector() = default;
CenterfaceDetector::CenterfaceDetector(CenterfaceDetector&&) noexcept = default;
CenterfaceDetector& CenterfaceDetector::operator=(
    CenterfaceDetector&&) noexcept = default;

std::string_view CenterfaceDetector::name() const noexcept {
    return "centerface";
}

std::vector<Detection> CenterfaceDetector::detect(
    const cv::Mat& bgr_frame) {
    if (bgr_frame.empty() || bgr_frame.type() != CV_8UC3) {
        throw std::invalid_argument(
            "CenterFace input must be a non-empty BGR8 image");
    }

    cv::Mat resized;
    cv::resize(
        bgr_frame,
        resized,
        impl_->input_size,
        0.0,
        0.0,
        cv::INTER_LINEAR);
    const cv::Mat blob = cv::dnn::blobFromImage(
        resized,
        1.0,
        impl_->input_size,
        cv::Scalar(),
        true,
        false);
    impl_->network.setInput(blob);

    const std::vector<cv::String> output_names =
        impl_->network.getUnconnectedOutLayersNames();
    if (output_names.size() != 4) {
        throw std::runtime_error(
            "CenterFace must expose four output tensors");
    }
    std::vector<cv::Mat> outputs;
    impl_->network.forward(outputs, output_names);
    if (outputs.size() < 3 ||
        outputs[0].dims != 4 ||
        outputs[1].dims != 4 ||
        outputs[2].dims != 4) {
        throw std::runtime_error("unexpected CenterFace output tensors");
    }

    const cv::Mat& heatmap = outputs[0];
    const cv::Mat& scale = outputs[1];
    const cv::Mat& offset = outputs[2];
    const int output_height = heatmap.size[2];
    const int output_width = heatmap.size[3];
    if (scale.size[1] < 2 || offset.size[1] < 2 ||
        scale.size[2] != output_height ||
        scale.size[3] != output_width ||
        offset.size[2] != output_height ||
        offset.size[3] != output_width) {
        throw std::runtime_error("inconsistent CenterFace output shapes");
    }

    const float scale_x =
        static_cast<float>(bgr_frame.cols) /
        static_cast<float>(impl_->input_size.width);
    const float scale_y =
        static_cast<float>(bgr_frame.rows) /
        static_cast<float>(impl_->input_size.height);

    std::vector<cv::Rect> boxes;
    std::vector<float> scores;
    boxes.reserve(256);
    scores.reserve(256);

    constexpr float stride = 4.0F;
    for (int row = 0; row < output_height; ++row) {
        for (int column = 0; column < output_width; ++column) {
            const float score = output_at(heatmap, 0, row, column);
            if (score < impl_->score_threshold) {
                continue;
            }

            const float height =
                std::exp(output_at(scale, 0, row, column)) * stride;
            const float width =
                std::exp(output_at(scale, 1, row, column)) * stride;
            const float offset_y = output_at(offset, 0, row, column);
            const float offset_x = output_at(offset, 1, row, column);

            const float x =
                ((static_cast<float>(column) + offset_x + 0.5F) *
                     stride -
                 width * 0.5F) *
                scale_x;
            const float y =
                ((static_cast<float>(row) + offset_y + 0.5F) *
                     stride -
                 height * 0.5F) *
                scale_y;
            const int left = std::clamp(
                static_cast<int>(std::lround(x)),
                0,
                bgr_frame.cols);
            const int top = std::clamp(
                static_cast<int>(std::lround(y)),
                0,
                bgr_frame.rows);
            const int right = std::clamp(
                static_cast<int>(std::lround(x + width * scale_x)),
                0,
                bgr_frame.cols);
            const int bottom = std::clamp(
                static_cast<int>(std::lround(y + height * scale_y)),
                0,
                bgr_frame.rows);
            if (right > left && bottom > top) {
                boxes.emplace_back(left, top, right - left, bottom - top);
                scores.push_back(score);
            }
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

    std::vector<Detection> detections;
    detections.reserve(kept_indices.size());
    for (int index : kept_indices) {
        const cv::Rect& box = boxes[static_cast<std::size_t>(index)];
        detections.push_back(Detection{
            Rect{box.x, box.y, box.width, box.height},
            scores[static_cast<std::size_t>(index)]
        });
    }
    return detections;
}

} // namespace smartcoder
