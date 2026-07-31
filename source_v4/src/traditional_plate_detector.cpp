#include "smartcoder/traditional_plate_detector.hpp"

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

void append_candidates(
    const cv::Mat& mask,
    float base_score,
    std::vector<cv::Rect>& boxes,
    std::vector<float>& scores) {
    std::vector<std::vector<cv::Point>> contours;
    cv::findContours(
        mask.clone(),
        contours,
        cv::RETR_EXTERNAL,
        cv::CHAIN_APPROX_SIMPLE);

    const double image_area =
        static_cast<double>(mask.cols) * static_cast<double>(mask.rows);
    for (const auto& contour : contours) {
        const cv::Rect box = cv::boundingRect(contour);
        if (box.width < 18 || box.height < 6) {
            continue;
        }
        const float aspect =
            static_cast<float>(box.width) / static_cast<float>(box.height);
        const double area_ratio =
            static_cast<double>(box.area()) / image_area;
        if (aspect < 2.0F || aspect > 6.8F ||
            area_ratio < 0.00015 || area_ratio > 0.20) {
            continue;
        }

        const float fill = static_cast<float>(
            cv::countNonZero(mask(box))) /
            static_cast<float>(box.area());
        if (fill < 0.12F) {
            continue;
        }
        const float aspect_score =
            std::max(0.0F, 1.0F - std::abs(aspect - 3.4F) / 3.4F);
        const float score = std::clamp(
            base_score + 0.35F * fill + 0.15F * aspect_score,
            0.0F,
            0.99F);
        boxes.push_back(box);
        scores.push_back(score);
    }
}

} // namespace

struct TraditionalPlateDetector::Impl {
    cv::Size input_size;
    float score_threshold{};
    float nms_threshold{};
    int top_k{};
};

TraditionalPlateDetector::TraditionalPlateDetector(
    int input_width,
    int input_height,
    float score_threshold,
    float nms_threshold,
    int top_k)
    : impl_(std::make_unique<Impl>()) {
    if (input_width <= 0 || input_height <= 0) {
        throw std::invalid_argument(
            "traditional plate input size must be positive");
    }
    impl_->input_size = cv::Size(input_width, input_height);
    impl_->score_threshold = score_threshold;
    impl_->nms_threshold = nms_threshold;
    impl_->top_k = top_k;
}

TraditionalPlateDetector::~TraditionalPlateDetector() = default;
TraditionalPlateDetector::TraditionalPlateDetector(
    TraditionalPlateDetector&&) noexcept = default;
TraditionalPlateDetector& TraditionalPlateDetector::operator=(
    TraditionalPlateDetector&&) noexcept = default;

std::string_view TraditionalPlateDetector::name() const noexcept {
    return "traditional_plate";
}

std::vector<Detection> TraditionalPlateDetector::detect(
    const cv::Mat& bgr_frame) {
    if (bgr_frame.empty() || bgr_frame.type() != CV_8UC3) {
        throw std::invalid_argument(
            "traditional plate input must be a non-empty BGR8 image");
    }

    cv::Mat resized;
    cv::resize(
        bgr_frame,
        resized,
        impl_->input_size,
        0.0,
        0.0,
        cv::INTER_LINEAR);

    cv::Mat hsv;
    cv::cvtColor(resized, hsv, cv::COLOR_BGR2HSV);
    cv::Mat blue;
    cv::Mat yellow;
    cv::Mat green;
    cv::inRange(hsv, cv::Scalar(90, 70, 45), cv::Scalar(140, 255, 255), blue);
    cv::inRange(hsv, cv::Scalar(12, 70, 55), cv::Scalar(42, 255, 255), yellow);
    cv::inRange(hsv, cv::Scalar(35, 45, 40), cv::Scalar(90, 255, 255), green);
    cv::Mat color_mask = blue | yellow | green;
    cv::morphologyEx(
        color_mask,
        color_mask,
        cv::MORPH_CLOSE,
        cv::getStructuringElement(cv::MORPH_RECT, cv::Size(13, 5)));
    cv::morphologyEx(
        color_mask,
        color_mask,
        cv::MORPH_OPEN,
        cv::getStructuringElement(cv::MORPH_RECT, cv::Size(3, 3)));

    cv::Mat gray;
    cv::cvtColor(resized, gray, cv::COLOR_BGR2GRAY);
    cv::GaussianBlur(gray, gray, cv::Size(5, 5), 0.0);
    cv::Mat sobel16;
    cv::Sobel(gray, sobel16, CV_16S, 1, 0, 3);
    cv::Mat edge_mask;
    cv::convertScaleAbs(sobel16, edge_mask);
    cv::threshold(
        edge_mask,
        edge_mask,
        0.0,
        255.0,
        cv::THRESH_BINARY | cv::THRESH_OTSU);
    cv::morphologyEx(
        edge_mask,
        edge_mask,
        cv::MORPH_CLOSE,
        cv::getStructuringElement(cv::MORPH_RECT, cv::Size(17, 5)));
    cv::morphologyEx(
        edge_mask,
        edge_mask,
        cv::MORPH_OPEN,
        cv::getStructuringElement(cv::MORPH_RECT, cv::Size(3, 3)));

    std::vector<cv::Rect> boxes;
    std::vector<float> scores;
    append_candidates(color_mask, 0.47F, boxes, scores);
    append_candidates(edge_mask, 0.28F, boxes, scores);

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
