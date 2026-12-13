# engine/platform: OS-specific input and display code, one folder per OS.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_subdirectory(linux)
endif()
