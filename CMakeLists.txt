cmake_minimum_required(VERSION 3.21)

# Embr (embedded reuse): firmware building blocks and the host tooling to
# build, test and emulate them, consumed by products through FetchContent.
# Every module is versioned on its own (cmake/EmbrModule.cmake); the
# repository's version is the set released together.

# ==== Options & Cache Variables ===============================================

set(EMBR_TARGET "host" CACHE STRING "Build target toolchain (host or firmware)")
set_property(CACHE EMBR_TARGET PROPERTY STRINGS "host" "firmware")
if(NOT EMBR_TARGET MATCHES "^(host|firmware)$")
  message(FATAL_ERROR "EMBR_TARGET must be 'host' or 'firmware' (got '${EMBR_TARGET}').")
endif()

# Embr's own builds turn everything on; a consumer opts in.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  set(_embr_top_level ON)
else()
  set(_embr_top_level OFF)
endif()
option(EMBR_WITH_BOOT "Embr Boot: the bootloader's modules, Monocypher and the update tools" ${_embr_top_level})
option(EMBR_WITH_LINK "Embr Link: host byte streams (TCP, serial) on Standalone Asio; Embr Boot's update tools turn it on" ${_embr_top_level})
set(EMBR_MODULES "" CACHE STRING
  "The modules to build, with what they need (e.g. drv_st7789;drv_encoder); empty for all")
if(EMBR_MODULES)
  # The list decides, and Embr's own tests and reference boards need them all.
  set(EMBR_WITH_BOOT OFF)
  set(EMBR_WITH_LINK OFF)
  if(EMBR_MODULES MATCHES "(^|;)boot_")
    set(EMBR_WITH_BOOT ON)
  elseif(EMBR_MODULES MATCHES "(^|;)link_")
    set(EMBR_WITH_LINK ON)
  endif()
  set(EMBR_BUILD_TESTS OFF)
  set(EMBR_BUILD_FUZZERS OFF)
endif()
option(EMBR_BUILD_TESTS "Every module's unit tests" ${_embr_top_level})
option(EMBR_BUILD_FUZZERS "libFuzzer fuzz targets (use the host-fuzz preset)" OFF)
option(EMBR_SKIP_REQUIRES "Skip the REQUIRES checks (python/embr/versioning/min_builds.py only)" OFF)

# Backends. A consumer sets them before it fetches Embr; for firmware it also
# includes cmake/EmbrFirmwareTarget.cmake before its own project() (see
# Development).
if(EMBR_TARGET STREQUAL "firmware")
  set(EMBR_HAL_BACKEND "stm32f4" CACHE STRING "HAL backend (host, stm32f4, stm32g4, rp2350, or espidf)")
  set(EMBR_OS_BACKEND "freertos" CACHE STRING "OS backend (none, freertos, or espidf)")
  if(EMBR_HAL_BACKEND STREQUAL "stm32g4")
    set(EMBR_STM32_CHIP "STM32G474CE" CACHE STRING "STM32 chip for CMSIS and the HAL (e.g. STM32G474CE)")
    set(EMBR_STM32_DEVICE "G474xx" CACHE STRING "Its CMSIS device (the CMSIS::STM32::<device> target, e.g. G474xx)")
  elseif(EMBR_HAL_BACKEND STREQUAL "stm32f4")
    set(EMBR_STM32_CHIP "STM32F411CE" CACHE STRING "STM32 chip for CMSIS and the HAL (e.g. STM32F411CE)")
    set(EMBR_STM32_DEVICE "F411xE" CACHE STRING "Its CMSIS device (the CMSIS::STM32::<device> target, e.g. F411xE)")
  endif()
else()
  set(EMBR_HAL_BACKEND "host" CACHE STRING "HAL backend (host, stm32f4, stm32g4, or rp2350)")
  set(EMBR_OS_BACKEND "none" CACHE STRING "OS backend (none or freertos)")
endif()

# ==== Toolchain (must precede project()) ======================================

set(_embr_languages C CXX)
if(_embr_top_level AND EMBR_BUILD_FUZZERS)
  if(NOT DEFINED CMAKE_C_COMPILER AND NOT DEFINED ENV{CC})
    if(CMAKE_HOST_APPLE)
      if(EXISTS "/opt/homebrew/opt/llvm/bin/clang")
        set(CMAKE_C_COMPILER "/opt/homebrew/opt/llvm/bin/clang" CACHE FILEPATH "C compiler for fuzzing")
      elseif(EXISTS "/usr/local/opt/llvm/bin/clang")
        set(CMAKE_C_COMPILER "/usr/local/opt/llvm/bin/clang" CACHE FILEPATH "C compiler for fuzzing")
      endif()
    else()
      find_program(_embr_fuzz_clang clang)
      if(_embr_fuzz_clang)
        set(CMAKE_C_COMPILER "${_embr_fuzz_clang}" CACHE FILEPATH "C compiler for fuzzing")
      endif()
    endif()
  endif()
  if(NOT DEFINED CMAKE_CXX_COMPILER AND NOT DEFINED ENV{CXX})
    if(CMAKE_HOST_APPLE)
      if(EXISTS "/opt/homebrew/opt/llvm/bin/clang++")
        set(CMAKE_CXX_COMPILER "/opt/homebrew/opt/llvm/bin/clang++" CACHE FILEPATH "C++ compiler for fuzzing")
      elseif(EXISTS "/usr/local/opt/llvm/bin/clang++")
        set(CMAKE_CXX_COMPILER "/usr/local/opt/llvm/bin/clang++" CACHE FILEPATH "C++ compiler for fuzzing")
      endif()
    else()
      find_program(_embr_fuzz_clangxx clang++)
      if(_embr_fuzz_clangxx)
        set(CMAKE_CXX_COMPILER "${_embr_fuzz_clangxx}" CACHE FILEPATH "C++ compiler for fuzzing")
      endif()
    endif()
  endif()
endif()
if(_embr_top_level AND EMBR_TARGET STREQUAL "firmware")
  list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
  if(CMAKE_GENERATOR MATCHES "Visual Studio")
    include(EmbrFirmwareVsBridge)
    embr_configure_firmware_vs_bridge(embr
      STAGE
        reference/boot/bootloader/embr_reference_bootloader.elf
        reference/boot/test_app/embr_test_app_good.elf
      SOURCES "${CMAKE_SOURCE_DIR}/src/*.c" "${CMAKE_SOURCE_DIR}/src/*.h" "${CMAKE_SOURCE_DIR}/reference/*.c"
    )
    return()
  endif()
  include(EmbrFirmwareTarget)
  embr_configure_firmware_toolchain()
  set(_embr_languages ${_embr_languages_fw})
  # The Arm binutils' ar/ranlib on Windows name their temporary files so
  # that parallel runs in one directory collide: archive and link one at a
  # time there. Compiles still run in parallel.
  if(CMAKE_HOST_WIN32)
    set_property(GLOBAL APPEND PROPERTY JOB_POOLS embr_archive=1)
    set(CMAKE_JOB_POOL_LINK embr_archive)
  endif()
endif()

# ==== Project =================================================================

project(
  embr
  VERSION 5.4.1
  DESCRIPTION "Embedded reuse: firmware modules and their host tooling"
  HOMEPAGE_URL "https://github.com/kohsh/embr"
  LANGUAGES ${_embr_languages}
)

if(_embr_top_level AND EMBR_TARGET STREQUAL "firmware")
  embr_configure_firmware_target_abi()
endif()

if(MSVC AND CMAKE_GENERATOR MATCHES "Visual Studio")
  string(APPEND CMAKE_C_FLAGS " /MP")
  string(APPEND CMAKE_CXX_FLAGS " /MP")
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(EmbrWarnings)
include(EmbrBoardLibrary)
include(EmbrModule)
include(EmbrHostDeps)
embr_select_modules("${CMAKE_CURRENT_SOURCE_DIR}/src")

if(EMBR_TARGET STREQUAL "firmware" AND EMBR_HAL_BACKEND MATCHES "^(stm32f4|stm32g4)$")
  include(EmbrStm32)
  embr_module_selected(_embr_needs_stm32 "(hal|lite|os|board|boot_port|boot_app)_.*")
  if(_embr_needs_stm32)
    embr_find_stm32()
  endif()
  include(EmbrBootApp)
elseif(EMBR_TARGET STREQUAL "firmware" AND EMBR_HAL_BACKEND MATCHES "^(rp2350|espidf)$")
  include(EmbrBootApp)
endif()

if(EMBR_BUILD_TESTS AND EMBR_TARGET STREQUAL "host")
  enable_testing()
  include(GoogleTest)
  embr_fetch_googletest()
endif()

# The tick rate of the kernels that Embr configures itself. Everything that reads
# FreeRTOSConfig.h has to agree on it, and on the RP2350 each program compiles the kernel.
set(EMBR_OS_TICK_HZ "" CACHE STRING "Tick rate in Hz (empty: 1000)")
if(EMBR_OS_TICK_HZ)
  string(APPEND CMAKE_C_FLAGS " -DEMBR_OS_TICK_HZ=${EMBR_OS_TICK_HZ}")
  string(APPEND CMAKE_CXX_FLAGS " -DEMBR_OS_TICK_HZ=${EMBR_OS_TICK_HZ}")
endif()
set(EMBR_OS_CORES "1" CACHE STRING
  "On how many cores Embr's FreeRTOS configuration runs tasks (2: the RP2350 only)")
if(NOT EMBR_OS_CORES STREQUAL "1")
  if(NOT EMBR_OS_CORES STREQUAL "2" OR NOT EMBR_HAL_BACKEND STREQUAL "rp2350")
    message(FATAL_ERROR "EMBR_OS_CORES is 1, or 2 on the RP2350 (got '${EMBR_OS_CORES}'). "
      "On the ESP32s ESP-IDF's kernel has both cores anyway.")
  endif()
  string(APPEND CMAKE_C_FLAGS " -DEMBR_OS_CORES=${EMBR_OS_CORES}")
  string(APPEND CMAKE_CXX_FLAGS " -DEMBR_OS_CORES=${EMBR_OS_CORES}")
  string(APPEND CMAKE_ASM_FLAGS " -DEMBR_OS_CORES=${EMBR_OS_CORES}")
endif()
option(EMBR_OS_CPU_STATS
  "embrOsTaskList() knows each task's share of the time (costs a little at each switch)" OFF)
if(EMBR_OS_CPU_STATS)
  string(APPEND CMAKE_C_FLAGS " -DEMBR_OS_CPU_STATS")
  string(APPEND CMAKE_CXX_FLAGS " -DEMBR_OS_CPU_STATS")
endif()
option(EMBR_FREERTOS_HEAP
  "FreeRTOS with heap_4; OFF needs configSUPPORT_DYNAMIC_ALLOCATION 0" ON)
if(NOT EMBR_FREERTOS_HEAP)
  string(APPEND CMAKE_C_FLAGS " -DEMBR_FREERTOS_NO_HEAP")
endif()

# ==== Subdirectories ==========================================================

add_subdirectory(src)
if(_embr_top_level AND EMBR_WITH_BOOT AND NOT EMBR_MODULES)
  add_subdirectory(reference)
endif()
if(_embr_top_level AND EMBR_TARGET STREQUAL "firmware" AND NOT EMBR_MODULES)
  add_subdirectory(examples)
endif()

if(_embr_top_level AND EMBR_BUILD_TESTS AND EMBR_TARGET STREQUAL "host")
  find_package(Python3 COMPONENTS Interpreter)
  if(Python3_FOUND)
    add_test(
      NAME Workbench.Python
      COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/python/embr/workbench/test_workbench.py
    )
    set_tests_properties(Workbench.Python PROPERTIES
      LABELS "workbench"
      TIMEOUT 180 # Against a hang: CTest starts all tests at once
    )
    add_test(
      NAME E2e.Python
      COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/python/embr/test_e2e.py
    )
    set_tests_properties(E2e.Python PROPERTIES
      LABELS "workbench"
      TIMEOUT 180 # Against a hang: CTest starts all tests at once
    )
    add_test(
      NAME Emulator.Python
      COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/python/embr/test_emulator.py
    )
    set_tests_properties(Emulator.Python PROPERTIES
      LABELS "workbench"
      TIMEOUT 180 # Against a hang: CTest starts all tests at once
    )
    add_test(
      NAME Notices.Python
      COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/python/embr/test_check_notices.py
    )
    set_tests_properties(Notices.Python PROPERTIES
      LABELS "workbench"
      TIMEOUT 180 # Against a hang: CTest starts all tests at once
    )
    add_test(
      NAME Sbom.Python
      COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/python/embr/test_sbom.py
    )
    set_tests_properties(Sbom.Python PROPERTIES
      LABELS "workbench"
      TIMEOUT 180 # Against a hang: CTest starts all tests at once
    )
    add_test(
      NAME Layout.Python
      COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/python/embr/test_layout.py
    )
    set_tests_properties(Layout.Python PROPERTIES
      LABELS "workbench"
      TIMEOUT 180 # Against a hang: CTest starts all tests at once
    )
    add_test(
      NAME Coverage.Python
      COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/python/embr/test_coverage_report.py
    )
    set_tests_properties(Coverage.Python PROPERTIES
      LABELS "workbench"
      TIMEOUT 180 # Against a hang: CTest starts all tests at once
    )
  endif()
endif()

embr_check_modules()
embr_check_object_libraries()
