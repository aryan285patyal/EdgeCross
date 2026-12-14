#include "edgecross/platform/event_text.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <ostream>
#include <sstream>
#include <stdexcept>
#include <type_traits>
#include <variant>

namespace edgecross::platform {

namespace {

constexpr std::array<const char*, core::mouse_button_count> button_names{"left", "right", "middle", "back", "forward"};

const char* down_or_up(bool pressed) { return pressed ? " down" : " up"; }

// Rounds away the traces of earlier calculations, so whole pixels look whole.
double thousandths(double value) { return std::round(value * 1000) / 1000 + 0.0; }  // + 0.0 turns -0 into 0

bool read_pressed(std::istream& in) {
    std::string word;
    in >> word;
    if (word != "down" && word != "up") in.setstate(std::ios::failbit);
    return word == "down";
}

core::MouseButton read_button(std::istream& in) {
    std::string name;
    in >> name;
    for (std::size_t i = 0; i < button_names.size(); ++i) {
        if (name == button_names[i]) return static_cast<core::MouseButton>(i);
    }
    in.setstate(std::ios::failbit);
    return {};
}

// Reads the rest of an event; leaves `in` failed if it does not fit.
core::InputEvent read_event(const std::string& kind, std::istream& in) {
    if (kind == "key") {
        core::HidUsage usage = 0;
        in >> usage;
        return core::KeyEvent{usage, read_pressed(in)};
    }
    if (kind == "button") {
        const core::MouseButton button = read_button(in);
        return core::ButtonEvent{button, read_pressed(in)};
    }
    int dx = 0;
    int dy = 0;
    in >> dx >> dy;
    if (kind == "scroll") return core::WheelEvent{dx, dy};
    if (kind == "move_by") return core::MotionEvent{dx, dy};
    in.setstate(std::ios::failbit);
    return core::MotionEvent{};
}

}  // namespace

std::string to_text(const core::InputEvent& event) {
    std::ostringstream out;
    out << std::setprecision(12);
    std::visit(
        [&](const auto& e) {
            using Event = std::decay_t<decltype(e)>;
            if constexpr (std::is_same_v<Event, core::KeyEvent>) {
                out << "key " << e.usage << down_or_up(e.pressed);
            } else if constexpr (std::is_same_v<Event, core::ButtonEvent>) {
                out << "button " << button_names.at(static_cast<std::size_t>(e.button)) << down_or_up(e.pressed);
            } else if constexpr (std::is_same_v<Event, core::WheelEvent>) {
                out << "scroll " << e.dx << ' ' << e.dy;
            } else if constexpr (std::is_same_v<Event, core::MotionEvent>) {
                out << "move_by " << e.dx << ' ' << e.dy;
            } else {
                static_assert(std::is_same_v<Event, core::PositionEvent>);
                out << "move_to " << thousandths(e.x) << ' ' << thousandths(e.y);
            }
        },
        event);
    return out.str();
}

core::InputEvent parse_event(std::string_view line) {
    std::istringstream in{std::string(line)};
    std::string kind;
    in >> kind;
    const core::InputEvent event = read_event(kind, in);
    std::string rest;
    if (in.fail() || in >> rest) throw std::invalid_argument("not an input event: \"" + std::string(line) + "\"");
    return event;
}

void EventPrinter::print(const std::string& text, Time at) {
    const auto microseconds = std::chrono::duration_cast<std::chrono::microseconds>(at.time_since_epoch()).count();
    // As one piece, because other threads print to the same stream.
    out_ << "fake " + std::to_string(microseconds) + " " + text + "\n" << std::flush;
}

}  // namespace edgecross::platform
