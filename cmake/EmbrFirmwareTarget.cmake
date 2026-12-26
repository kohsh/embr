include_guard(GLOBAL)

# Backend-dispatched firmware toolchain and target CPU/FPU ABI configuration.
#
# Supported EMBR_HAL_BACKEND values: host, stm32f4, stm32g4, rp2350, espidf.
# Supported EMBR_OS_BACKEND values:  none, freertos, espidf.
#
# Centralizes MCU-specific toolchain selection and ABI flags so portable C11
# libraries (codec, os, drivers) remain completely MCU-agnostic in CMake.

set(_EMBR_FIRMWARE_CMAKE_DIR "${CMAKE_CURRENT_LIST_DIR}")

macro(embr_validate_backends)
  if(NOT EMBR_HAL_BACKEND MATCHES "^(host|stm32f4|stm32g4|rp2350|espidf)$")
    message(FATAL_ERROR
      "Unsupported EMBR_HAL_BACKEND '${EMBR_HAL_BACKEND}'. "
      "Supported: host, stm32f4, stm32g4, rp2350, espidf"
    )
  endif()
  if(NOT EMBR_OS_BACKEND MATCHES "^(none|freertos|espidf)$")
    message(FATAL_ERROR
      "Unsupported EMBR_OS_BACKEND '${EMBR_OS_BACKEND}'. "
      "Supported: none, freertos, espidf"
    )
  endif()
endmacro()

macro(embr_configure_firmware_toolchain)
  embr_validate_backends()

  if(EMBR_HAL_BACKEND MATCHES "^(stm32f4|stm32g4)$")
    include("${_EMBR_FIRMWARE_CMAKE_DIR}/EmbrArmToolchain.cmake")
    embr_resolve_arm_toolchain()

    if(POLICY CMP0218)
      cmake_policy(PUSH)
      cmake_policy(SET CMP0218 NEW)
      cmake_diagnostic(PUSH)
      cmake_diagnostic(SET CMD_DEPRECATED IGNORE)
      if(CMAKE_VERSION VERSION_GREATER_EQUAL 4.5)
        cmake_diagnostic(SET CMD_STRICT IGNORE RECURSE)
      endif()
      include(FetchContent)
    else()
      set(_embr_prev_warn_deprecated "${CMAKE_WARN_DEPRECATED}")
      set(CMAKE_WARN_DEPRECATED OFF)
      include(FetchContent)
    endif()

    FetchContent_Declare(
      stm32-cmake
      GIT_REPOSITORY https://github.com/ObKo/stm32-cmake/
      GIT_TAG        8cafff4e6fc97bbdee786129fcd79180d757014e
      GIT_PROGRESS   TRUE
    )
    # The version stm32-cmake uses, without the 330 MB of it nobody here needs.
    # Declared before its toolchain file does, as the first declaration wins.
    include("${_EMBR_FIRMWARE_CMAKE_DIR}/EmbrGitDownload.cmake")
    embr_declare_git(
      STM32-CMSIS
      GIT_REPOSITORY https://github.com/STMicroelectronics/cmsis_core.git
      GIT_TAG        96d6da4e252b06dcfdc041e7df23e86161c33007 # v5.6.0
      EXCLUDE        DSP NN docs
    )
    FetchContent_MakeAvailable(stm32-cmake)

    if(POLICY CMP0218)
      cmake_diagnostic(POP)
      cmake_policy(POP)
    else()
      set(CMAKE_WARN_DEPRECATED "${_embr_prev_warn_deprecated}")
      unset(_embr_prev_warn_deprecated)
    endif()

    set(CMAKE_TOOLCHAIN_FILE ${stm32-cmake_SOURCE_DIR}/cmake/stm32_gcc.cmake)
    set(_embr_languages_fw C ASM)

  elseif(EMBR_HAL_BACKEND STREQUAL "rp2350")
    include("${_EMBR_FIRMWARE_CMAKE_DIR}/EmbrPicoSdk.cmake")
    embr_configure_pico_sdk_toolchain()

  elseif(EMBR_HAL_BACKEND STREQUAL "espidf")
    include("${_EMBR_FIRMWARE_CMAKE_DIR}/EmbrEspIdf.cmake")
    embr_configure_espidf_toolchain()

  else()
    message(FATAL_ERROR
      "EMBR_HAL_BACKEND='${EMBR_HAL_BACKEND}' is not a firmware backend. "
      "Supported firmware backends: stm32f4, stm32g4, rp2350, espidf"
    )
  endif()
endmacro()

macro(embr_configure_firmware_target_abi)
  embr_validate_backends()

  if(EMBR_HAL_BACKEND STREQUAL "stm32f4" OR EMBR_HAL_BACKEND STREQUAL "stm32g4")
    if(POLICY CMP0218)
      cmake_policy(PUSH)
      cmake_policy(SET CMP0218 NEW)
      cmake_diagnostic(PUSH)
      cmake_diagnostic(SET CMD_DEPRECATED IGNORE)
      if(CMAKE_VERSION VERSION_GREATER_EQUAL 4.5)
        cmake_diagnostic(SET CMD_STRICT IGNORE RECURSE)
      endif()
    endif()
    if(EMBR_HAL_BACKEND STREQUAL "stm32f4")
      include(stm32/f4)
    else()
      include(stm32/g4)
    endif()
    if(POLICY CMP0218)
      cmake_diagnostic(POP)
      cmake_policy(POP)
    endif()
    # Propagate Cortex-M4F Thumb-2 hard-float ABI and dead-strip section flags to all firmware
    # targets (including portable libraries and RTOS kernel sources) so portable CMakeLists
    # never reference STM32::F4 or STM32::G4.
    set(_embr_cm4f_abi_flags "-mthumb -mcpu=cortex-m4 -mfpu=fpv4-sp-d16 -mfloat-abi=hard")
    string(APPEND CMAKE_C_FLAGS " ${_embr_cm4f_abi_flags} -ffunction-sections -fdata-sections")
    string(APPEND CMAKE_ASM_FLAGS " ${_embr_cm4f_abi_flags} -ffunction-sections -fdata-sections")
    string(APPEND CMAKE_EXE_LINKER_FLAGS " ${_embr_cm4f_abi_flags} -Wl,--gc-sections")
    set(EMBR_FREERTOS_PORT "GCC_ARM_CM4F" CACHE STRING "FreeRTOS port matching active EMBR_HAL_BACKEND" FORCE)

  elseif(EMBR_HAL_BACKEND STREQUAL "rp2350")
    embr_init_pico_sdk()
    string(APPEND CMAKE_C_FLAGS " -ffunction-sections -fdata-sections")
    string(APPEND CMAKE_CXX_FLAGS " -ffunction-sections -fdata-sections")
    if(EMBR_RP2350_ISA STREQUAL "riscv")
      set(EMBR_FREERTOS_PORT "RP2350_RISC-V" CACHE STRING "FreeRTOS port matching active EMBR_HAL_BACKEND" FORCE)
    else()
      set(EMBR_FREERTOS_PORT "RP2350_ARM_NTZ" CACHE STRING "FreeRTOS port matching active EMBR_HAL_BACKEND" FORCE)
    endif()

  elseif(EMBR_HAL_BACKEND STREQUAL "espidf")
    embr_espidf_configure_warnings()
    embr_init_espidf()

  else()
    message(FATAL_ERROR
      "Unsupported firmware EMBR_HAL_BACKEND '${EMBR_HAL_BACKEND}'. "
      "Supported: stm32f4, stm32g4, rp2350, espidf"
    )
  endif()
endmacro()
