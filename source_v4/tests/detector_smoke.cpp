#include "smartcoder/centerface_detector.hpp"
#include "smartcoder/yunet_detector.hpp"

#include <opencv2/core.hpp>

#include <exception>
#include <iostream>
#include <stdexcept>

int main(int argc, char** argv) {
    try {
        if (argc != 3) {
            throw std::invalid_argument(
                "usage: detector_smoke centerface.onnx yunet.onnx");
        }

        const cv::Mat black = cv::Mat::zeros(480, 640, CV_8UC3);

        std::cout << "Loading CenterFace..." << std::endl;
        smartcoder::CenterfaceDetector centerface(
            argv[1], 640, 480, 0.35F, 0.3F, 5000);
        std::cout << "Running CenterFace..." << std::endl;
        const auto centerface_results = centerface.detect(black);

        std::cout << "Loading YuNet..." << std::endl;
        smartcoder::YunetDetector yunet(
            argv[2], 320, 320, 0.9F, 0.3F, 5000);
        std::cout << "Running YuNet..." << std::endl;
        const auto yunet_results = yunet.detect(black);

        std::cout
            << "Detector smoke passed. CenterFace detections="
            << centerface_results.size()
            << ", YuNet detections="
            << yunet_results.size()
            << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Detector smoke failed: " << error.what() << '\n';
        return 1;
    }
}
