#include "smartcoder/bitrate_controller.hpp"

#include <algorithm>
#include <stdexcept>

namespace smartcoder {

BitrateController::BitrateController(BitrateControllerConfig config)
    : config_(config) {
    validate_config();
}

void BitrateController::validate_config() const {
    if (config_.low_bitrate_bps <= 0 || config_.high_bitrate_bps <= 0) {
        throw std::invalid_argument("bitrate must be positive");
    }
    if (config_.low_bitrate_bps >= config_.high_bitrate_bps) {
        throw std::invalid_argument("low bitrate must be less than high bitrate");
    }
    if (config_.enter_window <= 0) {
        throw std::invalid_argument("enter_window must be positive");
    }
    if (config_.enter_hits <= 0 || config_.enter_hits > config_.enter_window) {
        throw std::invalid_argument("enter_hits must be in [1, enter_window]");
    }
    if (config_.exit_misses <= 0) {
        throw std::invalid_argument("exit_misses must be positive");
    }
}

BitrateDecision BitrateController::update(bool target_detected) {
    bool changed = false;

    if (state_ == BitrateState::Low) {
        recent_detections_.push_back(target_detected);
        while (static_cast<int>(recent_detections_.size()) > config_.enter_window) {
            recent_detections_.pop_front();
        }

        const int hits = static_cast<int>(std::count(
            recent_detections_.begin(), recent_detections_.end(), true));
        if (hits >= config_.enter_hits) {
            state_ = BitrateState::High;
            recent_detections_.clear();
            consecutive_misses_ = 0;
            changed = true;
        }
    } else {
        if (target_detected) {
            consecutive_misses_ = 0;
        } else {
            ++consecutive_misses_;
        }

        if (consecutive_misses_ >= config_.exit_misses) {
            state_ = BitrateState::Low;
            consecutive_misses_ = 0;
            recent_detections_.clear();
            changed = true;
        }
    }

    BitrateDecision decision = current();
    decision.state_changed = changed;
    return decision;
}

BitrateDecision BitrateController::current() const noexcept {
    return BitrateDecision{
        state_,
        state_ == BitrateState::High
            ? config_.high_bitrate_bps
            : config_.low_bitrate_bps,
        false
    };
}

void BitrateController::reset() noexcept {
    state_ = BitrateState::Low;
    recent_detections_.clear();
    consecutive_misses_ = 0;
}

const char* to_string(BitrateState state) noexcept {
    return state == BitrateState::High ? "high" : "low";
}

} // namespace smartcoder

