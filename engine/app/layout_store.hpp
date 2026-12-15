#pragma once

#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

#include "edgecross/core/shared_layout.hpp"

namespace edgecross::app {

// The shared layout and the known monitors in layout.json (docs/layout.md).
// Thread-safe.
class LayoutStore {
public:
    // Reads the file if it exists. A file that cannot be used is reported by
    // problem() and left alone until the next edit replaces it.
    explicit LayoutStore(std::filesystem::path file);

    [[nodiscard]] core::SharedLayout layout() const;
    [[nodiscard]] core::KnownMonitors known() const;
    // Changes whenever layout() does.
    [[nodiscard]] std::uint64_t generation() const;
    [[nodiscard]] std::string problem() const;

    // The user placed the monitors on `device`, now. Throws std::runtime_error if saving fails.
    void edit(core::LayoutConfig config, const std::string& device);
    // Keeps a layout from another device if it is newer. Returns whether it did.
    bool adopt(const core::SharedLayout& layout);
    // Remembers a device's monitors for the editor.
    void remember(const std::string& device, const std::vector<core::Monitor>& monitors);

private:
    void save();  // with mutex_ held; reports failures in problem_

    const std::filesystem::path file_;
    mutable std::mutex mutex_;
    core::LayoutFile contents_;
    std::uint64_t generation_ = 0;
    std::string problem_;
};

}  // namespace edgecross::app
