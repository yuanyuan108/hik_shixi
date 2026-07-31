#include "smartcoder/cli.hpp"
#include "smartcoder/video_pipeline.hpp"

#include <exception>
#include <iostream>
#include <utility>

int main(int argc, char** argv) {
    try {
        smartcoder::PipelineOptions options =
            smartcoder::parse_command_line(argc, argv);
        std::cout
            << "Stage: " << smartcoder::to_string(options.stage) << '\n'
            << "Input: " << options.input_path << '\n'
            << "Output: " << options.output_path << '\n';

        smartcoder::VideoPipeline pipeline(std::move(options));
        return pipeline.run();
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
        return 1;
    }
}
