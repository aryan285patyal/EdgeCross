#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace edgecross::platform {

// Where the RemoteDesktop portal's restore token is kept between runs. The
// token lets the engine skip GNOME's permission prompt, so the file is only
// readable by its owner (0600, in a 0700 directory).
class RestoreTokenFile {
public:
    explicit RestoreTokenFile(std::filesystem::path path);

    // $XDG_STATE_HOME/edgecross/remote-desktop.token, falling back to
    // $HOME/.local/state/edgecross/remote-desktop.token.
    [[nodiscard]] static std::filesystem::path default_path(const char* xdg_state_home,
                                                            const char* home);
    [[nodiscard]] static std::filesystem::path default_path();

    // The saved token, or nullopt if there is none.
    [[nodiscard]] std::optional<std::string> load() const;

    // Replaces the saved token atomically. An empty token deletes the file.
    void save(std::string_view token) const;

    [[nodiscard]] const std::filesystem::path& path() const noexcept { return path_; }

private:
    std::filesystem::path path_;
};

}  // namespace edgecross::platform
