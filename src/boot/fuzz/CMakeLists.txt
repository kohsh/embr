include(EmbrFuzz)

add_library(embr_boot_fuzz_sim STATIC
  ../tests/sim/FakeFlash.cpp
  ../tests/sim/SimDevice.cpp
)
target_include_directories(embr_boot_fuzz_sim
  PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/../tests"
    "${CMAKE_CURRENT_SOURCE_DIR}/../tests/sim"
)
target_link_libraries(embr_boot_fuzz_sim
  PUBLIC
    embr::boot_core
    embr::boot_update
    embr::reference_blackpill_board
)
target_compile_features(embr_boot_fuzz_sim PUBLIC cxx_std_20)
embr_enable_strict_cxx_warnings(embr_boot_fuzz_sim BASIC)

embr_add_fuzzer(f01_boot_frame
  SOURCES f01_boot_frame.cpp
  LIBS embr::boot_protocol
  CORPUS corpus/f01_boot_frame
)

embr_add_fuzzer(f02_boot_session
  SOURCES f02_boot_session.cpp
  LIBS embr_boot_fuzz_sim
  CORPUS corpus/f02_boot_session
)

embr_add_fuzzer(f05_boot_decision
  SOURCES f05_boot_decision.cpp
  LIBS embr_boot_fuzz_sim
  CORPUS corpus/f05_boot_decision
)

embr_add_fuzzer(f22_boot_power_cut
  SOURCES f22_boot_power_cut.cpp
  LIBS embr_boot_fuzz_sim
  CORPUS corpus/f22_boot_power_cut
)
