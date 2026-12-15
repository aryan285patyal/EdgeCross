#include "edgecross/core/log.hpp"

#include <array>
#include <cstdio>
#include <memory>
#include <system_error>
#include <utility>

namespace edgecross::core {

namespace fs = std::filesystem;

namespace {

std::mutex sink_mutex;
std::shared_ptr<const LogSink> current_sink;

}  // namespace

std::string_view to_string(LogLevel level) {
    switch (level) {
        case LogLevel::info:
            return "info";
        case LogLevel::warning:
            return "warning";
        case LogLevel::error:
            return "error";
    }
    return "info";
}

void set_log_sink(LogSink sink) {
    auto shared = sink ? std::make_shared<const LogSink>(std::move(sink)) : nullptr;
    const std::lock_guard lock(sink_mutex);
    current_sink = std::move(shared);
}

void log(LogLevel level, std::string_view text) {
    std::shared_ptr<const LogSink> sink;
    {
        const std::lock_guard lock(sink_mutex);
        sink = current_sink;
    }
    if (!sink) return;
    try {
        (*sink)(level, text);
    } catch (...) {
        // A log that cannot be written must not stop the engine.
    }
}

std::string format_log_line(std::chrono::system_clock::time_point at, LogLevel level, std::string_view text) {
    using namespace std::chrono;
    const auto day = floor<days>(at);
    const year_month_day date(day);
    const hh_mm_ss time(floor<milliseconds>(at - day));
    std::array<char, 64> stamp{};
    std::snprintf(stamp.data(), stamp.size(), "%04d-%02u-%02uT%02d:%02d:%02d.%03dZ", static_cast<int>(date.year()),
                  static_cast<unsigned>(date.month()), static_cast<unsigned>(date.day()),
                  static_cast<int>(time.hours().count()), static_cast<int>(time.minutes().count()),
                  static_cast<int>(time.seconds().count()), static_cast<int>(time.subseconds().count()));
    std::string line = stamp.data();
    line += ' ';
    line += to_string(level);
    line += ' ';
    for (const char c : text) line += (c == '\n' || c == '\r') ? ' ' : c;
    line += '\n';
    return line;
}

RotatingLog::RotatingLog(fs::path file, Limits limits) : file_(std::move(file)), limits_(limits) {}

fs::path RotatingLog::old_file(int number) const {
    fs::path name = file_.stem();
    name += "." + std::to_string(number);
    name += file_.extension();
    return file_.parent_path() / name;
}

void RotatingLog::open() {
    std::error_code error;
    fs::create_directories(file_.parent_path(), error);
    out_.open(file_, std::ios::binary | std::ios::app);
    const auto size = fs::file_size(file_, error);
    size_ = error ? 0 : size;
}

void RotatingLog::rotate() {
    out_.close();
    std::error_code error;
    fs::remove(old_file(limits_.old_files), error);
    for (int number = limits_.old_files - 1; number >= 1; --number) {
        if (fs::exists(old_file(number), error)) fs::rename(old_file(number), old_file(number + 1), error);
    }
    if (limits_.old_files > 0) {
        fs::rename(file_, old_file(1), error);
    } else {
        fs::remove(file_, error);
    }
}

void RotatingLog::write(std::string_view line) {
    const std::lock_guard lock(mutex_);
    try {
        if (!out_.is_open()) open();
        if (size_ > 0 && size_ + line.size() > limits_.file_size) {
            rotate();
            open();
        }
        out_.write(line.data(), static_cast<std::streamsize>(line.size()));
        out_.flush();
        if (out_) size_ += line.size();
    } catch (...) {
        // The disk is full or the folder is gone: drop the line.
    }
}

std::vector<fs::path> RotatingLog::files() const {
    const std::lock_guard lock(mutex_);
    std::vector<fs::path> found;
    std::error_code error;
    for (int number = limits_.old_files; number >= 1; --number) {
        if (fs::exists(old_file(number), error)) found.push_back(old_file(number));
    }
    if (fs::exists(file_, error)) found.push_back(file_);
    return found;
}

}  // namespace edgecross::core
