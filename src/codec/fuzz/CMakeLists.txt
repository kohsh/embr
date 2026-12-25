include(EmbrFuzz)

embr_add_fuzzer(f09_frame_codec
  SOURCES f09_frame_codec.cpp
  LIBS embr::codec
  CORPUS corpus/f09_frame_codec
)
