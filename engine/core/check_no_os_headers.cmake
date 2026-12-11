# Fails if any file in engine/core includes an operating-system header.
# Run with: cmake -DCORE_DIR=<path to engine/core> -P check_no_os_headers.cmake
file(GLOB_RECURSE core_files "${CORE_DIR}/*.hpp" "${CORE_DIR}/*.cpp")

set(forbidden
  "windows\\.h" "winsock" "ws2tcpip" "winuser" "winbase"
  "unistd\\.h" "sys/" "netinet/" "arpa/" "poll\\.h" "fcntl\\.h" "pthread\\.h"
  "libei" "libportal" "dbus" "X11/" "wayland")

set(violations "")
foreach(file IN LISTS core_files)
  file(STRINGS "${file}" includes REGEX "^[ \t]*#[ \t]*include")
  foreach(line IN LISTS includes)
    foreach(pattern IN LISTS forbidden)
      if(line MATCHES "${pattern}")
        string(APPEND violations "\n  ${file}: ${line}")
      endif()
    endforeach()
  endforeach()
endforeach()

if(violations)
  message(FATAL_ERROR "engine/core must not include OS-specific headers:${violations}")
endif()
message(STATUS "engine/core is free of OS-specific headers")
