include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# Targets:
# - embr_os_freertos (`embr::os_freertos`): embrOsCreate() on the FreeRTOS
#   kernel (fetched here, V11.3.3, heap_4). The kernel's headers stay
#   private: drivers and apps see only embr::os. Firmware only.

if(NOT EMBR_TARGET STREQUAL "firmware")
  message(FATAL_ERROR "EMBR_OS_BACKEND=freertos needs EMBR_TARGET=firmware")
endif()

# ==== Options & Cache Variables ===============================================

set(EMBR_FREERTOS_CONFIG_DIR "${CMAKE_CURRENT_SOURCE_DIR}/config"
  CACHE PATH "The directory holding the product's FreeRTOSConfig.h")
if(NOT DEFINED EMBR_FREERTOS_PORT OR EMBR_FREERTOS_PORT STREQUAL "")
  message(FATAL_ERROR "EMBR_FREERTOS_PORT must be set by the firmware target (EmbrFirmwareTarget.cmake)")
endif()
set(FREERTOS_PORT "${EMBR_FREERTOS_PORT}" CACHE STRING "FreeRTOS port for the firmware target" FORCE)
set(FREERTOS_HEAP "4" CACHE STRING "FreeRTOS heap implementation" FORCE)

# ==== Dependencies ============================================================

include(FetchContent)

# The kernel's build needs a `freertos_config` target exposing
# FreeRTOSConfig.h before it is fetched.
if(NOT TARGET freertos_config)
  add_library(freertos_config INTERFACE)
  target_include_directories(freertos_config
    INTERFACE
      ${EMBR_FREERTOS_CONFIG_DIR}
  )
endif()

FetchContent_Declare(
  freertos_kernel
  GIT_REPOSITORY https://github.com/FreeRTOS/FreeRTOS-Kernel.git
  GIT_TAG        V11.3.3
  GIT_SHALLOW    TRUE
)
embr_make_third_party_available(freertos_kernel)

# ==== Target Definition =======================================================

add_library(embr_os_freertos STATIC os_freertos.c)
add_library(embr::os_freertos ALIAS embr_os_freertos)

target_include_directories(embr_os_freertos
  PRIVATE
    ${EMBR_FREERTOS_CONFIG_DIR}
)

target_link_libraries(embr_os_freertos
  PUBLIC
    embr::os
  PRIVATE
    freertos_kernel
)

target_compile_features(embr_os_freertos PUBLIC c_std_11)
embr_enable_strict_c_warnings(embr_os_freertos)
