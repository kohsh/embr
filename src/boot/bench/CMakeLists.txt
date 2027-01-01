# embr::boot_bench: updates an emulated board through Embr Boot from a
# desktop simulator, with faults injected on the way (host only).

include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

find_package(Threads REQUIRED)

set(embr_boot_bench_sources
  BenchHost.cpp
  BenchSidebar.cpp
  FaultyTransport.cpp
  FirmwareBench.cpp
  include/embr/boot/bench/BenchHost.h
  include/embr/boot/bench/BenchSidebar.h
  include/embr/boot/bench/FaultyTransport.h
  include/embr/boot/bench/FirmwareBench.h
)

add_library(embr_boot_bench STATIC ${embr_boot_bench_sources})
add_library(embr::boot_bench ALIAS embr_boot_bench)
target_include_directories(embr_boot_bench
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(embr_boot_bench
  PUBLIC embr::boot_update embr::sim_panel
  PRIVATE embr::boot_protocol Threads::Threads
)
target_compile_features(embr_boot_bench PUBLIC cxx_std_20)
embr_enable_strict_cxx_warnings(embr_boot_bench)

if(EMBR_BUILD_TESTS)
  add_executable(embr_boot_bench_tests
    tests/BenchSidebarTest.cpp
    tests/BenchTest.cpp
  )
  target_link_libraries(embr_boot_bench_tests
    PRIVATE embr::boot_bench embr::boot_sim embr::reference_blackpill_board GTest::gtest_main
  )
  target_compile_features(embr_boot_bench_tests PRIVATE cxx_std_20)
  embr_enable_strict_cxx_warnings(embr_boot_bench_tests BASIC)
  embr_discover_tests(embr_boot_bench_tests
    PROPERTIES
      LABELS "boot"
      TIMEOUT 120
  )
endif()
