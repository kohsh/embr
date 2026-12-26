# Lite HALs: small register-level HALs for code that must stay small and
# self-contained, one per MCU family, configured by the board's values.

embr_add_module(lite_dwc2 dwc2)

if((EMBR_BUILD_TESTS OR EMBR_BUILD_FUZZERS) AND EMBR_TARGET STREQUAL "host")
  add_subdirectory(fuzz)
endif()

if(EMBR_TARGET STREQUAL "firmware")
  if(EMBR_HAL_BACKEND STREQUAL "stm32f4")
    embr_add_module(lite_stm32f4 stm32f4)
  elseif(EMBR_HAL_BACKEND STREQUAL "stm32g4")
    embr_add_module(lite_stm32g4 stm32g4)
  endif()
endif()
