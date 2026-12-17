# Embr Link's host tests: the transports over real loopback sockets and
# pseudo-terminals (ctest label: link_transport, link_serial).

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

# ==== Compile Features & Options ==============================================

foreach(_embr_link_test embr_link_transport_tests embr_link_serial_tests)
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
