#include "smartcoder/detector_factory.hpp"

#include "smartcoder/centerface_detector.hpp"
#include "smartcoder/haar_detector.hpp"
#include "smartcoder/lpd_yunet_detector.hpp"
#include "smartcoder/traditional_plate_detector.hpp"
#include "smartcoder/yunet_detector.hpp"

#include <stdexcept>

namespace smartcoder {

std::unique_ptr<IDetector> create_detector(
    const std::string& name,
    const std::string& model_path,
    int input_width,
    int input_height,
    float score_threshold,
    float nms_threshold,
    int top_k) {
    if (name == "haar") {
        return std::make_unique<HaarDetector>(
            model_path,
            input_width,
            input_height);
    }
    if (name == "yunet") {
        return std::make_unique<YunetDetector>(
            model_path,
            input_width,
            input_height,
            score_threshold,
            nms_threshold,
            top_k);
    }
    if (name == "centerface") {
        return std::make_unique<CenterfaceDetector>(
            model_path,
            input_width,
            input_height,
            score_threshold,
            nms_threshold,
            top_k);
    }
    if (name == "lpd_yunet") {
        return std::make_unique<LpdYunetDetector>(
            model_path,
            input_width,
            input_height,
            score_threshold,
            nms_threshold,
            top_k);
    }
    if (name == "traditional_plate") {
        return std::make_unique<TraditionalPlateDetector>(
            input_width,
            input_height,
            score_threshold,
            nms_threshold,
            top_k);
    }
    throw std::invalid_argument("unsupported detector adapter: " + name);
}

} // namespace smartcoder
