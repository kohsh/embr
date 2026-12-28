# What <embr/os/os.h> promises (src/os/contract/), in a Zephyr application of its own:
# python3 embr.py --run zephyr. Not a part of Embr's own build.

cmake_minimum_required(VERSION 3.21)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(embr_os_zephyr_contract LANGUAGES C)

set(_embr_os ${CMAKE_CURRENT_SOURCE_DIR}/../../..)
target_include_directories(app PRIVATE ${_embr_os})
target_sources(app PRIVATE
  ${_embr_os}/contract/later_cases.c
  ${_embr_os}/contract/mutex_cases.c
  ${_embr_os}/contract/object_cases.c
  ${_embr_os}/contract/task_cases.c
  ${_embr_os}/contract/time_cases.c
  main.c
  zephyr_cases.c
)
if(CONFIG_SCHED_THREAD_USAGE_ANALYSIS)
  target_compile_definitions(app PRIVATE EMBR_OS_CPU_STATS) # The cases insist on it
endif()

# As strict as Embr's own builds, but for what Zephyr's headers don't keep to.
include(${_embr_os}/../../cmake/EmbrWarnings.cmake)
list(REMOVE_ITEM EMBR_STRICT_C_WARNING_FLAGS -Wpedantic -Wstrict-prototypes)
target_compile_options(app PRIVATE ${EMBR_STRICT_C_WARNING_FLAGS})
target_compile_options(embr_os_zephyr PRIVATE ${EMBR_STRICT_C_WARNING_FLAGS})
