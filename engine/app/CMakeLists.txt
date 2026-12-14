# engine/app: the edgecross-engine executable.
configure_file(version.hpp.in ${CMAKE_CURRENT_BINARY_DIR}/generated/edgecross/version.hpp @ONLY)

add_executable(edgecross_engine
  main.cpp
  capture_test_command.cpp
  fake_link.cpp
  inject_test_command.cpp
  link_command.cpp
  link_runner.cpp
  stop_request.cpp)
set_target_properties(edgecross_engine PROPERTIES OUTPUT_NAME edgecross-engine)
target_include_directories(edgecross_engine PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
target_link_libraries(edgecross_engine
  PRIVATE edgecross::core edgecross::ipc edgecross::net edgecross::platform_fake edgecross_warnings)
if(WIN32)
  target_compile_definitions(edgecross_engine PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_libraries(edgecross_engine PRIVATE edgecross::platform_windows)
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  target_sources(edgecross_engine PRIVATE injection_failure.cpp)
  target_link_libraries(edgecross_engine PRIVATE edgecross::platform_linux)
endif()
