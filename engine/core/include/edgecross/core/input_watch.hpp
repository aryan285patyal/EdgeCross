#pragma once

#include <cstdint>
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
        std::uint64_t last_input = 0;      // changes with any input of the user
        std::uint64_t captured = 0;        // changes with any input the capture saw
        bool may_hide_input = false;       // an app that may hide the input is in front
        bool wants_other_device = false;   // the user controls it, or pushes against its edge
    };

    // Whether the input is blocked. It stays so while the same app is in front
    // and the capture sees nothing.
    bool update(const Sample& sample);

private:
    static constexpr int enough_samples = 2;  // a single one may have caught an event halfway

    std::optional<Sample> last_;
    int hidden_samples_ = 0;
    bool blocked_ = false;
};

}  // namespace edgecross::core
