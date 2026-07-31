#pragma once

#include <cstdint>
#include <deque>

namespace smartcoder {

enum class BitrateState {
    Low,
    High
};

struct BitrateControllerConfig {
    std::int64_t low_bitrate_bps{1'500'000};
    std::int64_t high_bitrate_bps{3'000'000};
    int enter_hits{2};
    int enter_window{3};
    int exit_misses{15};
};

struct BitrateDecision {
    BitrateState state{BitrateState::Low};
    std::int64_t target_bitrate_bps{};
    bool state_changed{};
};

class BitrateController {
public:
    explicit BitrateController(BitrateControllerConfig config);

    BitrateDecision update(bool target_detected);
    BitrateDecision current() const noexcept;
    void reset() noexcept;

private:
    void validate_config() const;

    BitrateControllerConfig config_;
    BitrateState state_{BitrateState::Low};
    std::deque<bool> recent_detections_;
    int consecutive_misses_{};
};

const char* to_string(BitrateState state) noexcept;

} // namespace smartcoder

