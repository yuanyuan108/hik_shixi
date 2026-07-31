#include "smartcoder/yunet_detector.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>
#include <opencv2/objdetect/face.hpp>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace smartcoder {

struct YunetDetector::Impl {
    cv::Ptr<cv::FaceDetectorYN> detector;
    cv::Size input_size;
};

YunetDetector::YunetDetector(
    const std::string& model_path,
    int input_width,
    int input_height,
    float score_threshold,
    float nms_threshold,
    int top_k)
    : impl_(std::make_unique<Impl>()) {
    if (model_path.empty()) {
        throw std::invalid_argument("YuNet model path is empty");
    }
    if (input_width <= 0 || input_height <= 0) {
        throw std::invalid_argument("YuNet input size must be positive");
    }

    impl_->input_size = cv::Size(input_width, input_height);
    impl_->detector = cv::FaceDetectorYN::create(
        model_path,
        "",
        impl_->input_size,
        score_threshold,
        nms_threshold,
        top_k);
    if (impl_->detector.empty()) {
        throw std::runtime_error("failed to create YuNet detector");
    }
}

YunetDetector::~YunetDetector() = default;
YunetDetector::YunetDetector(YunetDetector&&) noexcept = default;
YunetDetector& YunetDetector::operator=(YunetDetector&&) noexcept = default;

std::string_view YunetDetector::name() const noexcept {
    return "yunet";
}

std::vector<Detection> YunetDetector::detect(const cv::Mat& bgr_frame) {
    if (bgr_frame.empty() || bgr_frame.type() != CV_8UC3) {
        throw std::invalid_argument("YuNet input must be a non-empty BGR8 image");
    }

    cv::Mat resized;
    cv::resize(bgr_frame, resized, impl_->input_size, 0.0, 0.0, cv::INTER_LINEAR);

    cv::Mat faces;
    impl_->detector->detect(resized, faces);

    std::vector<Detection> detections;
    detections.reserve(static_cast<std::size_t>(faces.rows));
    const float scale_x =
        static_cast<float>(bgr_frame.cols) / static_cast<float>(impl_->input_size.width);
    const float scale_y =
        static_cast<float>(bgr_frame.rows) / static_cast<float>(impl_->input_size.height);

    for (int row = 0; row < faces.rows; ++row) {
        const float* face = faces.ptr<float>(row);
        if (faces.cols < 15) {
            throw std::runtime_error("unexpected YuNet output shape");
        }

        Rect box{
            static_cast<int>(std::lround(face[0] * scale_x)),
            static_cast<int>(std::lround(face[1] * scale_y)),
            static_cast<int>(std::lround(face[2] * scale_x)),
            static_cast<int>(std::lround(face[3] * scale_y))
        };

        box.x = std::clamp(box.x, 0, bgr_frame.cols);
        box.y = std::clamp(box.y, 0, bgr_frame.rows);
        box.width = std::clamp(box.width, 0, bgr_frame.cols - box.x);
        box.height = std::clamp(box.height, 0, bgr_frame.rows - box.y);
        if (box.width > 0 && box.height > 0) {
            detections.push_back(Detection{box, face[14]});
        }
    }

    return detections;
}

} // namespace smartcoder
