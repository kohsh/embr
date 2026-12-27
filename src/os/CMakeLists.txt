include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# Targets:
# - embr_os_none (`embr::os_none`): its backend for a chip without an OS; see none/.
# - embr_os_host (`embr::os_host`): its backend for a computer; see host/.
# - embr_os (`embr::os`): the OS interface, header-only C11: tasks, delays,
#   critical sections, semaphores, mutexes, queues and notifications behind
#   an operations table (embrOsCreate()). Host and firmware.
# - embr_os_backend (`embr::os_backend`): the active EMBR_OS_BACKEND target
#   selected by CMake (embr::os_freertos when freertos, embr::os when none).
# - embr_os_freertos (`embr::os_freertos`): its FreeRTOS backend, built with
#   EMBR_OS_BACKEND=freertos (firmware only); see freertos/.

# ==== Target Definition =======================================================

# Whose objects the headers describe. On a computer there is only one kernel.
if(EMBR_TARGET STREQUAL "host")
  set(_embr_os_kernel host)
else()
  set(_embr_os_kernel ${EMBR_OS_BACKEND})
endif()

add_library(embr_os INTERFACE)
add_library(embr::os ALIAS embr_os)

target_include_directories(embr_os
  INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/${_embr_os_kernel}/include # The objects' sizes
)
target_compile_features(embr_os INTERFACE c_std_11)

# ==== Backends ================================================================

add_library(embr_os_backend INTERFACE)
add_library(embr::os_backend ALIAS embr_os_backend)

if(EMBR_OS_BACKEND STREQUAL "freertos")
  add_subdirectory(freertos)
  target_link_libraries(embr_os_backend INTERFACE embr::os_freertos)
elseif(EMBR_OS_BACKEND STREQUAL "espidf")
  add_subdirectory(espidf)
  target_link_libraries(embr_os_backend INTERFACE embr::os_espidf)
elseif(EMBR_OS_BACKEND STREQUAL "host")
  target_link_libraries(embr_os_backend INTERFACE embr::os_host)
elseif(EMBR_OS_BACKEND STREQUAL "none" AND EMBR_TARGET STREQUAL "firmware")
  add_subdirectory(none)
  target_link_libraries(embr_os_backend INTERFACE embr::os_none)
elseif(EMBR_OS_BACKEND STREQUAL "none")
  target_link_libraries(embr_os_backend INTERFACE embr::os_host)
else()
  message(FATAL_ERROR "Unsupported EMBR_OS_BACKEND '${EMBR_OS_BACKEND}'. Supported: none, host, freertos, espidf")
endif()

# On a computer, for Embr's own tests and for a program that asks for it.
if(EMBR_TARGET STREQUAL "host")
  add_subdirectory(host)
endif()

# ==== Tests ===================================================================

if(EMBR_BUILD_TESTS AND EMBR_TARGET STREQUAL "host")
  add_subdirectory(tests)
endif()
