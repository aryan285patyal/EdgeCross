#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

// The engine's log (docs/diagnostics.md). It records what happens to the link:
// connections, switches between the devices and errors. It never records key
// codes, typed text or the clipboard: nothing that handles input calls it.
namespace edgecross::core {

enum class LogLevel { info, warning, error };

[[nodiscard]] std::string_view to_string(LogLevel level);

// Receives every line. Called on any thread; must not call log() itself.
using LogSink = std::function<void(LogLevel, std::string_view)>;

// Where log() writes from now on; an empty sink drops the lines. Thread-safe.
void set_log_sink(LogSink sink);

// Writes one line to the sink, if there is one. Thread-safe; never throws.
void log(LogLevel level, std::string_view text);
inline void log_info(std::string_view text) { log(LogLevel::info, text); }
inline void log_warning(std::string_view text) { log(LogLevel::warning, text); }
inline void log_error(std::string_view text) { log(LogLevel::error, text); }

// "2026-12-15T09:30:00.123Z warning text\n", on one line whatever the text is.
[[nodiscard]] std::string format_log_line(std::chrono::system_clock::time_point at, LogLevel level,
                                          std::string_view text);

// A log file that never grows past a size: when the next line would not fit,
// engine.log becomes engine.1.log, engine.1.log becomes engine.2.log, and so
// on, and the oldest one is deleted. Thread-safe; never throws.
class RotatingLog {
public:
    struct Limits {
        std::uintmax_t file_size = 1024 * 1024;  // bytes in one file
        int old_files = 2;                       // kept next to the current one
    };

    // Creates the folder when it writes the first line.
    explicit RotatingLog(std::filesystem::path file, Limits limits);
    explicit RotatingLog(std::filesystem::path file) : RotatingLog(std::move(file), Limits{}) {}

    void write(std::string_view line);
    // The files there are, oldest first.
    [[nodiscard]] std::vector<std::filesystem::path> files() const;

private:
    [[nodiscard]] std::filesystem::path old_file(int number) const;
    void open();
    void rotate();

    const std::filesystem::path file_;
    const Limits limits_;
    mutable std::mutex mutex_;
    std::ofstream out_;
    std::uintmax_t size_ = 0;
};

}  // namespace edgecross::core
