include_guard(GLOBAL)

# Backend-dispatched firmware toolchain and target CPU/FPU ABI configuration.
#
# Centralizes MCU-specific toolchain selection and ABI flags (such as Cortex-M4F
# hard-float flags for STM32F4) so portable C11 libraries (
# codec, os, drivers) remain completely MCU-agnostic in CMake.

set(_EMBR_FIRMWARE_CMAKE_DIR "${CMAKE_CURRENT_LIST_DIR}")

macro(embr_configure_firmware_toolchain)
  if(EMBR_HAL_BACKEND STREQUAL "stm32f4")
    include("${_EMBR_FIRMWARE_CMAKE_DIR}/EmbrArmToolchain.cmake")
    embr_resolve_arm_toolchain()

    include(FetchContent)
    FetchContent_Declare(
      stm32-cmake
      GIT_REPOSITORY https://github.com/ObKo/stm32-cmake/
      GIT_TAG        8cafff4e6fc97bbdee786129fcd79180d757014e
      GIT_PROGRESS   TRUE
    )
    FetchContent_MakeAvailable(stm32-cmake)

    set(CMAKE_TOOLCHAIN_FILE ${stm32-cmake_SOURCE_DIR}/cmake/stm32_gcc.cmake)
    set(_embr_languages_fw C ASM)
  else()
    message(FATAL_ERROR "Unsupported EMBR_HAL_BACKEND '${EMBR_HAL_BACKEND}'. Supported: stm32f4")
  endif()
endmacro()

macro(embr_configure_firmware_target_abi)
  if(EMBR_HAL_BACKEND STREQUAL "stm32f4")
    include(stm32/f4)
    # Propagate Cortex-M4F Thumb-2 hard-float ABI and dead-strip section flags to all firmware
    # targets (including portable libraries and RTOS kernel sources) so portable CMakeLists
    # never reference STM32::F4. They are part of the toolchain, so they go in the language
    # flags every target inherits rather than in directory-wide add_*_options() commands.
    set(_embr_cm4f_abi_flags "-mthumb -mcpu=cortex-m4 -mfpu=fpv4-sp-d16 -mfloat-abi=hard")
    string(APPEND CMAKE_C_FLAGS " ${_embr_cm4f_abi_flags} -ffunction-sections -fdata-sections")
    string(APPEND CMAKE_ASM_FLAGS " ${_embr_cm4f_abi_flags} -ffunction-sections -fdata-sections")
    string(APPEND CMAKE_EXE_LINKER_FLAGS " ${_embr_cm4f_abi_flags} -Wl,--gc-sections")
    set(EMBR_FREERTOS_PORT "GCC_ARM_CM4F" CACHE STRING "FreeRTOS port matching active EMBR_HAL_BACKEND")
  else()
    message(FATAL_ERROR "Unsupported EMBR_HAL_BACKEND '${EMBR_HAL_BACKEND}'. Supported: stm32f4")
  endif()
endmacro()
