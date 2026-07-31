#include "smartcoder/haar_detector.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>
#include <opencv2/objdetect.hpp>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace smartcoder {

struct HaarDetector::Impl {
    cv::CascadeClassifier cascade;
    cv::Size input_size;
};

HaarDetector::HaarDetector(
    const std::string& cascade_path,
    int input_width,
    int input_height)
    : impl_(std::make_unique<Impl>()) {
    if (cascade_path.empty()) {
        throw std::invalid_argument("Haar cascade path is empty");
    }
    if (input_width <= 0 || input_height <= 0) {
        throw std::invalid_argument("Haar input size must be positive");
    }
    impl_->input_size = cv::Size(input_width, input_height);
    if (!impl_->cascade.load(cascade_path)) {
        throw std::runtime_error("failed to load Haar cascade XML");
    }
}

HaarDetector::~HaarDetector() = default;
HaarDetector::HaarDetector(HaarDetector&&) noexcept = default;
HaarDetector& HaarDetector::operator=(HaarDetector&&) noexcept = default;

std::string_view HaarDetector::name() const noexcept {
    return "haar";
}

std::vector<Detection> HaarDetector::detect(const cv::Mat& bgr_frame) {
    if (bgr_frame.empty() || bgr_frame.type() != CV_8UC3) {
        throw std::invalid_argument("Haar input must be a non-empty BGR8 image");
    }

    cv::Mat resized;
    cv::resize(
        bgr_frame,
        resized,
        impl_->input_size,
        0.0,
        0.0,
        cv::INTER_LINEAR);
    cv::Mat gray;
    cv::cvtColor(resized, gray, cv::COLOR_BGR2GRAY);
    cv::equalizeHist(gray, gray);

    std::vector<cv::Rect> faces;
    impl_->cascade.detectMultiScale(
        gray,
        faces,
        1.1,
        3,
        0,
        cv::Size(20, 20));

    const float scale_x =
        static_cast<float>(bgr_frame.cols) / impl_->input_size.width;
    const float scale_y =
        static_cast<float>(bgr_frame.rows) / impl_->input_size.height;
    std::vector<Detection> detections;
    detections.reserve(faces.size());
    for (const cv::Rect& face : faces) {
        const int left = std::clamp(
            static_cast<int>(std::lround(face.x * scale_x)),
            0,
            bgr_frame.cols);
        const int top = std::clamp(
            static_cast<int>(std::lround(face.y * scale_y)),
            0,
            bgr_frame.rows);
        const int right = std::clamp(
            static_cast<int>(std::lround((face.x + face.width) * scale_x)),
            0,
            bgr_frame.cols);
        const int bottom = std::clamp(
            static_cast<int>(std::lround((face.y + face.height) * scale_y)),
            0,
            bgr_frame.rows);
        if (right > left && bottom > top) {
            detections.push_back(Detection{
                Rect{left, top, right - left, bottom - top},
                1.0F
            });
        }
    }
    return detections;
}

} // namespace smartcoder
