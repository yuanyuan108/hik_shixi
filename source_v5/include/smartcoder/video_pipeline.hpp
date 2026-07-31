#pragma once

#include "smartcoder/types.hpp"

#include <memory>

namespace smartcoder {

class VideoPipeline {
public:
    explicit VideoPipeline(PipelineOptions options);
    ~VideoPipeline();

    VideoPipeline(const VideoPipeline&) = delete;
    VideoPipeline& operator=(const VideoPipeline&) = delete;

    int run();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace smartcoder

