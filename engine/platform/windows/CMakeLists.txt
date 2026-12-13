# engine/platform/windows: keyboard and mouse capture with low-level hooks.
add_library(edgecross_platform_windows src/windows_capture.cpp)
add_library(edgecross::platform_windows ALIAS edgecross_platform_windows)

target_include_directories(edgecross_platform_windows PUBLIC include)
target_link_libraries(edgecross_platform_windows
  PUBLIC edgecross::core
  PRIVATE user32 edgecross_warnings)
target_compile_definitions(edgecross_platform_windows PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX OEMRESOURCE)

if(EDGECROSS_BUILD_TESTS)
  # Injects real (harmless) input into the desktop, so it only runs when
  # EDGECROSS_INPUT_TESTS=1 is set; see docs/windows-capture.md.
  add_executable(edgecross_platform_windows_tests tests/windows_capture_test.cpp)
  target_link_libraries(edgecross_platform_windows_tests
    PRIVATE edgecross::platform_windows user32 GTest::gtest_main edgecross_warnings)
  target_compile_definitions(edgecross_platform_windows_tests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
  gtest_discover_tests(edgecross_platform_windows_tests)
endif()
