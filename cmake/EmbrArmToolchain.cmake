# Auto-discover an installed Arm GNU Toolchain (arm-none-eabi-gcc) or download
# the official Arm GNU Toolchain binary archive via CMake FetchContent so
# firmware presets configure and build out-of-the-box on Linux, macOS, and Windows.

option(
  EMBR_FORCE_FETCH_ARM_TOOLCHAIN
  "Always fetch the Arm GNU Toolchain via CMake FetchContent instead of using a system installation"
  OFF
)

function(_embr_find_toolchain_root_from_gcc gcc_exe out_var)
  if(NOT gcc_exe OR NOT EXISTS "${gcc_exe}")
    set(${out_var} "" PARENT_SCOPE)
    return()
  endif()
  get_filename_component(_bin_dir "${gcc_exe}" DIRECTORY)
  get_filename_component(_root_dir "${_bin_dir}" DIRECTORY)
  file(TO_CMAKE_PATH "${_root_dir}" _root_dir)
  set(${out_var} "${_root_dir}" PARENT_SCOPE)
endfunction()

include("${CMAKE_CURRENT_LIST_DIR}/EmbrToolchainCheck.cmake")

# The Arm GNU Toolchain release that Embr builds with, and its GCC version.
set(EMBR_ARM_TOOLCHAIN_RELEASE "13.2.rel1" CACHE INTERNAL "The Arm GNU Toolchain release Embr expects")
set(EMBR_ARM_GCC_VERSION "13.2.1" CACHE INTERNAL "Its GCC version")

function(embr_resolve_arm_toolchain)
  set(_embr_exe "")
  if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Windows")
    set(_embr_exe ".exe")
  endif()

  set(_resolved_root "")

  if(NOT EMBR_FORCE_FETCH_ARM_TOOLCHAIN)
    # 1. Respect explicit EMBR_ARM_TOOLCHAIN_PATH / STM32_TOOLCHAIN_PATH cache or environment variable.
    set(_explicit_root "")
    if(EMBR_ARM_TOOLCHAIN_PATH)
      set(_explicit_root "${EMBR_ARM_TOOLCHAIN_PATH}")
    elseif(STM32_TOOLCHAIN_PATH)
      set(_explicit_root "${STM32_TOOLCHAIN_PATH}")
    elseif(DEFINED ENV{EMBR_ARM_TOOLCHAIN_PATH} AND NOT "$ENV{EMBR_ARM_TOOLCHAIN_PATH}" STREQUAL "")
      set(_explicit_root "$ENV{EMBR_ARM_TOOLCHAIN_PATH}")
    elseif(DEFINED ENV{STM32_TOOLCHAIN_PATH} AND NOT "$ENV{STM32_TOOLCHAIN_PATH}" STREQUAL "")
      set(_explicit_root "$ENV{STM32_TOOLCHAIN_PATH}")
    endif()

    if(_explicit_root)
      file(TO_CMAKE_PATH "${_explicit_root}" _explicit_root)
      if(EXISTS "${_explicit_root}/bin/arm-none-eabi-gcc${_embr_exe}")
        set(_resolved_root "${_explicit_root}")
      else()
        message(WARNING
          "Arm toolchain path '${_explicit_root}' does not contain bin/arm-none-eabi-gcc${_embr_exe}; "
          "falling back to auto-discovery / FetchContent."
        )
      endif()
    endif()

    # 2. Check repo-local .tools/arm-gcc/ and PATH.
    if(NOT _resolved_root)
      if(EXISTS "${CMAKE_SOURCE_DIR}/.tools/arm-gcc/bin/arm-none-eabi-gcc${_embr_exe}")
        set(_resolved_root "${CMAKE_SOURCE_DIR}/.tools/arm-gcc")
      elseif(EXISTS "${CMAKE_CURRENT_LIST_DIR}/../.tools/arm-gcc/bin/arm-none-eabi-gcc${_embr_exe}")
        get_filename_component(_resolved_root "${CMAKE_CURRENT_LIST_DIR}/../.tools/arm-gcc" ABSOLUTE)
      endif()
    endif()

    if(NOT _resolved_root)
      find_program(_embr_path_arm_gcc NAMES arm-none-eabi-gcc)
      if(_embr_path_arm_gcc)
        _embr_find_toolchain_root_from_gcc("${_embr_path_arm_gcc}" _resolved_root)
      endif()
      unset(_embr_path_arm_gcc CACHE)
    endif()

    # 3. Search standard OS installation locations.
    if(NOT _resolved_root)
      set(_search_globs "")
      if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
        list(APPEND _search_globs
          "/Applications/ArmGNUToolchain/*/arm-none-eabi/bin/arm-none-eabi-gcc"
          "/opt/homebrew/bin/arm-none-eabi-gcc"
          "/usr/local/bin/arm-none-eabi-gcc"
        )
      elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Windows")
        list(APPEND _search_globs
          "C:/Program Files (x86)/Arm GNU Toolchain */*/bin/arm-none-eabi-gcc.exe"
          "C:/Program Files/Arm GNU Toolchain */*/bin/arm-none-eabi-gcc.exe"
          "C:/Program Files (x86)/Arm GNU Toolchain */bin/arm-none-eabi-gcc.exe"
          "C:/Program Files/Arm GNU Toolchain */bin/arm-none-eabi-gcc.exe"
          "C:/Program Files (x86)/GNU Arm Embedded Toolchain/*/bin/arm-none-eabi-gcc.exe"
        )
      elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
        list(APPEND _search_globs
          "/opt/arm-gnu-toolchain*/bin/arm-none-eabi-gcc"
        )
      endif()

      foreach(_pattern IN LISTS _search_globs)
        file(GLOB _matches "${_pattern}")
        if(_matches)
          list(SORT _matches ORDER DESCENDING)
          list(GET _matches 0 _first_gcc)
          _embr_find_toolchain_root_from_gcc("${_first_gcc}" _resolved_root)
          if(_resolved_root)
            break()
          endif()
        endif()
      endforeach()
    endif()
  endif()

  # 4. Fallback: fetch the official Arm GNU Toolchain archive via FetchContent.
  if(NOT _resolved_root)
    set(_embr_arm_ver "${EMBR_ARM_TOOLCHAIN_RELEASE}")
    # CMAKE_HOST_SYSTEM_PROCESSOR is not populated until project() on Unix; fall back to `uname -m`.
    set(_host_arch "${CMAKE_HOST_SYSTEM_PROCESSOR}")
    if(NOT _host_arch AND NOT CMAKE_HOST_SYSTEM_NAME STREQUAL "Windows")
      execute_process(
        COMMAND uname -m
        OUTPUT_VARIABLE _host_arch
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
      )
    endif()
    string(TOLOWER "${_host_arch}" _host_arch)

    if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
      if(_host_arch MATCHES "^(aarch64|arm64)$")
        set(_arm_archive "arm-gnu-toolchain-${_embr_arm_ver}-aarch64-arm-none-eabi.tar.xz")
        set(_arm_sha256 "8fd8b4a0a8d44ab2e195ccfbeef42223dfb3ede29d80f14dcf2183c34b8d199a")
      elseif(_host_arch MATCHES "^(x86_64|amd64)$")
        set(_arm_archive "arm-gnu-toolchain-${_embr_arm_ver}-x86_64-arm-none-eabi.tar.xz")
        set(_arm_sha256 "6cd1bbc1d9ae57312bcd169ae283153a9572bd6a8e4eeae2fedfbc33b115fdbb")
      endif()
    elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
      if(_host_arch MATCHES "^(aarch64|arm64)$")
        set(_arm_archive "arm-gnu-toolchain-${_embr_arm_ver}-darwin-arm64-arm-none-eabi.tar.xz")
        set(_arm_sha256 "39c44f8af42695b7b871df42e346c09fee670ea8dfc11f17083e296ea2b0d279")
      elseif(_host_arch MATCHES "^(x86_64|amd64)$")
        set(_arm_archive "arm-gnu-toolchain-${_embr_arm_ver}-darwin-x86_64-arm-none-eabi.tar.xz")
        set(_arm_sha256 "075faa4f3e8eb45e59144858202351a28706f54a6ec17eedd88c9fb9412372cc")
      endif()
    elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Windows")
      set(_arm_archive "arm-gnu-toolchain-${_embr_arm_ver}-mingw-w64-i686-arm-none-eabi.zip")
      set(_arm_sha256 "51d933f00578aa28016c5e3c84f94403274ea7915539f8e56c13e2196437d18f")
    endif()

    if(NOT _arm_archive)
      message(FATAL_ERROR
        "arm-none-eabi-gcc not found locally and no prebuilt Arm GNU Toolchain archive is configured "
        "for host ${CMAKE_HOST_SYSTEM_NAME}/${_host_arch}. "
        "Install arm-none-eabi-gcc and set STM32_TOOLCHAIN_PATH."
      )
    endif()

    set(_arm_url "https://developer.arm.com/-/media/Files/downloads/gnu/${_embr_arm_ver}/binrel/${_arm_archive}")
    message(STATUS "Arm GNU Toolchain not found locally; fetching ${_arm_archive} via CMake FetchContent...")

    if(COMMAND cmake_diagnostic AND CMAKE_VERSION VERSION_GREATER_EQUAL 4.5)
      cmake_diagnostic(PUSH)
      cmake_diagnostic(SET CMD_STRICT IGNORE RECURSE)
      include(FetchContent)
      cmake_diagnostic(POP)
    else()
      include(FetchContent)
    endif()
    set(_embr_fc_ts_args "")
    if(CMAKE_VERSION VERSION_GREATER_EQUAL "3.24")
      set(_embr_fc_ts_args DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    endif()

    FetchContent_Declare(
      arm_gnu_toolchain
      URL "${_arm_url}"
      # Arm's own checksum (the .sha256asc beside each archive).
      URL_HASH SHA256=${_arm_sha256}
      ${_embr_fc_ts_args}
    )
    FetchContent_MakeAvailable(arm_gnu_toolchain)

    if(EXISTS "${arm_gnu_toolchain_SOURCE_DIR}/bin/arm-none-eabi-gcc${_embr_exe}")
      set(_resolved_root "${arm_gnu_toolchain_SOURCE_DIR}")
    else()
      file(GLOB _nested_gcc "${arm_gnu_toolchain_SOURCE_DIR}/*/bin/arm-none-eabi-gcc${_embr_exe}")
      if(_nested_gcc)
        list(GET _nested_gcc 0 _first_nested)
        _embr_find_toolchain_root_from_gcc("${_first_nested}" _resolved_root)
      endif()
    endif()

    if(NOT _resolved_root)
      message(FATAL_ERROR
        "Fetched Arm GNU Toolchain archive to '${arm_gnu_toolchain_SOURCE_DIR}', "
        "but bin/arm-none-eabi-gcc${_embr_exe} was not found."
      )
    endif()
  endif()

  file(TO_CMAKE_PATH "${_resolved_root}" _resolved_root)
  set(EMBR_ARM_TOOLCHAIN_PATH "${_resolved_root}" CACHE PATH "Root directory of the Arm GNU Toolchain" FORCE)
  set(STM32_TOOLCHAIN_PATH "${_resolved_root}" CACHE PATH "Root directory of the Arm GNU Toolchain" FORCE)
  set(ENV{STM32_TOOLCHAIN_PATH} "${_resolved_root}")
  message(STATUS "Using Arm GNU Toolchain: ${STM32_TOOLCHAIN_PATH}")
  embr_check_toolchain_version("${_resolved_root}/bin/arm-none-eabi-gcc${_embr_exe}"
    "${EMBR_ARM_GCC_VERSION}" "arm-none-eabi-gcc" "Arm GNU Toolchain ${EMBR_ARM_TOOLCHAIN_RELEASE}"
    EMBR_FORCE_FETCH_ARM_TOOLCHAIN)
endfunction()
