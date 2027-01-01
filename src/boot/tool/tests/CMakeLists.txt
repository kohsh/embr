# Unit and end-to-end tests of embr_boot_tool (ctest label: boot).

# ==== Unit Tests ==============================================================

add_executable(embr_boot_tool_tests
  AnswerTimesTest.cpp
  EmulatorClockTest.cpp
  ToolCommandsTest.cpp
  ToolOptionsTest.cpp
  ToolRunnerTest.cpp
)

find_package(Threads REQUIRED)
target_link_libraries(embr_boot_tool_tests
  PRIVATE
    embr_boot_tool_lib
    embr::boot_sim
    embr::reference_blackpill_board
    asio_standalone
    Threads::Threads
    GTest::gtest_main
)

target_compile_features(embr_boot_tool_tests PRIVATE cxx_std_20)
embr_enable_strict_cxx_warnings(embr_boot_tool_tests BASIC)

embr_discover_tests(embr_boot_tool_tests
  PROPERTIES
    LABELS "boot"
    TIMEOUT 120
)

# ==== End-to-End Tests ========================================================

find_package(Python3 COMPONENTS Interpreter)
# embr_boot_sim_server is defined later (src/boot/tests), but before the
# generator expression below is resolved.
if(Python3_FOUND)
  add_test(
    NAME BootToolE2E.Python
    COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/test_boot_tool_e2e.py
  )
  set_tests_properties(BootToolE2E.Python PROPERTIES
    LABELS "boot"
    TIMEOUT 120
    ENVIRONMENT
      "EMBR_BOOT_TOOL=$<TARGET_FILE:embr_boot_tool>;EMBR_BOOT_SIM_SERVER=$<TARGET_FILE:embr_boot_sim_server>"
  )
endif()
