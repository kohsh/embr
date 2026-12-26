# STM32F411 and RP2350 have no CAN controller.
if(NOT EMBR_HAL_BACKEND MATCHES "^(stm32g4|espidf)$")
  set(EMBR_EXAMPLE_SKIP TRUE)
endif()
