#include "edgecross/platform/launch.hpp"

#include <stdexcept>
#include <string>

#include "glib_helpers.hpp"

namespace edgecross::platform {

void launch(const std::filesystem::path& program, const std::vector<std::filesystem::path>& arguments) {
    std::vector<std::string> words{program.string()};
    for (const std::filesystem::path& argument : arguments) words.push_back(argument.string());
    std::vector<char*> argv;
    for (std::string& word : words) argv.push_back(word.data());
    argv.push_back(nullptr);

    GError* error = nullptr;
    if (!g_spawn_async(nullptr, argv.data(), nullptr, G_SPAWN_DEFAULT, nullptr, nullptr, nullptr, &error)) {
        throw std::runtime_error("cannot start " + words.front() + ": " + take_error_message(error));
    }
}

}  // namespace edgecross::platform
