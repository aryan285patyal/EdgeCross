#pragma once

#include <filesystem>
#include <string>

namespace edgecross::platform {

// Starts a program whenever the user signs in, through the "Run" key of the
// user's registry. Windows lists it in Task Manager, where the user can also
// switch it off.
class Autostart {
public:
    // Tests use another key than the real one.
    explicit Autostart(std::wstring key = LR"(Software\Microsoft\Windows\CurrentVersion\Run)");

    // These throw std::system_error if the registry refuses.
    void enable(const std::filesystem::path& program) const;
    void disable() const;
    [[nodiscard]] bool enabled() const;

private:
    std::wstring key_;
};

}  // namespace edgecross::platform
