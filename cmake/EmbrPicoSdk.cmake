# Raspberry Pi Pico SDK integration for EMBR_HAL_BACKEND=rp2350.
#
# Selects PICO_PLATFORM (rp2350-arm-s or rp2350-riscv) and PICO_BOARD (pico2),
# resolves the matching Arm or RISC-V toolchain before pico_sdk_init(), fetches
# pico-sdk via FetchContent when PICO_SDK_PATH is not provided, and isolates
# external SDK targets from Embr's strict compiler/CMake warning policies.

include_guard(GLOBAL)

set(_EMBR_PICO_CMAKE_DIR "${CMAKE_CURRENT_LIST_DIR}")
set(EMBR_PICO_SDK_TAG "2.2.0" CACHE STRING "pico-sdk tag fetched when PICO_SDK_PATH is unset")

macro(embr_configure_pico_sdk_toolchain)
  set(EMBR_RP2350_ISA "arm" CACHE STRING "RP2350 CPU ISA (arm or riscv)")
  set_property(CACHE EMBR_RP2350_ISA PROPERTY STRINGS "arm" "riscv")
  if(NOT EMBR_RP2350_ISA MATCHES "^(arm|riscv)$")
    message(FATAL_ERROR "EMBR_RP2350_ISA must be 'arm' or 'riscv' (got '${EMBR_RP2350_ISA}').")
  endif()

  if(EMBR_RP2350_ISA STREQUAL "arm")
    set(PICO_PLATFORM "rp2350-arm-s" CACHE STRING "Pico SDK platform" FORCE)
    include("${_EMBR_PICO_CMAKE_DIR}/EmbrArmToolchain.cmake")
    embr_resolve_arm_toolchain()
    set(PICO_TOOLCHAIN_PATH "${EMBR_ARM_TOOLCHAIN_PATH}" CACHE PATH "Pico SDK toolchain root" FORCE)
  else()
    set(PICO_PLATFORM "rp2350-riscv" CACHE STRING "Pico SDK platform" FORCE)
    include("${_EMBR_PICO_CMAKE_DIR}/EmbrRiscvToolchain.cmake")
    embr_resolve_riscv_toolchain()
    set(PICO_TOOLCHAIN_PATH "${EMBR_RISCV_TOOLCHAIN_PATH}" CACHE PATH "Pico SDK toolchain root" FORCE)
    if(EMBR_RISCV_TOOLCHAIN_PREFIX)
      set(PICO_GCC_TRIPLE "${EMBR_RISCV_TOOLCHAIN_PREFIX}" CACHE STRING "Pico SDK RISC-V GCC triple" FORCE)
    endif()
  endif()

  # The workbench may put another build's `_deps/picotool-build` on PATH, for its picotool.exe.
  # On Windows find_package() looks for a config in each PATH folder itself, and that one
  # belongs to a build tree, without its targets file: picotool's own config is never in one.
  set(_embr_path "$ENV{PATH}")
  if(CMAKE_HOST_WIN32)
    string(REPLACE "\\" "/" _embr_path "${_embr_path}")
  else()
    string(REPLACE ":" ";" _embr_path "${_embr_path}")
  endif()
  foreach(_embr_dir IN LISTS _embr_path)
    if(_embr_dir MATCHES "/_deps/picotool-build/?$")
      list(APPEND CMAKE_IGNORE_PATH "${_embr_dir}")
    endif()
  endforeach()
  unset(_embr_path)

  # Discover pre-installed picotool (PATH, repo-local .tools/picotool/, Homebrew)
  # so pico-sdk skips building it from source when already available.
  if(NOT picotool_DIR AND NOT PICOTOOL_PATH)
    find_program(_embr_picotool_exe
      NAMES picotool
      HINTS
        "${CMAKE_SOURCE_DIR}/.tools/picotool"
        "${CMAKE_SOURCE_DIR}/.tools/picotool/bin"
        "${_EMBR_PICO_CMAKE_DIR}/../.tools/picotool"
        "${_EMBR_PICO_CMAKE_DIR}/../.tools/picotool/bin"
        "/opt/homebrew/bin"
        "/usr/local/bin"
    )
    if(_embr_picotool_exe)
      get_filename_component(_embr_picotool_bin "${_embr_picotool_exe}" DIRECTORY)
      get_filename_component(_embr_picotool_root "${_embr_picotool_bin}" DIRECTORY)
      if(EXISTS "${_embr_picotool_root}/lib/cmake/picotool/picotoolConfig.cmake")
        set(picotool_DIR "${_embr_picotool_root}/lib/cmake/picotool" CACHE PATH "picotool CMake config dir")
      endif()
      set(PICOTOOL_PATH "${_embr_picotool_exe}" CACHE FILEPATH "Path to picotool executable")
    endif()
    unset(_embr_picotool_exe CACHE)
  endif()

  if(NOT PICO_BOARD)
    set(PICO_BOARD "pico2" CACHE STRING "Pico SDK board")
  endif()

  # Resolve or fetch pico-sdk before project() so pico_sdk_init.cmake sets CMAKE_TOOLCHAIN_FILE.
  set(_embr_pico_sdk_path "")
  if(PICO_SDK_PATH)
    set(_embr_pico_sdk_path "${PICO_SDK_PATH}")
  elseif(DEFINED ENV{PICO_SDK_PATH} AND NOT "$ENV{PICO_SDK_PATH}" STREQUAL "")
    set(_embr_pico_sdk_path "$ENV{PICO_SDK_PATH}")
  endif()

  if(NOT _embr_pico_sdk_path)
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

    include("${_EMBR_PICO_CMAKE_DIR}/EmbrGitDownload.cmake")
    embr_declare_git(
      pico_sdk
      GIT_REPOSITORY https://github.com/raspberrypi/pico-sdk.git
      GIT_TAG        ${EMBR_PICO_SDK_TAG}
      SUBMODULES     lib/tinyusb
    )
    FetchContent_GetProperties(pico_sdk)
    if(NOT pico_sdk_POPULATED)
      FetchContent_Populate(pico_sdk)
    endif()
    set(_embr_pico_sdk_path "${pico_sdk_SOURCE_DIR}")

    if(POLICY CMP0218)
      cmake_diagnostic(POP)
    else()
      set(CMAKE_WARN_DEPRECATED "${_embr_prev_warn_deprecated}")
      unset(_embr_prev_warn_deprecated)
    endif()
    cmake_policy(POP)
  endif()

  file(TO_CMAKE_PATH "${_embr_pico_sdk_path}" _embr_pico_sdk_path)
  set(PICO_SDK_PATH "${_embr_pico_sdk_path}" CACHE PATH "Path to the Raspberry Pi Pico SDK" FORCE)
  set(ENV{PICO_SDK_PATH} "${_embr_pico_sdk_path}")

  # Isolate external pico-sdk preload scripts from strict developer/deprecation warnings.
  set(_embr_had_suppress_dev FALSE)
  if(DEFINED CMAKE_SUPPRESS_DEVELOPER_WARNINGS)
    set(_embr_had_suppress_dev TRUE)
    set(_embr_prev_suppress_dev "${CMAKE_SUPPRESS_DEVELOPER_WARNINGS}")
  endif()
  set(CMAKE_SUPPRESS_DEVELOPER_WARNINGS TRUE)
  if(POLICY CMP0218)
    cmake_policy(PUSH)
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

  include("${PICO_SDK_PATH}/pico_sdk_init.cmake")

  if(POLICY CMP0218)
    cmake_diagnostic(POP)
    cmake_policy(POP)
  else()
    set(CMAKE_WARN_DEPRECATED "${_embr_prev_warn_deprecated}")
    unset(_embr_prev_warn_deprecated)
  endif()
  if(_embr_had_suppress_dev)
    set(CMAKE_SUPPRESS_DEVELOPER_WARNINGS "${_embr_prev_suppress_dev}")
    unset(_embr_prev_suppress_dev)
  else()
    unset(CMAKE_SUPPRESS_DEVELOPER_WARNINGS)
  endif()
  unset(_embr_had_suppress_dev)

  set(_embr_languages_fw C CXX ASM)
endmacro()

macro(embr_init_pico_sdk)
  set(_embr_had_suppress_dev FALSE)
  if(DEFINED CMAKE_SUPPRESS_DEVELOPER_WARNINGS)
    set(_embr_had_suppress_dev TRUE)
    set(_embr_prev_suppress_dev "${CMAKE_SUPPRESS_DEVELOPER_WARNINGS}")
  endif()
  set(CMAKE_SUPPRESS_DEVELOPER_WARNINGS TRUE)
  if(POLICY CMP0218)
    cmake_policy(PUSH)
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

  pico_sdk_init()

  # GPIO through SIO's memory-mapped registers on both ISAs. The Cortex-M33's
  # GPIO coprocessor (gpioc, MCR/MCRR p0) has no Hazard3 equivalent and no
  # Renode implementation: the digital twin can only emulate it by trapping
  # every access as a fault, which makes the display's CS/DC toggling crawl.
  # SIO is the same hardware on silicon, so one code path serves both ISAs.
  option(EMBR_RP2350_GPIO_COPROCESSOR
    "Use the RP2350 Cortex-M33 GPIO coprocessor (not modelled in Renode)" OFF)
  if(EMBR_RP2350_GPIO_COPROCESSOR)
    add_compile_definitions(PICO_USE_GPIO_COPROCESSOR=1)
  else()
    add_compile_definitions(PICO_USE_GPIO_COPROCESSOR=0)
  endif()

  # No build date in the binary info (`picotool info` shows none): the same
  # source then gives the same image on any day.
  add_compile_definitions(PICO_NO_BI_PROGRAM_BUILD_DATE=1)

  if(POLICY CMP0218)
    cmake_diagnostic(POP)
    cmake_policy(POP)
  else()
    set(CMAKE_WARN_DEPRECATED "${_embr_prev_warn_deprecated}")
    unset(_embr_prev_warn_deprecated)
  endif()
  if(_embr_had_suppress_dev)
    set(CMAKE_SUPPRESS_DEVELOPER_WARNINGS "${_embr_prev_suppress_dev}")
    unset(_embr_prev_suppress_dev)
  else()
    unset(CMAKE_SUPPRESS_DEVELOPER_WARNINGS)
  endif()
  unset(_embr_had_suppress_dev)
endmacro()

# embr_target_link_pico_sdk(<static library> <SDK library>...)
#   The SDK's libraries are INTERFACE targets that carry their sources: linked
#   to a static library, each compiles into it again, with everything it needs.
#   This gives <static library> their headers only, and collects their code in
#   one archive for all of them, embr_pico_sdk. A program still compiles its
#   own runtime (pico_stdlib, from its board), which wins over the archive's.
function(embr_target_link_pico_sdk target)
  if(NOT TARGET embr_pico_sdk)
    set(_anchor "${CMAKE_BINARY_DIR}/embr_generated/embr_pico_sdk.c")
    file(CONFIGURE OUTPUT "${_anchor}" CONTENT "typedef int embrPicoSdkAnchor_t;\n")
    add_library(embr_pico_sdk STATIC "${_anchor}")
  endif()
  foreach(_lib IN LISTS ARGN)
    target_link_libraries(${target} PRIVATE ${_lib}_headers)
    target_link_libraries(embr_pico_sdk PRIVATE ${_lib})
  endforeach()
  if(TARGET hardware_riscv_headers)
    # hardware_hazard3_headers includes these without saying so (SDK 2.2.0).
    target_link_libraries(${target} PRIVATE hardware_riscv_headers)
  endif()
  target_link_libraries(${target} PRIVATE embr_pico_sdk)
endfunction()

function(embr_pico_generate_outputs target)
  if(COMMAND pico_add_extra_outputs)
    pico_add_extra_outputs(${target})
  endif()
endfunction()
