#pragma once

#include <string>

namespace edgecross::platform {

// Facts about the desktop session, for diagnostics and the injection findings.
// Unknown values are "unknown".
struct DesktopInfo {
    std::string session_type;             // $XDG_SESSION_TYPE, e.g. "wayland"
    std::string current_desktop;          // $XDG_CURRENT_DESKTOP, e.g. "ubuntu:GNOME"
    std::string gnome_shell_version;      // org.gnome.Shell ShellVersion
    std::string remote_desktop_version;   // org.freedesktop.portal.RemoteDesktop version
    std::string remote_desktop_devices;   // AvailableDeviceTypes, e.g. "keyboard, pointer"
};

[[nodiscard]] DesktopInfo read_desktop_info();

// Whether GNOME's lock screen is shown. False if GNOME does not answer.
[[nodiscard]] bool screen_locked();

}  // namespace edgecross::platform
