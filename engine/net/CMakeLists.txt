# engine/net: the connection between two devices (QUIC through msquic).
find_package(msquic CONFIG REQUIRED)
find_package(OpenSSL REQUIRED)

add_library(edgecross_net src/quic_link.cpp src/identity.cpp src/multicast_socket.cpp)
add_library(edgecross::net ALIAS edgecross_net)

target_include_directories(edgecross_net PUBLIC include)
target_link_libraries(edgecross_net
  PUBLIC edgecross::core
  PRIVATE msquic OpenSSL::Crypto edgecross_warnings)
if(WIN32)
  target_compile_definitions(edgecross_net PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
  # ntdll: msquic's QuicAddrToString() calls RtlIpv4/6AddressToStringExA.
  target_link_libraries(edgecross_net PRIVATE ws2_32 iphlpapi ntdll)
endif()

if(EDGECROSS_BUILD_TESTS)
  add_executable(edgecross_net_tests
    tests/udp_relay.cpp
    tests/identity_test.cpp
    tests/multicast_socket_test.cpp
    tests/quic_link_test.cpp
    tests/end_to_end_test.cpp)
  # The fakes that engine/core's tests use.
  target_include_directories(edgecross_net_tests PRIVATE ${PROJECT_SOURCE_DIR}/engine/core/tests)
  target_compile_definitions(edgecross_net_tests
    PRIVATE TEST_CERTIFICATES="${CMAKE_CURRENT_SOURCE_DIR}/tests/certificates")
  target_link_libraries(edgecross_net_tests
    PRIVATE edgecross::net msquic GTest::gtest_main edgecross_warnings)
  if(WIN32)
    target_compile_definitions(edgecross_net_tests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_link_libraries(edgecross_net_tests PRIVATE ws2_32)
  endif()
  gtest_discover_tests(edgecross_net_tests)
endif()
