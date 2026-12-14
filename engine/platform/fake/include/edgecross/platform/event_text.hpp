#pragma once

#include <chrono>
#include <iosfwd>
#include <string>
#include <string_view>

#include "edgecross/core/input.hpp"

namespace edgecross::platform {

// One line of text per event, for the scripts that drive the fake backend:
//   key <HID usage, decimal> down|up
//   button left|right|middle|back|forward down|up
//   scroll <dx> <dy>
//   move_by <dx> <dy>
//   move_to <x> <y>      (only printed: a mouse reports movement)
[[nodiscard]] std::string to_text(const core::InputEvent& event);

// Throws std::invalid_argument, naming the line, if it is not such an event.
[[nodiscard]] core::InputEvent parse_event(std::string_view line);

// Prints what happens as "fake <microseconds> <text>". The time is the steady
// clock's, which all programs on a computer share, so a script can subtract the
// times that two engines print.
class EventPrinter {
public:
    using Time = std::chrono::steady_clock::time_point;

    explicit EventPrinter(std::ostream& out) : out_(out) {}
    void print(const std::string& text, Time at = std::chrono::steady_clock::now());

private:
    std::ostream& out_;
};

}  // namespace edgecross::platform
