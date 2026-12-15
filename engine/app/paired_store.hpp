#pragma once

#include <cstdint>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "edgecross/core/paired_devices.hpp"

namespace edgecross::app {

// The paired devices in paired.json. Thread-safe.
class PairedStore {
public:
    // Reads the file if it exists. Throws std::runtime_error if it cannot.
    explicit PairedStore(std::filesystem::path file);

    [[nodiscard]] std::vector<core::PairedDevice> devices() const;
    // Both save the file. Throw std::runtime_error if that fails.
    void add(core::PairedDevice device);
    std::optional<core::PairedDevice> remove(const std::string& id);
    // Returns false if no paired device has this id, or it already had this address.
    bool set_address(const std::string& id, const core::ConnectTo& address);
    // Changes with every add(), remove() and set_address() that changed something.
    [[nodiscard]] std::uint64_t generation() const;

private:
    void save() const;  // with mutex_ held

    const std::filesystem::path file_;
    mutable std::mutex mutex_;
    std::vector<core::PairedDevice> devices_;
    std::uint64_t generation_ = 0;
};

}  // namespace edgecross::app
