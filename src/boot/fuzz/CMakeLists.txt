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

embr_add_fuzzer(f03_image_header
  SOURCES f03_image_header.cpp
  LIBS embr::boot_image
  CORPUS corpus/f03_image_header
)

embr_add_fuzzer(f04_host_replies
  SOURCES f04_host_replies.cpp
  LIBS embr::boot_update embr::boot_protocol
  CORPUS corpus/f04_host_replies
)

embr_add_fuzzer(f05_boot_decision
  SOURCES f05_boot_decision.cpp
  LIBS embr_boot_fuzz_sim
  CORPUS corpus/f05_boot_decision
)

embr_add_fuzzer(f06_package
  SOURCES f06_package.cpp
  LIBS embr_boot_fuzz_sim
  CORPUS corpus/f06_package
)

embr_add_fuzzer(f07_release_json
  SOURCES f07_release_json.cpp
  LIBS embr::boot_update
  CORPUS corpus/f07_release_json
)

embr_add_fuzzer(f08_checksums
  SOURCES f08_checksums.cpp
  LIBS embr::boot_update embr::link_pairing
  CORPUS corpus/f08_checksums
)

embr_add_fuzzer(f19_update
  SOURCES f19_update.cpp
  LIBS embr_boot_fuzz_sim embr::boot_bench
  CORPUS corpus/f19_update
)

embr_add_fuzzer(f22_boot_power_cut
  SOURCES f22_boot_power_cut.cpp
  LIBS embr_boot_fuzz_sim
  CORPUS corpus/f22_boot_power_cut
)

embr_add_fuzzer(f23_boot_app
  SOURCES f23_boot_app.cpp
  LIBS embr::boot_app
  CORPUS corpus/f23_boot_app
)

embr_add_fuzzer(f24_sealed_blocks
  SOURCES f24_sealed_blocks.cpp
  LIBS embr::boot_contract
  CORPUS corpus/f24_sealed_blocks
)
