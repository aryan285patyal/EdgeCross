#include "edgecross/core/input_watch.hpp"

namespace edgecross::core {

bool InputWatch::update(const Sample& sample, const std::function<bool()>& app_hides_input) {
    const bool first = !last_;
    const bool seen = !first && sample.captured != last_->captured;
    const bool missed = !first && !seen && sample.last_input != last_->last_input;
    last_ = sample;

    if (seen) {
        blocked_ = false;  // nothing is hidden after all
    } else if (blocked_) {
        blocked_ = app_hides_input();
    } else if (missed && sample.wants_other_device && app_hides_input()) {
        blocked_ = ++missed_samples_ >= enough_samples;
        return blocked_;
    }
    missed_samples_ = 0;
    return blocked_;
}

}  // namespace edgecross::core
