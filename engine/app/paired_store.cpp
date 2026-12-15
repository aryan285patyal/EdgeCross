#include "paired_store.hpp"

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

}  // namespace

PairedStore::PairedStore(fs::path file) : file_(std::move(file)) {
    std::error_code error;
    if (!fs::exists(file_, error)) return;
    std::ifstream in(file_, std::ios::binary);
    if (!in) throw std::runtime_error("cannot read " + utf8(file_));
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    try {
        devices_ = core::parse_paired_devices(text);
    } catch (const std::invalid_argument& problem) {
        throw std::runtime_error("cannot use " + utf8(file_) + ": " + problem.what());
    }
}

std::vector<core::PairedDevice> PairedStore::devices() const {
    const std::lock_guard lock(mutex_);
    return devices_;
}

void PairedStore::add(core::PairedDevice device) {
    const std::lock_guard lock(mutex_);
    core::add_paired_device(devices_, std::move(device));
    ++generation_;
    save();
}

std::optional<core::PairedDevice> PairedStore::remove(const std::string& id) {
    const std::lock_guard lock(mutex_);
    auto removed = core::remove_paired_device(devices_, id);
    if (removed) {
        ++generation_;
        save();
    }
    return removed;
}

bool PairedStore::set_address(const std::string& id, const core::ConnectTo& address) {
    const std::lock_guard lock(mutex_);
    for (core::PairedDevice& device : devices_) {
        if (core::device_id(device.certificate) != id || device.address == address) continue;
        device.address = address;
        ++generation_;
        save();
        return true;
    }
    return false;
}

std::uint64_t PairedStore::generation() const {
    const std::lock_guard lock(mutex_);
    return generation_;
}

// In one piece, so a crash never leaves half a file.
void PairedStore::save() const {
    std::error_code error;
    fs::create_directories(file_.parent_path(), error);
    fs::path temporary = file_;
    temporary += ".new";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        out << core::paired_devices_json(devices_);
        out.close();
        if (!out) throw std::runtime_error("cannot write " + utf8(temporary));
    }
    fs::rename(temporary, file_, error);
    if (error) throw std::runtime_error("cannot write " + utf8(file_) + ": " + error.message());
}

}  // namespace edgecross::app
