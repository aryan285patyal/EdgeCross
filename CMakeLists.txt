cmake_minimum_required(VERSION 3.25)

project(EdgeCross
  VERSION 0.1.0
  DESCRIPTION "Share one keyboard and mouse across PCs"
  LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(EDGECROSS_BUILD_TESTS "Build the EdgeCross unit tests" ON)

if(EDGECROSS_BUILD_TESTS)
  enable_testing()
  find_package(GTest CONFIG REQUIRED)
  include(GoogleTest)
endif()

find_package(nlohmann_json CONFIG REQUIRED)

# Shared warning flags for every EdgeCross target.
add_library(edgecross_warnings INTERFACE)
if(MSVC)
  target_compile_options(edgecross_warnings INTERFACE /W4 /permissive- /utf-8)
else()
  target_compile_options(edgecross_warnings INTERFACE -Wall -Wextra -Wpedantic)
endif()

add_subdirectory(proto)
add_subdirectory(engine)
