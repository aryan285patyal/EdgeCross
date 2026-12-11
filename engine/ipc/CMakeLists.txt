# engine/ipc: the engine's local API transport for the UI.
add_library(edgecross_ipc src/endpoint.cpp)
add_library(edgecross::ipc ALIAS edgecross_ipc)

if(WIN32)
  target_sources(edgecross_ipc PRIVATE src/server_windows.cpp)
  target_compile_definitions(edgecross_ipc PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
  target_link_libraries(edgecross_ipc PRIVATE advapi32)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  target_sources(edgecross_ipc PRIVATE src/server_linux.cpp)
  find_package(Threads REQUIRED)
  target_link_libraries(edgecross_ipc PUBLIC Threads::Threads)
else()
  message(FATAL_ERROR "engine/ipc: ${CMAKE_SYSTEM_NAME} is not supported yet")
endif()

target_include_directories(edgecross_ipc PUBLIC include)
target_link_libraries(edgecross_ipc
  PUBLIC edgecross::core
  PRIVATE edgecross_warnings)

if(EDGECROSS_BUILD_TESTS)
  add_executable(edgecross_ipc_tests tests/endpoint_test.cpp tests/server_test.cpp)
  target_link_libraries(edgecross_ipc_tests
    PRIVATE edgecross::ipc GTest::gtest_main edgecross_warnings)
  gtest_discover_tests(edgecross_ipc_tests)
endif()
