# Targets:
# - embr_os_zephyr: embr::os on Zephyr's kernel, as a library of a Zephyr application.
#
# Zephyr's build includes this, by zephyr/module.yml; Embr's own never does. Everything
# in the application sees <embr/os/os.h>, as it does Zephyr's own headers.

if(NOT CONFIG_EMBR_OS)
  return()
endif()

# ==== Versions ================================================================

include(${CMAKE_CURRENT_LIST_DIR}/../../../cmake/EmbrModule.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/../module.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)
embr_check_modules()

# ==== Target Definition =======================================================

zephyr_include_directories(
  ${CMAKE_CURRENT_LIST_DIR}/../include
  ${CMAKE_BINARY_DIR}/embr_generated/include
)
zephyr_compile_definitions(
  EMBR_OS_TASK_STORAGE_SIZE=${CONFIG_EMBR_OS_TASK_STORAGE_SIZE}
  EMBR_OS_MUTEX_STORAGE_SIZE=${CONFIG_EMBR_OS_MUTEX_STORAGE_SIZE}
)

zephyr_library_named(embr_os_zephyr)
zephyr_library_sources(
  ../common/event.c
  ../common/pool.c
  ../common/queue.c
  ../common/semaphore.c
  ../common/status.c
  ../common/stream.c
  ../common/timer.c
  ../common/wait_list.c
  ../common/work.c
  info.c
  kernel.c
  mutex.c
  task.c
  task_list.c
  wait.c
)
zephyr_library_sources_ifdef(CONFIG_EMBR_OS_FATAL fatal.c)
