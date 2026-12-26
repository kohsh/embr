include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# Targets:
# - embr_hal (`embr::hal`): the HAL interface, header-only C11: GPIO, PWM,
#   quadrature timers, SPI (with DMA), the system clock and tick, a timebase,
#   UART and the USB device controller, each an object behind an operations
#   table. Host and firmware.
# - embr_hal_backend (`embr::hal_backend`): the backend EMBR_HAL_BACKEND
#   selects: embr::hal_host (a stub, so drivers link and test on the host)
#   or embr::hal_stm32f4 (on ST's HAL, firmware only).

# ==== Target Definition =======================================================

add_library(embr_hal INTERFACE)
add_library(embr::hal ALIAS embr_hal)

target_include_directories(embr_hal
  INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_compile_features(embr_hal INTERFACE c_std_11)

# Changes the size of the HAL's objects, so everything that sees them gets it.
option(EMBR_HAL_THREAD_SAFE "Give each HAL object a lock, so that tasks may share it" OFF)
if(EMBR_HAL_THREAD_SAFE)
  target_compile_definitions(embr_hal INTERFACE EMBR_HAL_THREAD_SAFE=1)
endif()

# ==== Backends ================================================================

add_library(embr_hal_backend INTERFACE)
add_library(embr::hal_backend ALIAS embr_hal_backend)

if(EMBR_HAL_BACKEND STREQUAL "host")
  add_subdirectory(host)
  target_link_libraries(embr_hal_backend INTERFACE embr::hal_host)
elseif(EMBR_HAL_BACKEND STREQUAL "stm32f4")
  add_subdirectory(stm32f4)
  target_link_libraries(embr_hal_backend INTERFACE embr::hal_stm32f4)
elseif(EMBR_HAL_BACKEND STREQUAL "stm32g4")
  add_subdirectory(stm32g4)
  target_link_libraries(embr_hal_backend INTERFACE embr::hal_stm32g4)
elseif(EMBR_HAL_BACKEND STREQUAL "rp2350")
  add_subdirectory(rp2350)
  target_link_libraries(embr_hal_backend INTERFACE embr::hal_rp2350)
elseif(EMBR_HAL_BACKEND STREQUAL "espidf")
  add_subdirectory(espidf)
  target_link_libraries(embr_hal_backend INTERFACE embr::hal_espidf)
else()
  message(FATAL_ERROR "Unsupported EMBR_HAL_BACKEND '${EMBR_HAL_BACKEND}'. Supported: host, stm32f4, stm32g4, rp2350, espidf")
endif()

if(EMBR_HAL_THREAD_SAFE)
  target_link_libraries(embr_hal_backend INTERFACE embr::os_hal)
endif()

# ==== Tests ===================================================================

if(EMBR_BUILD_TESTS AND EMBR_TARGET STREQUAL "host")
  add_subdirectory(tests)
endif()
