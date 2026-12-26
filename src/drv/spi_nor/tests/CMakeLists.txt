# Unit tests of drv_spi_nor against a fake 25-series SPI NOR chip.

add_executable(embr_drv_spi_nor_tests
  SpiNorTest.cpp
)
target_link_libraries(embr_drv_spi_nor_tests
  PRIVATE
    embr::drv_spi_nor
    GTest::gtest_main
)
target_compile_features(embr_drv_spi_nor_tests PRIVATE cxx_std_20)
embr_enable_strict_cxx_warnings(embr_drv_spi_nor_tests BASIC)
gtest_discover_tests(embr_drv_spi_nor_tests
  PROPERTIES LABELS "drv_spi_nor"
)
