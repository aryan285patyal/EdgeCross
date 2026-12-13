# engine/platform: OS-specific input and display code, one folder per OS.
if(WIN32)
  add_subdirectory(windows)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_subdirectory(linux)
endif()
