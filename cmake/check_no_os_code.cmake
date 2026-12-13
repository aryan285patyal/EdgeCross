# Fails if any source file under DIR contains operating-system code: an OS
# header include or an OS-specific #if. engine/core must pass this check.
#
#   cmake -DDIR=<directory> -P check_no_os_code.cmake
if(NOT DEFINED DIR)
  message(FATAL_ERROR "usage: cmake -DDIR=<directory> -P check_no_os_code.cmake")
endif()

file(GLOB_RECURSE files "${DIR}/*.hpp" "${DIR}/*.h" "${DIR}/*.cpp" "${DIR}/*.cc")

# Matched against lower-cased lines, so <Windows.h> and <windows.h> both fail.
set(forbidden_includes
  "windows\\.h" "winsock" "ws2tcpip" "winuser\\.h" "winbase\\.h" "shlobj\\.h" "io\\.h"
  "process\\.h" "sddl\\.h" "lmcons\\.h"
  "unistd\\.h" "sys/" "netinet/" "arpa/" "poll\\.h" "fcntl\\.h" "pthread\\.h" "dlfcn\\.h"
  "signal\\.h" "libei" "libportal" "dbus" "x11/" "wayland" "corefoundation" "applicationservices")
set(forbidden_conditions "_win32" "_win64" "__linux__" "__apple__" "__unix__" "__gnu_linux__")

set(violations "")
foreach(file IN LISTS files)
  file(STRINGS "${file}" directives REGEX "^[ \t]*#[ \t]*(include|if|ifdef|ifndef|elif)")
  foreach(line IN LISTS directives)
    string(TOLOWER "${line}" lower)
    if(lower MATCHES "^[ \t]*#[ \t]*include")
      set(patterns ${forbidden_includes})
    else()
      set(patterns ${forbidden_conditions})
    endif()
    foreach(pattern IN LISTS patterns)
      if(lower MATCHES "${pattern}")
        string(APPEND violations "\n  ${file}: ${line}")
        break()
      endif()
    endforeach()
  endforeach()
endforeach()

if(violations)
  message(FATAL_ERROR "OS-specific code found (engine/core must stay OS-free):${violations}")
endif()
message(STATUS "No OS-specific code in ${DIR}")
