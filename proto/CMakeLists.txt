# proto: the device-to-device messages, as a C++ library.
find_package(protobuf CONFIG REQUIRED)

add_library(edgecross_proto STATIC edgecross/v1/peer.proto)
add_library(edgecross::proto ALIAS edgecross_proto)

protobuf_generate(
  TARGET edgecross_proto
  LANGUAGE cpp
  IMPORT_DIRS ${CMAKE_CURRENT_SOURCE_DIR}
  PROTOC_OUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated)

# SYSTEM: our warning flags do not apply to generated code.
target_include_directories(edgecross_proto SYSTEM PUBLIC ${CMAKE_CURRENT_BINARY_DIR}/generated)
target_link_libraries(edgecross_proto PUBLIC protobuf::libprotobuf-lite)
