# engine/platform/linux: input injection and the clipboard through the XDG
# RemoteDesktop portal (over GDBus) and libei, the tray icon and autostart.
# Needs: libei-dev libglib2.0-dev pkg-config, and dbus-daemon for the tests.
find_package(PkgConfig REQUIRED)
pkg_check_modules(LIBEI REQUIRED IMPORTED_TARGET libei-1.0>=1.0)
pkg_check_modules(GIO REQUIRED IMPORTED_TARGET gio-2.0 gio-unix-2.0)

add_library(edgecross_platform_linux
  src/autostart.cpp
  src/evdev_keymap.cpp
  src/launch.cpp
  src/paths.cpp
  src/restore_token_file.cpp
  src/desktop_info.cpp
  src/monitors.cpp
  src/portal_clipboard.cpp
  src/portal_injector.cpp
  src/portal_session.cpp
  src/tray.cpp)
add_library(edgecross::platform_linux ALIAS edgecross_platform_linux)

target_include_directories(edgecross_platform_linux PUBLIC include)
target_link_libraries(edgecross_platform_linux
  PUBLIC edgecross::core
  PRIVATE PkgConfig::LIBEI PkgConfig::GIO edgecross_warnings)

if(EDGECROSS_BUILD_TESTS)
  # The portal session and clipboard are tested against a fake portal; GNOME's
  # own portal and EIS server are tested by hand (docs/linux-injection.md).
  add_executable(edgecross_platform_linux_tests
    tests/autostart_test.cpp
    tests/display_config_test.cpp
    tests/evdev_keymap_test.cpp
    tests/portal_test.cpp
    tests/restore_token_file_test.cpp
    tests/tray_test.cpp)
  target_link_libraries(edgecross_platform_linux_tests
    PRIVATE edgecross::platform_linux PkgConfig::GIO GTest::gtest_main edgecross_warnings)
  target_include_directories(edgecross_platform_linux_tests PRIVATE src)
  gtest_discover_tests(edgecross_platform_linux_tests)
endif()
