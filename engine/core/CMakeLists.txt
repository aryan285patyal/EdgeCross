# engine/core: the engine's logic, with NO operating-system code.
# Anything that includes an OS header belongs in engine/platform, engine/net or engine/ipc.
add_library(edgecross_core
  src/json_rpc.cpp
  src/ipc_session.cpp
  src/line_buffer.cpp
  src/input.cpp
  src/inject_test.cpp
  src/scancode.cpp
  src/hotkey.cpp
  src/monitor.cpp
  src/layout.cpp
  src/remote_mode.cpp
  src/frame.cpp
  src/pem.cpp
  src/link_config.cpp
  src/link_session.cpp
  src/input_link.cpp
  src/peer_link.cpp
  src/clipboard.cpp
  src/clipboard_sync.cpp
  src/controller.cpp
  src/controlled.cpp
  src/tray.cpp
  src/input_watch.cpp
  src/problem.cpp
  src/crypto.cpp
  src/pairing.cpp
  src/paired_devices.cpp
  src/pairing_api.cpp
  src/discovery.cpp
  src/shared_layout.cpp
  src/layout_api.cpp
  src/monitor_watch.cpp
  src/settings_api.cpp
  src/log.cpp
  src/diagnostics.cpp)
add_library(edgecross::core ALIAS edgecross_core)

find_package(OpenSSL REQUIRED)

target_include_directories(edgecross_core PUBLIC include)
target_link_libraries(edgecross_core
  PUBLIC nlohmann_json::nlohmann_json edgecross::proto
  PRIVATE OpenSSL::Crypto edgecross_warnings)

if(EDGECROSS_BUILD_TESTS)
  add_executable(edgecross_core_tests
    tests/line_buffer_test.cpp
    tests/json_rpc_test.cpp
    tests/ipc_session_test.cpp
    tests/input_test.cpp
    tests/inject_test_test.cpp
    tests/scancode_test.cpp
    tests/hotkey_test.cpp
    tests/monitor_test.cpp
    tests/layout_test.cpp
    tests/remote_mode_test.cpp
    tests/edge_switch_test.cpp
    tests/bounded_queue_test.cpp
    tests/frame_test.cpp
    tests/pem_test.cpp
    tests/link_config_test.cpp
    tests/link_session_test.cpp
    tests/input_link_test.cpp
    tests/control_test.cpp
    tests/tray_test.cpp
    tests/input_watch_test.cpp
    tests/problem_test.cpp
    tests/crypto_test.cpp
    tests/pairing_test.cpp
    tests/paired_devices_test.cpp
    tests/pairing_api_test.cpp
    tests/discovery_test.cpp
    tests/shared_layout_test.cpp
    tests/layout_api_test.cpp
    tests/monitor_watch_test.cpp
    tests/settings_api_test.cpp
    tests/log_test.cpp
    tests/diagnostics_test.cpp)
  target_link_libraries(edgecross_core_tests
    PRIVATE edgecross::core GTest::gtest_main edgecross_warnings)
  gtest_discover_tests(edgecross_core_tests)

  # Guard rail: core must stay free of OS-specific code. The fixture tests
  # prove the check itself catches violations.
  set(os_check ${PROJECT_SOURCE_DIR}/cmake/check_no_os_code.cmake)
  set(os_fixtures ${PROJECT_SOURCE_DIR}/cmake/tests)
  add_test(NAME core_has_no_os_code
    COMMAND ${CMAKE_COMMAND} -DDIR=${CMAKE_CURRENT_SOURCE_DIR} -P ${os_check})
  add_test(NAME os_code_check_passes_clean_code
    COMMAND ${CMAKE_COMMAND} -DDIR=${os_fixtures}/os_guard_clean -P ${os_check})
  add_test(NAME os_code_check_catches_os_headers
    COMMAND ${CMAKE_COMMAND} -DDIR=${os_fixtures}/os_guard_header -P ${os_check})
  add_test(NAME os_code_check_catches_os_ifdefs
    COMMAND ${CMAKE_COMMAND} -DDIR=${os_fixtures}/os_guard_ifdef -P ${os_check})
  set_tests_properties(os_code_check_catches_os_headers os_code_check_catches_os_ifdefs
    PROPERTIES PASS_REGULAR_EXPRESSION "OS-specific code found.*bad\\.cpp")
endif()
