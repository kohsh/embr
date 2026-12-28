include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# Targets:
# - embr_os_espidf (`embr::os_espidf`): embrOsCreate() on ESP-IDF's FreeRTOS
#   (SMP, both cores). ESP-IDF's headers stay private: drivers and apps see
#   only embr::os. Firmware only (EMBR_HAL_BACKEND=espidf).

if(NOT EMBR_HAL_BACKEND STREQUAL "espidf")
  message(FATAL_ERROR "EMBR_OS_BACKEND=espidf needs EMBR_HAL_BACKEND=espidf")
endif()

set(embr_os_espidf_sources
  ../common/event.c
  ../common/pool.c
  ../common/queue.c
  ../common/semaphore.c
  ../common/status.c
  ../common/stream.c
  ../common/timer.c
  ../common/wait_list.c
  ../common/work.c
  ../kernel/wait.c
  ../kernel/info.c
  ../kernel/kernel.c
  ../kernel/mutex.c
  ../kernel/task.c
  ../kernel/task_list.c
  os_espidf.c
  port.c
)

add_library(embr_os_espidf STATIC ${embr_os_espidf_sources})
add_library(embr::os_espidf ALIAS embr_os_espidf)

target_link_libraries(embr_os_espidf
  PUBLIC
    embr::os
  PRIVATE
    idf::esp_system
    idf::esp_timer
    idf::freertos
    idf::heap
)

target_compile_features(embr_os_espidf PUBLIC c_std_11)
embr_enable_strict_c_warnings(embr_os_espidf)
