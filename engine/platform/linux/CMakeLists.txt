# engine/platform/linux: input injection through the XDG RemoteDesktop portal
# (libportal) and libei. Needs: libei-dev libportal-dev pkg-config.
find_package(PkgConfig REQUIRED)
pkg_check_modules(LIBEI REQUIRED IMPORTED_TARGET libei-1.0>=1.0)
pkg_check_modules(LIBPORTAL REQUIRED IMPORTED_TARGET libportal>=0.9)

add_library(edgecross_platform_linux
  src/evdev_keymap.cpp
  src/restore_token_file.cpp
  src/desktop_info.cpp
  src/monitors.cpp
  src/portal_injector.cpp)
add_library(edgecross::platform_linux ALIAS edgecross_platform_linux)

target_include_directories(edgecross_platform_linux PUBLIC include)
target_link_libraries(edgecross_platform_linux
  PUBLIC edgecross::core
  PRIVATE PkgConfig::LIBEI PkgConfig::LIBPORTAL edgecross_warnings)

if(EDGECROSS_BUILD_TESTS)
  # Only the parts that need no desktop session; the portal itself is tested by hand
  # (docs/linux-injection.md).
  add_executable(edgecross_platform_linux_tests
    tests/display_config_test.cpp
    tests/evdev_keymap_test.cpp
    tests/restore_token_file_test.cpp)
  target_link_libraries(edgecross_platform_linux_tests
    PRIVATE edgecross::platform_linux PkgConfig::LIBPORTAL GTest::gtest_main edgecross_warnings)
  target_include_directories(edgecross_platform_linux_tests PRIVATE src)
  gtest_discover_tests(edgecross_platform_linux_tests)
endif()
