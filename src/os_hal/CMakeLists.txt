include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# Targets:
# - embr_os_hal (`embr::os_hal`): where the HAL and the OS meet: the lock inside
#   each HAL object, for a build with EMBR_HAL_THREAD_SAFE. The HAL and the OS
#   interfaces don't know about each other.

# ==== Sources =================================================================

if(EMBR_TARGET STREQUAL "host")
  set(embr_os_hal_sources lock_host.cpp waiter.c)
elseif(EMBR_OS_BACKEND STREQUAL "none")
  set(embr_os_hal_sources lock_none.c waiter.c)
else()
  set(embr_os_hal_sources lock_freertos.c waiter.c)
  if(EMBR_OS_BACKEND STREQUAL "freertos")
    list(APPEND embr_os_hal_sources power_freertos.c)
  elseif(EMBR_OS_BACKEND STREQUAL "espidf")
    list(APPEND embr_os_hal_sources power_espidf.c)
  endif()
endif()

# ==== Target Definition =======================================================

add_library(embr_os_hal STATIC ${embr_os_hal_sources})
add_library(embr::os_hal ALIAS embr_os_hal)

target_include_directories(embr_os_hal
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# The backend too: it has the hooks that FreeRTOS calls.
target_link_libraries(embr_os_hal PUBLIC embr::hal embr::os PRIVATE embr::os_backend)

if(EMBR_TARGET STREQUAL "host")
  target_compile_features(embr_os_hal PUBLIC c_std_11 PRIVATE cxx_std_20)
  if(MSVC)
    target_compile_options(embr_os_hal PRIVATE ${EMBR_MSVC_WARNING_FLAGS})
  else()
    set_source_files_properties(lock_host.cpp
      DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
      PROPERTIES
        COMPILE_OPTIONS "${EMBR_STRICT_CXX_WARNING_FLAGS}"
    )
    embr_enable_strict_c_warnings_on_sources(waiter.c)
  endif()
  embr_enable_fatal_link_warnings(embr_os_hal)
else()
  target_compile_features(embr_os_hal PUBLIC c_std_11)
  if(EMBR_OS_BACKEND STREQUAL "freertos")
    target_link_libraries(embr_os_hal PRIVATE ${EMBR_FREERTOS_TARGET})
    target_include_directories(embr_os_hal PRIVATE ${EMBR_FREERTOS_CONFIG_DIR})
    # The kernel calls this hook in the backend, which nothing else may refer to
    # in a program that starts no tasks: ask for it, so the linker takes it.
    target_link_options(embr_os_hal INTERFACE "LINKER:--undefined=vApplicationStackOverflowHook")
  elseif(EMBR_OS_BACKEND STREQUAL "espidf")
    target_link_libraries(embr_os_hal PRIVATE idf::freertos idf::esp_pm idf::esp_driver_gpio idf::esp_hw_support idf::esp_timer)
  endif()
  embr_enable_strict_c_warnings_on_sources(${embr_os_hal_sources})
endif()

# ==== Tests ===================================================================

if(EMBR_BUILD_TESTS AND EMBR_TARGET STREQUAL "host")
  add_subdirectory(tests)
endif()
