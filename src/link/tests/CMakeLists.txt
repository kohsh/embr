# Embr Link's host tests: the transports over real loopback sockets and
# pseudo-terminals, the channel, pairing and the secure transports (ctest
# labels: link_transport, link_serial, link_pairing, link_secure).

# ==== Target Definition =======================================================

add_executable(embr_link_transport_tests
  EndpointRecorder.h
  TcpListenerTest.cpp
)
add_executable(embr_link_serial_tests
  EndpointRecorder.h
  SerialPortWatcherTest.cpp
  TransportTest.cpp
)
add_executable(embr_link_pairing_tests
  PairingTest.cpp
)
add_executable(embr_link_secure_tests
  EndpointRecorder.h
  SecureChannelTest.cpp
)

# ==== Link Libraries ==========================================================

target_link_libraries(embr_link_transport_tests
  PRIVATE embr::link_transport
  PRIVATE GTest::gtest_main
)
target_link_libraries(embr_link_serial_tests
  PRIVATE embr::link_serial
  PRIVATE embr::sim_test_support
  PRIVATE GTest::gtest_main
)
target_link_libraries(embr_link_pairing_tests
  PRIVATE embr::link_pairing
  PRIVATE GTest::gtest_main
)
target_link_libraries(embr_link_secure_tests
  PRIVATE embr::link_secure
  PRIVATE GTest::gtest_main
)

# ==== Compile Features & Options ==============================================

foreach(_embr_link_test
    embr_link_transport_tests embr_link_serial_tests
    embr_link_pairing_tests embr_link_secure_tests)
  target_compile_features(${_embr_link_test} PRIVATE cxx_std_20)
  embr_enable_strict_cxx_warnings(${_embr_link_test} BASIC)
endforeach()

# ==== Tests / Install / Custom Commands =======================================

gtest_discover_tests(embr_link_transport_tests
  PROPERTIES LABELS "link_transport"
)
gtest_discover_tests(embr_link_serial_tests
  PROPERTIES LABELS "link_serial"
)
gtest_discover_tests(embr_link_pairing_tests
  PROPERTIES LABELS "link_pairing"
)
gtest_discover_tests(embr_link_secure_tests
  PROPERTIES LABELS "link_secure"
)
