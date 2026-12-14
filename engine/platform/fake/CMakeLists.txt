# engine/platform/fake: simulated input instead of a real keyboard, mouse and
# desktop, on every OS (docs/testing.md).
add_library(edgecross_platform_fake
  src/event_text.cpp
  src/fake_capture.cpp
  src/fake_desktop.cpp)
add_library(edgecross::platform_fake ALIAS edgecross_platform_fake)

target_include_directories(edgecross_platform_fake PUBLIC include)
target_link_libraries(edgecross_platform_fake
  PUBLIC edgecross::core
  PRIVATE edgecross_warnings)

if(EDGECROSS_BUILD_TESTS)
  add_executable(edgecross_platform_fake_tests
    tests/event_text_test.cpp
    tests/fake_capture_test.cpp
    tests/fake_desktop_test.cpp)
  target_link_libraries(edgecross_platform_fake_tests
    PRIVATE edgecross::platform_fake GTest::gtest_main edgecross_warnings)
  # The fakes that engine/core's tests use.
  target_include_directories(edgecross_platform_fake_tests PRIVATE ${PROJECT_SOURCE_DIR}/engine/core/tests)
  gtest_discover_tests(edgecross_platform_fake_tests)
endif()
