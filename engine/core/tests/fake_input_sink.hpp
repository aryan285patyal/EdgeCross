#pragma once

#include <cstdio>
#include <string>
#include <vector>

#include "edgecross/core/input.hpp"

namespace edgecross::core::testing {

// Records every call as a readable line, for example "key 0x04 down".
class FakeInputSink : public InputSink {
public:
    void move_to(double x, double y) override {
        calls.push_back("move " + std::to_string(static_cast<int>(x)) + "," +
                        std::to_string(static_cast<int>(y)));
    }
    void button(MouseButton b, bool pressed) override {
        constexpr const char* names[mouse_button_count] = {"left", "right", "middle", "back", "forward"};
        const char* name = names[static_cast<int>(b)];
        calls.push_back(std::string("button ") + name + (pressed ? " down" : " up"));
    }
    void scroll(int x, int y) override {
        calls.push_back("scroll " + std::to_string(x) + "," + std::to_string(y));
    }
    void key(HidUsage usage, bool pressed) override {
        char hex[8];
        std::snprintf(hex, sizeof(hex), "0x%02X", usage);
        calls.push_back(std::string("key ") + hex + (pressed ? " down" : " up"));
    }

    std::vector<std::string> calls;
};

}  // namespace edgecross::core::testing
