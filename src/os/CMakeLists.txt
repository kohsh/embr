include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# Targets:
# - embr_os (`embr::os`): the OS interface, header-only C11: tasks, delays,
#   critical sections, semaphores, mutexes, queues and notifications behind
#   an operations table (embrOsCreate()). Host and firmware.
# - embr_os_freertos (`embr::os_freertos`): its FreeRTOS backend, built with
#   EMBR_OS_BACKEND=freertos (firmware only); see freertos/.

# ==== Target Definition =======================================================

add_library(embr_os INTERFACE)
add_library(embr::os ALIAS embr_os)

target_include_directories(embr_os
  INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_compile_features(embr_os INTERFACE c_std_11)

# ==== Backends ================================================================

if(EMBR_OS_BACKEND STREQUAL "freertos")
  add_subdirectory(freertos)
elseif(NOT EMBR_OS_BACKEND STREQUAL "none")
  message(FATAL_ERROR "Unsupported EMBR_OS_BACKEND '${EMBR_OS_BACKEND}'. Supported: none, freertos")
endif()
