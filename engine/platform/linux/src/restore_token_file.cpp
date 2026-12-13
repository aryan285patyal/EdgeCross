#include "edgecross/platform/restore_token_file.hpp"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <system_error>

namespace edgecross::platform {

namespace fs = std::filesystem;

namespace {

std::string trim(std::string text) {
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

}  // namespace

RestoreTokenFile::RestoreTokenFile(fs::path path) : path_(std::move(path)) {}

fs::path RestoreTokenFile::default_path(const char* xdg_state_home, const char* home) {
    fs::path base;
    if (xdg_state_home != nullptr && *xdg_state_home != '\0') {
        base = xdg_state_home;
    } else if (home != nullptr && *home != '\0') {
        base = fs::path(home) / ".local" / "state";
    } else {
        throw std::runtime_error("neither XDG_STATE_HOME nor HOME is set");
    }
    return base / "edgecross" / "remote-desktop.token";
}

fs::path RestoreTokenFile::default_path() {
    return default_path(std::getenv("XDG_STATE_HOME"), std::getenv("HOME"));
}

std::optional<std::string> RestoreTokenFile::load() const {
    std::ifstream in(path_);
    if (!in) return std::nullopt;
    std::ostringstream content;
    content << in.rdbuf();
    std::string token = trim(content.str());
    if (token.empty()) return std::nullopt;
    return token;
}

void RestoreTokenFile::save(std::string_view token) const {
    std::error_code ignored;
    if (token.empty()) {
        fs::remove(path_, ignored);
        return;
    }

    const fs::path directory = path_.parent_path();
    fs::create_directories(directory);
    fs::permissions(directory, fs::perms::owner_all, fs::perm_options::replace);

    // Write a private (0600 from creation) temporary file, then rename it over
    // the old token so a crash never leaves a half-written token behind.
    const fs::path temporary = path_.string() + ".tmp";
    const int fd = ::open(temporary.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) throw std::system_error(errno, std::generic_category(), "open " + temporary.string());
    ::fchmod(fd, 0600);  // in case the file already existed with other permissions
    const std::string content = std::string(token) + "\n";
    std::size_t written = 0;
    while (written < content.size()) {
        const ssize_t n = ::write(fd, content.data() + written, content.size() - written);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) {
            const int error = errno;
            ::close(fd);
            fs::remove(temporary, ignored);
            throw std::system_error(error, std::generic_category(), "write " + temporary.string());
        }
        written += static_cast<std::size_t>(n);
    }
    const bool synced = ::fsync(fd) == 0;
    const int sync_error = errno;
    if (::close(fd) != 0 || !synced) {
        const int error = synced ? errno : sync_error;
        fs::remove(temporary, ignored);
        throw std::system_error(error, std::generic_category(), "save " + temporary.string());
    }
    std::error_code rename_error;
    fs::rename(temporary, path_, rename_error);
    if (rename_error) {
        fs::remove(temporary, ignored);
        throw fs::filesystem_error("cannot replace the restore token", temporary, path_, rename_error);
    }
}

}  // namespace edgecross::platform
