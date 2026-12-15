#include "settings_file.hpp"

#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <system_error>

namespace edgecross::app {

namespace fs = std::filesystem;

namespace {

std::string utf8(const fs::path& path) {
    const std::u8string text = path.u8string();
    return {text.begin(), text.end()};
}

}  // namespace

nlohmann::json SettingsFile::read() const {
    const std::lock_guard lock(mutex_);
    std::error_code ignored;
    if (!fs::exists(file_, ignored)) return nlohmann::json::object();
    std::ifstream in(file_, std::ios::binary);
    if (!in) throw std::runtime_error("Cannot read " + utf8(file_) + ".");
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    nlohmann::json contents = nlohmann::json::parse(text, nullptr, /*allow_exceptions=*/false);
    if (!contents.is_object()) {
        throw std::runtime_error(utf8(file_) + " is not a JSON object, so EdgeCross does not change it. Fix or delete it.");
    }
    return contents;
}

// In one piece, so a crash never leaves half a file.
void SettingsFile::write(const nlohmann::json& contents) {
    {
        const std::lock_guard lock(mutex_);
        std::error_code error;
        fs::create_directories(file_.parent_path(), error);
        fs::path temporary = file_;
        temporary += ".new";
        {
            std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
            out << contents.dump(2) << '\n';
            out.close();
            if (!out) throw std::runtime_error("Cannot write " + utf8(temporary) + ".");
        }
        fs::rename(temporary, file_, error);
        if (error) throw std::runtime_error("Cannot write " + utf8(file_) + ": " + error.message() + ".");
    }
    generation_.fetch_add(1);
}

}  // namespace edgecross::app
