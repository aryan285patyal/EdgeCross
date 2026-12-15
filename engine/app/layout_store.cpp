#include "layout_store.hpp"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace edgecross::app {

namespace fs = std::filesystem;

namespace {

std::string utf8(const fs::path& path) {
    const std::u8string text = path.u8string();
    return {text.begin(), text.end()};
}

std::uint64_t now_ms() {
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                          std::chrono::system_clock::now().time_since_epoch())
                                          .count());
}

}  // namespace

LayoutStore::LayoutStore(fs::path file) : file_(std::move(file)) {
    std::error_code error;
    if (!fs::exists(file_, error)) return;
    std::ifstream in(file_, std::ios::binary);
    if (!in) {
        problem_ = "Cannot read " + utf8(file_) + ".";
        return;
    }
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    try {
        contents_ = core::parse_layout_file(text);
    } catch (const std::invalid_argument& why) {
        problem_ = "Cannot use " + utf8(file_) + ": " + why.what() + ". Saving the layout again replaces it.";
    }
}

core::SharedLayout LayoutStore::layout() const {
    const std::lock_guard lock(mutex_);
    return contents_.layout;
}

core::KnownMonitors LayoutStore::known() const {
    const std::lock_guard lock(mutex_);
    return contents_.known;
}

std::uint64_t LayoutStore::generation() const {
    const std::lock_guard lock(mutex_);
    return generation_;
}

std::string LayoutStore::problem() const {
    const std::lock_guard lock(mutex_);
    return problem_;
}

void LayoutStore::edit(core::LayoutConfig config, const std::string& device) {
    const std::lock_guard lock(mutex_);
    // Never older than the layout it replaces, even if this clock is behind.
    const std::uint64_t at = std::max(now_ms(), contents_.layout.edited_at_ms + 1);
    contents_.layout = {std::move(config), at, device};
    ++generation_;
    save();
    if (!problem_.empty()) throw std::runtime_error(problem_);
}

bool LayoutStore::adopt(const core::SharedLayout& layout) {
    const std::lock_guard lock(mutex_);
    if (!core::replaces(layout, contents_.layout)) return false;
    contents_.layout = layout;
    ++generation_;
    save();
    return true;
}

void LayoutStore::remember(const std::string& device, const std::vector<core::Monitor>& monitors) {
    const std::lock_guard lock(mutex_);
    auto& known = contents_.known[device];
    if (known == monitors) return;
    known = monitors;
    save();
}

// In one piece, so a crash never leaves half a file.
void LayoutStore::save() {
    problem_.clear();
    std::error_code error;
    fs::create_directories(file_.parent_path(), error);
    fs::path temporary = file_;
    temporary += ".new";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        out << core::layout_file_json(contents_);
        out.close();
        if (!out) {
            problem_ = "Cannot write " + utf8(temporary) + ".";
            return;
        }
    }
    fs::rename(temporary, file_, error);
    if (error) problem_ = "Cannot write " + utf8(file_) + ": " + error.message() + ".";
}

}  // namespace edgecross::app
