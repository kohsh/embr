include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# Targets:
# - embr_hal_stm32f4 (`embr::hal_stm32f4`): the HAL on ST's STM32CubeF4 HAL
#   (fetched through stm32-cmake). ST's headers stay private: drivers and
#   apps see only embr::hal. C11, firmware only.

# ==== Options & Cache Variables ===============================================

set(EMBR_STM32_HAL_CONF_DIR "${CMAKE_CURRENT_SOURCE_DIR}/config"
  CACHE PATH "The directory holding the product's stm32f4xx_hal_conf.h")

# ==== Sources =================================================================

# Always there: GPIO, the clocks, DMA and the tick. stm32_common is shared by the
# STM32 backends; stm32_family.h has what differs.
set(_embr_hal_sources
  stm32_dma.c
  stm32_system.c
  stm32_family.h
  ../stm32_common/stm32_chip.c
  ../stm32_common/stm32_dma.h
  ../stm32_common/stm32_gpio.c
  ../stm32_common/stm32_pin.h
  ../stm32_common/stm32_timebase.c
  ../stm32_common/stm32_timer.c
  ../stm32_common/stm32_timer.h
  ../stm32_common/include/embr/hal/stm32/dma.h
  ../stm32_common/include/embr/hal/stm32/pin.h
  include/embr/hal/stm32f4/clock.h
)
set(_embr_hal_libraries
  HAL::STM32::F4::CORTEX
  HAL::STM32::F4::DMA
  HAL::STM32::F4::EXTI
  HAL::STM32::F4::FLASH
  HAL::STM32::F4::GPIO
  HAL::STM32::F4::PWR
  HAL::STM32::F4::RCC
  HAL::STM32::F4::TIM
  HAL::STM32::F4::TIMEx
)
embr_hal_peripheral(flash SOURCES stm32_flash.c LIBRARIES HAL::STM32::F4::FLASHEx)
embr_hal_peripheral(watchdog SOURCES ../stm32_common/stm32_watchdog.c)
embr_hal_peripheral(pwm SOURCES ../stm32_common/stm32_pwm.c)
embr_hal_peripheral(quad_timer SOURCES ../stm32_common/stm32_quad_timer.c)
embr_hal_peripheral(spi SOURCES ../stm32_common/stm32_spi.c LIBRARIES HAL::STM32::F4::SPI)
embr_hal_peripheral(uart SOURCES ../stm32_common/stm32_uart.c LIBRARIES HAL::STM32::F4::UART)
embr_hal_peripheral(usb_pcd SOURCES stm32_usb_pcd.c
  LIBRARIES HAL::STM32::F4::LL_USB HAL::STM32::F4::PCD HAL::STM32::F4::PCDEx)
# ST's sources, compiled in through the HAL:: targets, keep their own warnings.
set(embr_hal_stm32f4_sources ${_embr_hal_sources})

# ==== Target Definition =======================================================

add_library(embr_hal_stm32f4 STATIC ${embr_hal_stm32f4_sources})
add_library(embr::hal_stm32f4 ALIAS embr_hal_stm32f4)

target_include_directories(embr_hal_stm32f4
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/../stm32_common/include
  PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../stm32_common
    ${EMBR_STM32_HAL_CONF_DIR}
)

target_link_libraries(embr_hal_stm32f4
  PUBLIC
    embr::hal
  PRIVATE
    HAL::STM32::F4
    ${_embr_hal_libraries}
    CMSIS::STM32::F4
    STM32::${EMBR_STM32_DEVICE}
)

target_compile_features(embr_hal_stm32f4 PUBLIC c_std_11)
embr_enable_strict_c_warnings_on_sources(${embr_hal_stm32f4_sources})
