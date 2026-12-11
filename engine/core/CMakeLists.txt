# engine/core: the engine's logic, with NO operating-system code.
# Anything that includes an OS header belongs in engine/platform, engine/net or engine/ipc.
add_library(edgecross_core
  src/json_rpc.cpp
  src/ipc_session.cpp
  src/line_buffer.cpp)
add_library(edgecross::core ALIAS edgecross_core)

target_include_directories(edgecross_core PUBLIC include)
target_link_libraries(edgecross_core
  PUBLIC nlohmann_json::nlohmann_json
  PRIVATE edgecross_warnings)

if(EDGECROSS_BUILD_TESTS)
  add_executable(edgecross_core_tests
    tests/line_buffer_test.cpp
    tests/json_rpc_test.cpp
    tests/ipc_session_test.cpp)
  target_link_libraries(edgecross_core_tests
    PRIVATE edgecross::core GTest::gtest_main edgecross_warnings)
  gtest_discover_tests(edgecross_core_tests)

  # Guard rail: core must stay free of OS-specific headers.
  add_test(NAME core_has_no_os_headers
    COMMAND ${CMAKE_COMMAND} -DCORE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/check_no_os_headers.cmake)
endif()
