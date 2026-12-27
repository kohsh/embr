# Targets:
# - embr_os_hal_tests (executable): the lock inside the HAL's objects, always
#   compiled as in an EMBR_HAL_THREAD_SAFE build. Run it with ThreadSanitizer
#   too (host-tsan).

find_package(Threads REQUIRED)

add_executable(embr_os_hal_tests
  SharedObjectTest.cpp
  WaiterTest.cpp
  ../../hal/irq/async_op.c
  ../../hal/irq/spi_async.c
)
target_include_directories(embr_os_hal_tests PRIVATE ${PROJECT_SOURCE_DIR}/src/hal)
target_link_libraries(embr_os_hal_tests PRIVATE embr::os_hal GTest::gtest_main Threads::Threads)
if(NOT EMBR_HAL_THREAD_SAFE)
  target_compile_definitions(embr_os_hal_tests PRIVATE EMBR_HAL_THREAD_SAFE=1)
endif()
target_compile_features(embr_os_hal_tests PRIVATE cxx_std_20)
embr_enable_strict_cxx_warnings(embr_os_hal_tests)
gtest_discover_tests(embr_os_hal_tests PROPERTIES LABELS "os_hal")
