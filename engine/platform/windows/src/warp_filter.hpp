#pragma once

#include <cmath>
#include <optional>

#include "edgecross/core/monitor.hpp"

namespace edgecross::platform {

// Recognises mouse movement that Windows worked out before the engine put the
// cursor somewhere else, but that reaches the hook only afterwards. Taken at
// face value, it would throw the cursor back to its old place.
class WarpFilter {
public:
    // The engine moved the cursor away from `old_position`.
    void warped(core::Point old_position) { old_position_ = old_position; }

    // Whether a movement to `target` started from the old position rather than
    // from `current`, where the cursor is now.
    [[nodiscard]] bool is_stale(core::Point current, core::Point target) {
        if (!old_position_) return false;
        if (distance(*old_position_, target) < distance(current, target)) return true;
        old_position_.reset();  // events arrive in order, so no more of them follow
        return false;
    }

private:
    static double distance(core::Point a, core::Point b) { return std::hypot(a.x - b.x, a.y - b.y); }

    std::optional<core::Point> old_position_;
};

}  // namespace edgecross::platform
