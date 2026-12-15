#pragma once

#include <filesystem>
#include <vector>

namespace edgecross::platform {

// Starts another program, which keeps running when this one ends. Throws
// std::runtime_error if it cannot be started.
void launch(const std::filesystem::path& program, const std::vector<std::filesystem::path>& arguments);

}  // namespace edgecross::platform
