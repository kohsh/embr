# Unit tests of embr::codec (ctest label: codec).

add_executable(embr_codec_tests
  CobsTest.cpp
  Crc16Test.cpp
  FrameTest.cpp
  VersionTest.cpp
)

target_link_libraries(embr_codec_tests
  PRIVATE embr::codec
  PRIVATE GTest::gtest_main
)

target_compile_features(embr_codec_tests PRIVATE cxx_std_20)
embr_enable_strict_cxx_warnings(embr_codec_tests BASIC)

gtest_discover_tests(embr_codec_tests
  PROPERTIES LABELS "codec"
)
