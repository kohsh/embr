# Embr Boot's host tests (ctest label: boot): the image format and
# protocol (U-*, P-*), the boot decision (B-*), the app's side of the
# contract (A-*) and the host updater (H-*)
# on a simulated device running the real core over a strict flash model
# (embr::boot_sim; sim/ holds the tests' helpers for it), the updater's transports on Embr Link (H-16, H-20), and power cuts
# at every flash operation (X-*). Test IDs follow
# docs/design/embr_boot_design.md §7.

# ==== Sources =================================================================

set(embr_boot_test_sources
  BootAppTest.cpp
  BootDecisionTest.cpp
  BootloaderProtocolTest.cpp
  DeviceUpdaterTest.cpp
  FirmwareImageTest.cpp
  LinkByteTransportTest.cpp
  PackageTest.cpp
  PowerCutTest.cpp
  ReleaseCatalogTest.cpp
  SessionTest.cpp
  StreamTransportTest.cpp
  TestKeys.h
  UpdateErrorsTest.cpp
  UpdateFlowTest.cpp
  sim/SimHelpers.h
)

# ==== Target Definition =======================================================

add_executable(embr_boot_tests ${embr_boot_test_sources})

# ==== Link Libraries ==========================================================

# embr::boot_update (and with it embr::link_serial and Monocypher's Ed25519,
# which signs test images) comes through embr::boot_sim: linking them here
# again would list their archives twice, which Apple's linker warns about.
target_link_libraries(embr_boot_tests
  PRIVATE embr::reference_blackpill_board
  PRIVATE embr::sim_test_support
  PRIVATE embr::boot_app
  PRIVATE embr::boot_sim
  PRIVATE GTest::gtest_main
)

# Its archive comes through embr::boot_protocol, which keeps the headers to itself.
target_include_directories(embr_boot_tests PRIVATE $<TARGET_PROPERTY:embr::codec,INTERFACE_INCLUDE_DIRECTORIES>)

# ==== Compile Features & Options ==============================================

target_compile_features(embr_boot_tests PRIVATE cxx_std_20)
# MSVC would rather have getenv_s().
target_compile_definitions(embr_boot_tests PRIVATE _CRT_SECURE_NO_WARNINGS)
embr_enable_strict_cxx_warnings(embr_boot_tests BASIC)

# ==== Tests / Install / Custom Commands =======================================

embr_discover_tests(embr_boot_tests
  PROPERTIES
    LABELS "boot"
    TIMEOUT 600
)

# Serves one simulated Black Pill over TCP, for tests that drive a host tool
# (embr_boot_tool) against a bootloader without Renode.
add_executable(embr_boot_sim_server sim/server_main.cpp)
target_link_libraries(embr_boot_sim_server
  PRIVATE embr::boot_sim
  PRIVATE embr::reference_blackpill_board
  PRIVATE CLI11::CLI11
)
target_compile_features(embr_boot_sim_server PRIVATE cxx_std_20)
embr_enable_strict_cxx_warnings(embr_boot_sim_server BASIC)

find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
  add_executable(embr_boot_header_check HeaderCheckTool.cpp)
  target_link_libraries(embr_boot_header_check PRIVATE embr::boot_image)
  target_compile_features(embr_boot_header_check PRIVATE cxx_std_20)
  embr_enable_strict_cxx_warnings(embr_boot_header_check BASIC)

  add_test(
    NAME BootTools.Python
    COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/test_boot_tools.py
  )
  set_tests_properties(BootTools.Python PROPERTIES
    LABELS "boot"
    TIMEOUT 180 # Against a hang: CTest starts all tests at once
    ENVIRONMENT "EMBR_BOOT_HEADER_CHECK=$<TARGET_FILE:embr_boot_header_check>"
  )
endif()
