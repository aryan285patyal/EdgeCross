#pragma once

#include <filesystem>
#include <string>

namespace edgecross::platform {

// Starts a program whenever the user signs in, through the "Run" key of the
// user's registry. Windows lists it in Task Manager, where the user can also
// switch it off; Windows remembers that in another key.
class Autostart {
public:
    // Tests use other keys than the real ones.
    explicit Autostart(
        std::wstring run_key = LR"(Software\Microsoft\Windows\CurrentVersion\Run)",
        std::wstring approved_key = LR"(Software\Microsoft\Windows\CurrentVersion\Explorer\StartupApproved\Run)");

    // These throw std::system_error if the registry refuses.
    void enable(const std::filesystem::path& program) const;  // also if it was off in Task Manager
    void disable() const;
    [[nodiscard]] bool enabled() const;

private:
    std::wstring run_key_;
    std::wstring approved_key_;
};

}  // namespace edgecross::platform
