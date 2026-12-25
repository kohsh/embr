include(EmbrFuzz)

embr_add_fuzzer(f15_lite_usb
  SOURCES f15_lite_usb.cpp
  LIBS embr::lite_dwc2
  CORPUS corpus/f15_lite_usb
)
