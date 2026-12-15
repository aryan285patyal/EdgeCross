#include "edgecross/core/input_watch.hpp"

namespace edgecross::core {

bool InputWatch::update(const Sample& sample) {
    if (!last_ || sample.may_hide_input != last_->may_hide_input || sample.captured != last_->captured) {
        hidden_samples_ = 0;  // another app, or it hides nothing after all
        blocked_ = false;
    } else if (sample.may_hide_input && sample.wants_other_device && sample.last_input != last_->last_input) {
        if (++hidden_samples_ >= enough_samples) blocked_ = true;
    }
    last_ = sample;
    return blocked_;
}

}  // namespace edgecross::core
