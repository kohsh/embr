# Embr Link Serial's tests of its private parts: the platform's enumerator and
# port control against a fake system (ctest label: link_serial). The tests of
# its public API are in ../../tests.

add_executable(embr_link_serial_sysfs_tests
  SerialEnumeratorSysfsTest.cpp
)
target_include_directories(embr_link_serial_sysfs_tests
  PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..
)
target_link_libraries(embr_link_serial_sysfs_tests
  PRIVATE embr::link_serial
  PRIVATE GTest::gtest_main
)
target_compile_features(embr_link_serial_sysfs_tests PRIVATE cxx_std_20)
embr_enable_strict_cxx_warnings(embr_link_serial_sysfs_tests BASIC)
embr_discover_tests(embr_link_serial_sysfs_tests
  PROPERTIES LABELS "link_serial"
)

if(APPLE)
  add_executable(embr_link_serial_enumerator_tests
    SerialEnumeratorTest_macos.cpp
  )
  target_include_directories(embr_link_serial_enumerator_tests
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..
  )
  target_link_libraries(embr_link_serial_enumerator_tests
    PRIVATE embr::link_serial
    PRIVATE GTest::gtest_main
  )
  target_compile_features(embr_link_serial_enumerator_tests PRIVATE cxx_std_20)
  embr_enable_strict_cxx_warnings(embr_link_serial_enumerator_tests BASIC)
  embr_discover_tests(embr_link_serial_enumerator_tests
    PROPERTIES LABELS "link_serial"
  )
elseif(WIN32)
  add_executable(embr_link_serial_enumerator_tests
    SerialEnumeratorTest_windows.cpp
  )
  target_include_directories(embr_link_serial_enumerator_tests
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..
  )
  target_link_libraries(embr_link_serial_enumerator_tests
    PRIVATE embr::link_serial
    PRIVATE GTest::gtest_main
  )
  target_compile_features(embr_link_serial_enumerator_tests PRIVATE cxx_std_20)
  embr_enable_strict_cxx_warnings(embr_link_serial_enumerator_tests BASIC)
  embr_discover_tests(embr_link_serial_enumerator_tests
    PROPERTIES LABELS "link_serial"
  )

  add_executable(embr_link_serial_port_control_tests
    SerialPortControlTest_windows.cpp
  )
  target_include_directories(embr_link_serial_port_control_tests
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..
  )
  target_link_libraries(embr_link_serial_port_control_tests
    PRIVATE embr::link_serial
    PRIVATE asio_standalone
    PRIVATE GTest::gtest_main
  )
  target_compile_features(embr_link_serial_port_control_tests PRIVATE cxx_std_20)
  embr_enable_strict_cxx_warnings(embr_link_serial_port_control_tests BASIC)
  embr_discover_tests(embr_link_serial_port_control_tests
    PROPERTIES LABELS "link_serial"
  )
endif()
