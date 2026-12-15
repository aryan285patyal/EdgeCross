#pragma once

#include <optional>
#include <vector>

#include "edgecross/core/remote_mode.hpp"

namespace edgecross::core::testing {

// Remembers everything a RemoteModeSwitch decides.
class RecordingListener : public CaptureListener {
public:
    void on_enter_remote_mode(std::optional<Point> at) override {
        modes.push_back(true);
        entered_at = at;
    }
    void on_leave_remote_mode(std::optional<Point> at) override {
        modes.push_back(false);
        left_at = at;
    }
    void on_lock_changed(bool locked) override { locks.push_back(locked); }
    void forward(const InputEvent& event) override { events.push_back(event); }

    std::vector<bool> modes;
    std::vector<bool> locks;
    std::optional<Point> entered_at;
    std::optional<Point> left_at;
    std::vector<InputEvent> events;
};

}  // namespace edgecross::core::testing
