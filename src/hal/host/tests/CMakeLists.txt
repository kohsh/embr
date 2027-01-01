# Targets:
# - embr_hal_host_tests (executable): the host HAL backend's stubs.

add_executable(embr_hal_host_tests
  HostHalStubTest.cpp
)
target_link_libraries(embr_hal_host_tests PRIVATE embr::hal_host GTest::gtest_main)
target_compile_features(embr_hal_host_tests PRIVATE cxx_std_20)
embr_enable_strict_cxx_warnings(embr_hal_host_tests)
embr_discover_tests(embr_hal_host_tests PROPERTIES LABELS "hal_host")
