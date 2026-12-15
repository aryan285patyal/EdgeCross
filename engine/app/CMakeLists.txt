# engine/app: the edgecross-engine executable.
configure_file(version.hpp.in ${CMAKE_CURRENT_BINARY_DIR}/generated/edgecross/version.hpp @ONLY)

add_executable(edgecross_engine
  main.cpp
  autostart_command.cpp
  background_engine.cpp
  capture_test_command.cpp
  fake_link.cpp
  inject_test_command.cpp
  link_command.cpp
  link_runner.cpp
  local_api.cpp
  paired_store.cpp
  pairing_runner.cpp
  discovery_runner.cpp
  layout_store.cpp
  settings_file.cpp
  real_link.cpp
  settings_app.cpp
  stop_request.cpp)
set_target_properties(edgecross_engine PROPERTIES OUTPUT_NAME edgecross-engine)
target_include_directories(edgecross_engine PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
target_link_libraries(edgecross_engine
  PRIVATE edgecross::core edgecross::ipc edgecross::net edgecross::platform_fake edgecross_warnings)
if(WIN32)
  target_sources(edgecross_engine PRIVATE engine.manifest)
  target_compile_definitions(edgecross_engine PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_libraries(edgecross_engine PRIVATE edgecross::platform_windows)
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  target_sources(edgecross_engine PRIVATE injection_failure.cpp)
  target_link_libraries(edgecross_engine PRIVATE edgecross::platform_linux)
endif()

# What a release installs (docs/release.md): the engine and the libraries from
# vcpkg that are not linked into it, in one folder, which the installers put
# next to the app.
#   cmake --install build/<preset> --prefix <folder>
set_target_properties(edgecross_engine PROPERTIES INSTALL_RPATH "$ORIGIN")
install(TARGETS edgecross_engine RUNTIME DESTINATION .)
find_package(msquic CONFIG REQUIRED)  # its target is only visible where it is found
install(IMPORTED_RUNTIME_ARTIFACTS msquic LIBRARY DESTINATION . RUNTIME DESTINATION .)
if(WIN32)
  install(FILES $<TARGET_RUNTIME_DLLS:edgecross_engine> DESTINATION .)
  # The Visual C++ runtime, which a fresh Windows may not have.
  set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION .)
  include(InstallRequiredSystemLibraries)
endif()
