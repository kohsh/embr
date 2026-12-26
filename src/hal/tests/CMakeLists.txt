# Targets:
# - embr_hal_tests (executable): the HAL interface's own code: pins and the
#   arithmetic the backends share.

add_executable(embr_hal_tests
  FlashTest.cpp
  PinTest.cpp
  TimingTest.cpp
)
target_link_libraries(embr_hal_tests PRIVATE embr::hal GTest::gtest_main)
target_compile_features(embr_hal_tests PRIVATE cxx_std_20)
embr_enable_strict_cxx_warnings(embr_hal_tests)
gtest_discover_tests(embr_hal_tests PROPERTIES LABELS "hal")
