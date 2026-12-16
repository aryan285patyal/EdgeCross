# engine/platform/windows: keyboard and mouse capture with low-level hooks, the
# monitors, the tray icon, autostart and the clipboard.
add_library(edgecross_platform_windows
  src/autostart.cpp
  src/clipboard_formats.cpp
  src/launch.cpp
  src/paths.cpp
  src/monitors.cpp
  src/tray.cpp
  src/windows_capture.cpp
  src/windows_clipboard.cpp
  src/elevation.cpp)
add_library(edgecross::platform_windows ALIAS edgecross_platform_windows)

target_include_directories(edgecross_platform_windows PUBLIC include)
target_link_libraries(edgecross_platform_windows
  PUBLIC edgecross::core
  PRIVATE user32 gdi32 shcore shell32 advapi32 ole32 windowscodecs edgecross_warnings)
target_compile_definitions(edgecross_platform_windows PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX OEMRESOURCE)

if(EDGECROSS_BUILD_TESTS)
  # windows_capture_test injects real (harmless) input into the desktop, so it
  # only runs when EDGECROSS_INPUT_TESTS=1 is set; see docs/windows-capture.md.
  # windows_clipboard_test replaces what the user copied, so it only runs when
  # EDGECROSS_CLIPBOARD_TESTS=1 is set.
  add_executable(edgecross_platform_windows_tests
    tests/autostart_test.cpp
    tests/clipboard_formats_test.cpp
    tests/monitors_test.cpp
    tests/tray_test.cpp
    tests/warp_filter_test.cpp
    tests/windows_capture_test.cpp
    tests/windows_clipboard_test.cpp)
  target_link_libraries(edgecross_platform_windows_tests
    PRIVATE edgecross::platform_windows user32 advapi32 GTest::gtest_main edgecross_warnings)
  target_include_directories(edgecross_platform_windows_tests PRIVATE src)
  target_compile_definitions(edgecross_platform_windows_tests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
  gtest_discover_tests(edgecross_platform_windows_tests)
endif()
