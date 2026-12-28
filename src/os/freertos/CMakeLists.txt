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
if(EMBR_FREERTOS_HEAP)
  set(FREERTOS_HEAP "4" CACHE STRING "FreeRTOS heap implementation" FORCE)
  set(_embr_freertos_pico_library FreeRTOS-Kernel-Heap4)
else()
  unset(FREERTOS_HEAP CACHE)
  set(_embr_freertos_pico_library FreeRTOS-Kernel)
endif()

# ==== Dependencies ============================================================

if(COMMAND cmake_diagnostic AND CMAKE_VERSION VERSION_GREATER_EQUAL 4.5)
  cmake_diagnostic(PUSH)
  cmake_diagnostic(SET CMD_STRICT IGNORE RECURSE)
  include(FetchContent)
  cmake_diagnostic(POP)
else()
  include(FetchContent)
endif()

# The kernel's build needs a `freertos_config` target exposing
# FreeRTOSConfig.h before it is fetched.
if(NOT TARGET freertos_config)
  add_library(freertos_config INTERFACE)
  target_include_directories(freertos_config
    INTERFACE
      ${EMBR_FREERTOS_CONFIG_DIR}
  )
endif()

# SystemView, Tracealyzer and the like define the kernel's trace macros. Everything that
# compiles FreeRTOSConfig.h has to see the same ones.
set(EMBR_OS_TRACE_HEADER "" CACHE FILEPATH
  "A header with FreeRTOS's trace macros, such as SEGGER_SYSVIEW_FreeRTOS.h (empty: none)")
set(_embr_freertos_config_dirs ${EMBR_FREERTOS_CONFIG_DIR})
if(EMBR_OS_TRACE_HEADER)
  set(_embr_trace_dir "${CMAKE_CURRENT_BINARY_DIR}/trace")
  file(CONFIGURE OUTPUT "${_embr_trace_dir}/embr_os_trace_header.h"
    CONTENT "#include \"@EMBR_OS_TRACE_HEADER@\"\n" @ONLY)
  list(APPEND _embr_freertos_config_dirs "${_embr_trace_dir}")
  target_include_directories(freertos_config INTERFACE "${_embr_trace_dir}")
endif()

set(_embr_freertos_submodules "")
if(EMBR_HAL_BACKEND STREQUAL "rp2350")
  set(_embr_freertos_submodules portable/ThirdParty/Community-Supported-Ports)
endif()
include(EmbrGitDownload)
embr_declare_git(
  freertos_kernel
  GIT_REPOSITORY https://github.com/FreeRTOS/FreeRTOS-Kernel.git
  GIT_TAG        89592801dd8b73329a7583719b7e3567b50910e5 # V11.3.3
  SUBMODULES     ${_embr_freertos_submodules}
)

if(EMBR_HAL_BACKEND STREQUAL "rp2350")
  cmake_policy(PUSH)
  if(POLICY CMP0169)
    cmake_policy(SET CMP0169 OLD)
  endif()
  if(POLICY CMP0218)
    cmake_policy(SET CMP0218 NEW)
    cmake_diagnostic(PUSH)
    cmake_diagnostic(SET CMD_DEPRECATED IGNORE)
    if(CMAKE_VERSION VERSION_GREATER_EQUAL 4.5)
      cmake_diagnostic(SET CMD_STRICT IGNORE RECURSE)
    endif()
  else()
    set(_embr_prev_warn_deprecated "${CMAKE_WARN_DEPRECATED}")
    set(CMAKE_WARN_DEPRECATED OFF)
  endif()

  FetchContent_GetProperties(freertos_kernel)
  if(NOT freertos_kernel_POPULATED)
    FetchContent_Populate(freertos_kernel)
  endif()

  if(POLICY CMP0218)
    cmake_diagnostic(POP)
  else()
    set(CMAKE_WARN_DEPRECATED "${_embr_prev_warn_deprecated}")
    unset(_embr_prev_warn_deprecated)
  endif()
  cmake_policy(POP)

  set(FREERTOS_KERNEL_PATH "${freertos_kernel_SOURCE_DIR}" CACHE PATH "FreeRTOS Kernel root" FORCE)
  set(FREERTOS_CONFIG_FILE_DIRECTORY "${EMBR_FREERTOS_CONFIG_DIR}" CACHE PATH "FreeRTOSConfig.h dir" FORCE)
  include("${freertos_kernel_SOURCE_DIR}/portable/ThirdParty/Community-Supported-Ports/GCC/${EMBR_FREERTOS_PORT}/library.cmake")

  # Compile FreeRTOS kernel sources into a separate third-party archive so
  # Embr's strict compiler warnings apply only to os_freertos.c and kernel
  # sources are compiled once (not propagated via INTERFACE_SOURCES).
  add_library(embr_freertos_rp2350_port STATIC "${freertos_kernel_SOURCE_DIR}/include/FreeRTOS.h")
  set_source_files_properties("${freertos_kernel_SOURCE_DIR}/include/FreeRTOS.h" PROPERTIES HEADER_FILE_ONLY TRUE)
  target_link_libraries(embr_freertos_rp2350_port PRIVATE ${_embr_freertos_pico_library})
  if(EMBR_FREERTOS_PORT STREQUAL "RP2350_RISC-V")
    set(_embr_rtos_port_inc "${freertos_kernel_SOURCE_DIR}/portable/ThirdParty/Community-Supported-Ports/GCC/RP2350_RISC-V/include")
  else()
    set(_embr_rtos_port_inc "${freertos_kernel_SOURCE_DIR}/portable/ThirdParty/Community-Supported-Ports/GCC/RP2350_ARM_NTZ/non_secure")
  endif()
  target_include_directories(embr_freertos_rp2350_port
    SYSTEM PUBLIC
      "${freertos_kernel_SOURCE_DIR}/include"
      "${_embr_rtos_port_inc}"
      ${_embr_freertos_config_dirs}
  )
  target_link_libraries(embr_freertos_rp2350_port
    PUBLIC
      pico_base_headers
      hardware_clocks_headers
      hardware_exception_headers
      pico_multicore_headers
    PRIVATE  # Compiled here, with the kernel's own settings
      hardware_clocks
      hardware_exception
      pico_multicore
  )
  target_compile_definitions(embr_freertos_rp2350_port
    PUBLIC
      LIB_FREERTOS_KERNEL=1
      FREE_RTOS_KERNEL_SMP=1
      PICO_CONFIG_RTOS_ADAPTER_HEADER=${_embr_rtos_port_inc}/freertos_sdk_config.h
  )
  set(_embr_freertos_target embr_freertos_rp2350_port)
else()
  embr_make_third_party_available(freertos_kernel)
  set(_embr_freertos_target freertos_kernel)
endif()

# For embr::os_hal, which needs FreeRTOS's own headers too.
set(EMBR_FREERTOS_TARGET ${_embr_freertos_target} CACHE INTERNAL "")

# ==== Target Definition =======================================================

add_library(embr_os_freertos STATIC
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
  os_freertos.c
  port.c
)
add_library(embr::os_freertos ALIAS embr_os_freertos)

target_include_directories(embr_os_freertos
  PRIVATE
    ${_embr_freertos_config_dirs}
)

target_link_libraries(embr_os_freertos
  PUBLIC
    embr::os
  PRIVATE
    ${_embr_freertos_target}
)

if(EMBR_FREERTOS_PORT STREQUAL "RP2350_RISC-V")
  # The tick: the port's single-core tick handler never switches context
  # (rp2350_riscv_tick.c). The anchor makes the linker take this object so its
  # strong vPortSetupTimerInterrupt() replaces the port's weak one.
  target_sources(embr_os_freertos PRIVATE rp2350_riscv_tick.c)
  embr_target_link_pico_sdk(embr_os_freertos
    hardware_clocks
    hardware_irq
    hardware_riscv_platform_timer
  )
  target_link_options(embr_os_freertos
    INTERFACE "LINKER:--undefined=embrOsFreertosRp2350RiscvTickAnchor"
  )
  embr_enable_strict_c_warnings_on_sources(rp2350_riscv_tick.c)
endif()

if(EMBR_OS_CORES STREQUAL "2")
  # Flash writes with tasks on both cores. The anchor makes the linker take this file, so that
  # its helper replaces the SDK's weak one, whichever library comes first.
  target_sources(embr_os_freertos PRIVATE rp2350_flash_safety.c)
  embr_target_link_pico_sdk(embr_os_freertos hardware_sync pico_flash)
  target_link_options(embr_os_freertos INTERFACE "LINKER:--undefined=embrOsFreertosRp2350FlashSafetyAnchor")
  embr_enable_strict_c_warnings_on_sources(rp2350_flash_safety.c)
endif()

target_compile_features(embr_os_freertos PUBLIC c_std_11)
if(EMBR_HAL_BACKEND STREQUAL "rp2350")
  embr_enable_strict_c_warnings_on_sources(../common/event.c ../common/queue.c ../common/semaphore.c ../common/status.c ../common/wait_list.c ../kernel/wait.c ../kernel/info.c ../kernel/kernel.c ../kernel/mutex.c ../kernel/task.c ../kernel/task_list.c os_freertos.c port.c ../common/pool.c ../common/stream.c ../common/timer.c ../common/work.c)
  embr_enable_fatal_link_warnings(embr_os_freertos)
else()
  embr_enable_strict_c_warnings(embr_os_freertos)
endif()
