#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <utility>

#include <nlohmann/json.hpp>

namespace edgecross::app {

// link.json, as the Settings screen changes it (docs/settings.md). Thread-safe.
class SettingsFile {
public:
    explicit SettingsFile(std::filesystem::path file) : file_(std::move(file)) {}

    // The file's JSON object; empty if there is no file. Throws
    // std::runtime_error if it cannot be read or is not a JSON object.
    [[nodiscard]] nlohmann::json read() const;
    // Replaces the file in one piece. Throws std::runtime_error.
    void write(const nlohmann::json& contents);
    // Counts the writes, so the link can tell when to apply them.
    [[nodiscard]] std::uint64_t generation() const { return generation_.load(); }

private:
    const std::filesystem::path file_;
    mutable std::mutex mutex_;
    std::atomic<std::uint64_t> generation_{0};
};

}  // namespace edgecross::app
