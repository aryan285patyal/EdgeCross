#pragma once

#include <cstdint>
#include <functional>
#include <optional>

namespace edgecross::core {

// Notices when the OS hides the user's input from the capture while the user
// wants to control the other device. Windows does that while an app running as
// administrator is in front; working in such an app is no problem.
//
// It compares what the OS counted with what the capture saw. Give it a sample a
// few times per second.
class InputWatch {
public:
    struct Sample {
        std::uint64_t last_input = 0;     // changes with any input of the user
        std::uint64_t captured = 0;       // changes with any input the capture saw
        bool wants_other_device = false;  // the user controls it, or the pointer is at its edge
    };

    // Whether the input is blocked. Once it is, it stays so while an app that
    // hides input is in front and the capture sees nothing, so that pushing
    // against the edge again does not report it again. `app_hides_input` says
    // whether the app in front may hide input; it is asked only when input went
    // missing, or while the input is blocked.
    bool update(const Sample& sample, const std::function<bool()>& app_hides_input);

private:
    static constexpr int enough_samples = 2;  // in a row: a single one may have caught an event halfway

    std::optional<Sample> last_;
    int missed_samples_ = 0;
    bool blocked_ = false;
};

}  // namespace edgecross::core
