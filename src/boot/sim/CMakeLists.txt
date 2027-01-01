# embr::boot_sim: a simulated board running the real Embr Boot core on a
# strict flash model, with model apps, simulated time, resets and power cuts,
# and a TCP server that serves it (host only). Test support: Embr's own tests
# and fuzzers use it, and so can a product's.
#
# embr_boot_sim_server serves one simulated board over TCP, for tests that
# drive a host tool against a bootloader without Renode.

include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# ==== Sources =================================================================

set(embr_boot_sim_sources
  FakeFlash.cpp
  SimDevice.cpp
  TcpSimServer.cpp
  include/embr/boot/sim/FakeFlash.h
  include/embr/boot/sim/SimDevice.h
  include/embr/boot/sim/TcpSimServer.h
)

# ==== Target Definition =======================================================

add_library(embr_boot_sim STATIC ${embr_boot_sim_sources})
add_library(embr::boot_sim ALIAS embr_boot_sim)
target_include_directories(embr_boot_sim
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

find_package(Threads REQUIRED)
target_link_libraries(embr_boot_sim
  PUBLIC embr::boot_core embr::boot_contract embr::boot_update embr::reference_blackpill_board
  PRIVATE embr::boot_image asio_standalone Threads::Threads
)

# ==== Compile Features & Options ==============================================

target_compile_features(embr_boot_sim PUBLIC cxx_std_20)
# Test support: the warning level of the tests it came from.
embr_enable_strict_cxx_warnings(embr_boot_sim BASIC)

# ==== The Server ==============================================================

add_executable(embr_boot_sim_server server_main.cpp)
target_link_libraries(embr_boot_sim_server PRIVATE embr::boot_sim CLI11::CLI11)
target_compile_features(embr_boot_sim_server PRIVATE cxx_std_20)
embr_enable_strict_cxx_warnings(embr_boot_sim_server BASIC)
