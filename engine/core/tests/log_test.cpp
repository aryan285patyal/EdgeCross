#include "edgecross/core/log.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <string>
#include <vector>

namespace edgecross::core {
namespace {

namespace fs = std::filesystem;

class TempFolder {
public:
    TempFolder() : path_(fs::temp_directory_path() / ("edgecross-log-" + std::to_string(std::random_device{}()))) {}
    ~TempFolder() {
        std::error_code error;
        fs::remove_all(path_, error);
    }
    [[nodiscard]] const fs::path& path() const { return path_; }

private:
    fs::path path_;
};

std::string read(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

TEST(Log, FormatsOneLineWithTheTimeInUtc) {
    const auto at = std::chrono::sys_days{std::chrono::year{2026} / 12 / 15} + std::chrono::hours{9} +
                    std::chrono::minutes{30} + std::chrono::milliseconds{123};
    EXPECT_EQ(format_log_line(at, LogLevel::warning, "Lost Ubuntu\nagain"),
              "2026-12-15T09:30:00.123Z warning Lost Ubuntu again\n");
}

TEST(Log, SendsLinesToTheSinkUntilItIsRemoved) {
    std::vector<std::string> lines;
    set_log_sink([&](LogLevel level, std::string_view text) {
        lines.push_back(std::string(to_string(level)) + " " + std::string(text));
    });
    log_info("Connected to Ubuntu.");
    log_error("Cannot listen.");
    set_log_sink({});
    log_info("Nobody reads this.");
    EXPECT_EQ(lines, (std::vector<std::string>{"info Connected to Ubuntu.", "error Cannot listen."}));
}

TEST(Log, ASinkThatThrowsDoesNotStopTheEngine) {
    set_log_sink([](LogLevel, std::string_view) { throw std::runtime_error("disk full"); });
    EXPECT_NO_THROW(log_info("Still running."));
    set_log_sink({});
}

TEST(RotatingLog, CreatesTheFolderAndAppends) {
    const TempFolder folder;
    const fs::path file = folder.path() / "logs" / "engine.log";
    {
        RotatingLog log(file);
        log.write("one\n");
    }
    RotatingLog log(file);
    log.write("two\n");
    EXPECT_EQ(read(file), "one\ntwo\n");
    EXPECT_EQ(log.files(), std::vector<fs::path>{file});
}

TEST(RotatingLog, KeepsTheNewestLinesWithinTheLimit) {
    const TempFolder folder;
    const fs::path file = folder.path() / "engine.log";
    RotatingLog log(file, {.file_size = 10, .old_files = 2});
    for (const char* line : {"line 1\n", "line 2\n", "line 3\n", "line 4\n", "line 5\n"}) log.write(line);
    EXPECT_EQ(read(file), "line 5\n");
    EXPECT_EQ(read(folder.path() / "engine.1.log"), "line 4\n");
    EXPECT_EQ(read(folder.path() / "engine.2.log"), "line 3\n");
    EXPECT_FALSE(fs::exists(folder.path() / "engine.3.log"));
    const std::vector<fs::path> files{folder.path() / "engine.2.log", folder.path() / "engine.1.log", file};
    EXPECT_EQ(log.files(), files);
}

TEST(RotatingLog, PutsSeveralLinesInOneFileWhenTheyFit) {
    const TempFolder folder;
    const fs::path file = folder.path() / "engine.log";
    RotatingLog log(file, {.file_size = 16, .old_files = 1});
    for (const char* line : {"aaaa\n", "bbbb\n", "cccc\n", "dddd\n"}) log.write(line);
    EXPECT_EQ(read(folder.path() / "engine.1.log"), "aaaa\nbbbb\ncccc\n");
    EXPECT_EQ(read(file), "dddd\n");
}

}  // namespace
}  // namespace edgecross::core
