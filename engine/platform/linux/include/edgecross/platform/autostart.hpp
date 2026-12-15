#pragma once

#include <filesystem>

namespace edgecross::platform {

// Starts a program whenever the user logs in, through a desktop file in the
// XDG autostart folder.
class Autostart {
public:
    // $XDG_CONFIG_HOME/autostart, falling back to ~/.config/autostart.
    Autostart();
    // Tests use another folder than the real one.
    explicit Autostart(const std::filesystem::path& folder);

    // These throw std::runtime_error if the file cannot be changed.
    void enable(const std::filesystem::path& program) const;
    void disable() const;
    [[nodiscard]] bool enabled() const;

private:
    std::filesystem::path file_;
};

}  // namespace edgecross::platform
