# Unit tests of the drivers, on fake HAL objects and the host's kernel (ctest
# label: drv).

add_executable(embr_drv_tests
  DriverErrorsTest.cpp
  DriverFakes.h
  DriverFaultsTest.cpp
  DriversTest.cpp
  ../../lite/dwc2/tests/Dwc2Test.cpp
)

target_link_libraries(embr_drv_tests
  PRIVATE
    embr::drv_backlight
    embr::drv_bme280
    embr::drv_encoder
    embr::drv_led
    embr::drv_serial_uart
    embr::drv_serial_usb
    embr::drv_spi_nor
    embr::drv_st7789
    embr::lite_dwc2
    embr::os_host
    GTest::gtest_main
)

target_compile_features(embr_drv_tests PRIVATE cxx_std_20)
embr_enable_strict_cxx_warnings(embr_drv_tests BASIC)

embr_discover_tests(embr_drv_tests
  PROPERTIES LABELS "drv"
)

# Apart from the others: they have their own time (embrHalSystemGetTickMs()).
add_executable(embr_drv_bme280_tests Bme280Test.cpp)
target_link_libraries(embr_drv_bme280_tests PRIVATE embr::drv_bme280 embr::sim_test_support GTest::gtest_main)
target_compile_features(embr_drv_bme280_tests PRIVATE cxx_std_20)
embr_enable_strict_cxx_warnings(embr_drv_bme280_tests BASIC)
embr_discover_tests(embr_drv_bme280_tests PROPERTIES LABELS "drv")

add_executable(embr_drv_spi_nor_tests SpiNorTest.cpp)
target_link_libraries(embr_drv_spi_nor_tests PRIVATE embr::drv_spi_nor embr::sim_test_support GTest::gtest_main)
target_compile_features(embr_drv_spi_nor_tests PRIVATE cxx_std_20)
embr_enable_strict_cxx_warnings(embr_drv_spi_nor_tests BASIC)
embr_discover_tests(embr_drv_spi_nor_tests PROPERTIES LABELS "drv")
