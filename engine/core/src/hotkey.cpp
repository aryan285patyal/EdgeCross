#include "edgecross/core/hotkey.hpp"

#include <charconv>
#include <optional>
#include <stdexcept>
#include <string>

namespace edgecross::core {

namespace {

std::string lower(std::string_view text) {
    std::string result(text);
    for (char& c : result) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return result;
}

std::optional<HidUsage> key_named(const std::string& name) {
    if (name.size() == 1) {
        const char c = name[0];
        if (c >= 'a' && c <= 'z') return static_cast<HidUsage>(hid::a + (c - 'a'));
        if (c >= '1' && c <= '9') return static_cast<HidUsage>(hid::digit_1 + (c - '1'));
        if (c == '0') return hid::digit_0;
        return std::nullopt;
    }
    if (name.empty() || name[0] != 'f') return std::nullopt;
    int number = 0;
    const char* const end = name.data() + name.size();
    const auto [stopped, error] = std::from_chars(name.data() + 1, end, number);
    if (error != std::errc() || stopped != end || number < 1 || number > 24) return std::nullopt;
    return static_cast<HidUsage>(number <= 12 ? hid::f1 + number - 1 : hid::f13 + number - 13);
}

}  // namespace

Hotkey parse_hotkey(std::string_view text) {
    const auto fail = [&](const std::string& why) -> std::invalid_argument {
        return std::invalid_argument("the hotkey \"" + std::string(text) + "\" " + why);
    };
    Hotkey hotkey;
    std::string_view rest = text;
    for (auto plus = rest.find('+'); plus != std::string_view::npos; plus = rest.find('+')) {
        const std::string modifier = lower(rest.substr(0, plus));
        if (modifier == "ctrl") {
            hotkey.ctrl = true;
        } else if (modifier == "alt") {
            hotkey.alt = true;
        } else if (modifier == "shift") {
            hotkey.shift = true;
        } else if (modifier == "win") {
            hotkey.meta = true;
        } else {
            throw fail("may only use Ctrl, Alt, Shift and Win before the last key");
        }
        rest.remove_prefix(plus + 1);
    }
    const auto key = key_named(lower(rest));
    if (!key) throw fail("must end with a letter, a digit or F1 to F24");
    if (hotkey == Hotkey{}) throw fail("needs at least one of Ctrl, Alt, Shift and Win");
    hotkey.key = *key;
    return hotkey;
}

}  // namespace edgecross::core
