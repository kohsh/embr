# Targets:
# - embr_hal_tests (executable): the HAL interface's own code: pins and the
#   arithmetic the backends share.

find_package(Threads REQUIRED)
file(GLOB _embr_hal_tests CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*Test.cpp")
# What interrupts and tasks share (irq/), as the backends compile it.
add_executable(embr_hal_tests ${_embr_hal_tests} FakeTick.cpp ../irq/adc_engine.c ../irq/async_op.c ../irq/irq_slot.c
  ../irq/power.c ../irq/retained.c ../irq/sleep.c ../irq/sleep_hold.c ../irq/spi_async.c
  ../irq/timer_queue.c ../irq/uart_engine.c
  ../rng/rng_source.c)
target_include_directories(embr_hal_tests PRIVATE ${PROJECT_SOURCE_DIR}/src/hal)
target_link_libraries(embr_hal_tests PRIVATE embr::hal GTest::gtest_main Threads::Threads)
target_compile_features(embr_hal_tests PRIVATE cxx_std_20)
embr_enable_strict_cxx_warnings(embr_hal_tests)
gtest_discover_tests(embr_hal_tests PROPERTIES LABELS "hal")
