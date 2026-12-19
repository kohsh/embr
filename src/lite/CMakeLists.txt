# Lite HALs: small register-level HALs for code that must stay small and
# self-contained, one per MCU family, configured by the board's values.

add_subdirectory(dwc2)

if(EMBR_TARGET STREQUAL "firmware" AND EMBR_HAL_BACKEND STREQUAL "stm32f4")
  add_subdirectory(stm32f4)
endif()
