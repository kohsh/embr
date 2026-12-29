# Auto-discover an installed RISC-V bare-metal GCC toolchain
# (riscv32-unknown-elf-gcc or riscv-none-elf-gcc) or download the xPack
# RISC-V Embedded GCC binary archive via CMake FetchContent.

include_guard(GLOBAL)

option(
  EMBR_FORCE_FETCH_RISCV_TOOLCHAIN
  "Always fetch xPack RISC-V Embedded GCC via CMake FetchContent instead of using a system installation"
  OFF
)

function(_embr_find_riscv_root_from_gcc gcc_exe out_root out_prefix)
  if(NOT gcc_exe OR NOT EXISTS "${gcc_exe}")
    set(${out_root} "" PARENT_SCOPE)
    set(${out_prefix} "" PARENT_SCOPE)
    return()
  endif()
  get_filename_component(_bin_dir "${gcc_exe}" DIRECTORY)
  get_filename_component(_root_dir "${_bin_dir}" DIRECTORY)
  get_filename_component(_fname "${gcc_exe}" NAME)
  string(REGEX REPLACE "-gcc(\\.exe)?$" "" _prefix "${_fname}")
  file(TO_CMAKE_PATH "${_root_dir}" _root_dir)
  set(${out_root} "${_root_dir}" PARENT_SCOPE)
  set(${out_prefix} "${_prefix}" PARENT_SCOPE)
endfunction()

include("${CMAKE_CURRENT_LIST_DIR}/EmbrToolchainCheck.cmake")

# The xPack RISC-V Embedded GCC release that Embr builds with, and its GCC version.
set(EMBR_RISCV_TOOLCHAIN_RELEASE "14.2.0-3" CACHE INTERNAL "The xPack RISC-V Embedded GCC release Embr expects")
set(EMBR_RISCV_GCC_VERSION "14.2.0" CACHE INTERNAL "Its GCC version")

function(embr_resolve_riscv_toolchain)
  set(_embr_exe "")
  if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Windows")
    set(_embr_exe ".exe")
  endif()

  set(_resolved_root "")
  set(_resolved_prefix "")
  set(_candidate_names "riscv32-unknown-elf-gcc${_embr_exe}" "riscv-none-elf-gcc${_embr_exe}")

  if(NOT EMBR_FORCE_FETCH_RISCV_TOOLCHAIN)
    # 1. Respect explicit EMBR_RISCV_TOOLCHAIN_PATH cache or environment variable.
    set(_explicit_root "")
    if(EMBR_RISCV_TOOLCHAIN_PATH)
      set(_explicit_root "${EMBR_RISCV_TOOLCHAIN_PATH}")
    elseif(DEFINED ENV{EMBR_RISCV_TOOLCHAIN_PATH} AND NOT "$ENV{EMBR_RISCV_TOOLCHAIN_PATH}" STREQUAL "")
      set(_explicit_root "$ENV{EMBR_RISCV_TOOLCHAIN_PATH}")
    endif()

    if(_explicit_root)
      file(TO_CMAKE_PATH "${_explicit_root}" _explicit_root)
      foreach(_name IN LISTS _candidate_names)
        if(EXISTS "${_explicit_root}/bin/${_name}")
          _embr_find_riscv_root_from_gcc("${_explicit_root}/bin/${_name}" _resolved_root _resolved_prefix)
          break()
        endif()
      endforeach()
      if(NOT _resolved_root)
        message(WARNING
          "EMBR_RISCV_TOOLCHAIN_PATH='${_explicit_root}' does not contain a RISC-V GCC binary; "
          "falling back to auto-discovery / FetchContent."
        )
      endif()
    endif()

    # 2. Check repo-local .tools/riscv-gcc/.
    if(NOT _resolved_root)
      set(_local_roots
        "${CMAKE_SOURCE_DIR}/.tools/riscv-gcc"
        "${CMAKE_CURRENT_LIST_DIR}/../.tools/riscv-gcc"
      )
      foreach(_lroot IN LISTS _local_roots)
        foreach(_name IN LISTS _candidate_names)
          if(EXISTS "${_lroot}/bin/${_name}")
            _embr_find_riscv_root_from_gcc("${_lroot}/bin/${_name}" _resolved_root _resolved_prefix)
            break()
          endif()
        endforeach()
        if(_resolved_root)
          break()
        endif()
      endforeach()
    endif()

    # 3. Check PATH.
    if(NOT _resolved_root)
      find_program(_embr_path_riscv_gcc NAMES riscv32-unknown-elf-gcc riscv-none-elf-gcc)
      if(_embr_path_riscv_gcc)
        _embr_find_riscv_root_from_gcc("${_embr_path_riscv_gcc}" _resolved_root _resolved_prefix)
      endif()
      unset(_embr_path_riscv_gcc CACHE)
    endif()

    # 4. Search standard OS installation locations.
    if(NOT _resolved_root)
      set(_search_globs "")
      if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
        list(APPEND _search_globs
          "/opt/homebrew/bin/riscv*-elf-gcc"
          "/usr/local/bin/riscv*-elf-gcc"
          "/Applications/xpack-riscv-none-elf-gcc*/bin/riscv-none-elf-gcc"
        )
      elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
        list(APPEND _search_globs
          "/opt/xpack-riscv-none-elf-gcc*/bin/riscv-none-elf-gcc"
          "/opt/riscv*/bin/riscv*-elf-gcc"
        )
      elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Windows")
        list(APPEND _search_globs
          "C:/xpack-riscv-none-elf-gcc*/bin/riscv-none-elf-gcc.exe"
          "C:/Program Files/xpack-riscv-none-elf-gcc*/bin/riscv-none-elf-gcc.exe"
        )
      endif()

      foreach(_pattern IN LISTS _search_globs)
        file(GLOB _matches "${_pattern}")
        if(_matches)
          list(SORT _matches ORDER DESCENDING)
          list(GET _matches 0 _first_gcc)
          _embr_find_riscv_root_from_gcc("${_first_gcc}" _resolved_root _resolved_prefix)
          if(_resolved_root)
            break()
          endif()
        endif()
      endforeach()
    endif()
  endif()

  # 5. Fallback: fetch xPack RISC-V Embedded GCC via FetchContent.
  if(NOT _resolved_root)
    set(_xpack_ver "${EMBR_RISCV_TOOLCHAIN_RELEASE}")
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

    set(_xpack_archive "")
    if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
      if(_host_arch MATCHES "^(aarch64|arm64)$")
        set(_xpack_archive "xpack-riscv-none-elf-gcc-${_xpack_ver}-linux-arm64.tar.gz")
        set(_xpack_sha256 "0c0551986e30174af55f245e1c3a86c45233fc793bf36586567f266ada6fdd98")
      elseif(_host_arch MATCHES "^(x86_64|amd64)$")
        set(_xpack_archive "xpack-riscv-none-elf-gcc-${_xpack_ver}-linux-x64.tar.gz")
        set(_xpack_sha256 "f574415b63f12b09bdd3475223ab492a465d23810646c90c13a4c3b676c83503")
      endif()
    elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
      if(_host_arch MATCHES "^(aarch64|arm64)$")
        set(_xpack_archive "xpack-riscv-none-elf-gcc-${_xpack_ver}-darwin-arm64.tar.gz")
        set(_xpack_sha256 "e76e86b8c500f8e92b3b4ff7b0444cfbf3b218515f322929e0744ec3b9ed80a8")
      elseif(_host_arch MATCHES "^(x86_64|amd64)$")
        set(_xpack_archive "xpack-riscv-none-elf-gcc-${_xpack_ver}-darwin-x64.tar.gz")
        set(_xpack_sha256 "8a6e699f12876152d6386e777675d94529ccc21a57224a69d973f676949a1687")
      endif()
    elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Windows")
      set(_xpack_archive "xpack-riscv-none-elf-gcc-${_xpack_ver}-win32-x64.zip")
      set(_xpack_sha256 "9bb15efdeca256532c4a83ce6462c7dc1f9cfebe1f1f43d581b2ad7d077209b6")
    endif()

    if(NOT _xpack_archive)
      message(FATAL_ERROR
        "RISC-V GCC not found locally and no xPack archive is configured for host "
        "${CMAKE_HOST_SYSTEM_NAME}/${_host_arch}. Install riscv32-unknown-elf-gcc "
        "or riscv-none-elf-gcc and set EMBR_RISCV_TOOLCHAIN_PATH."
      )
    endif()

    set(_xpack_url "https://github.com/xpack-dev-tools/riscv-none-elf-gcc-xpack/releases/download/v${_xpack_ver}/${_xpack_archive}")
    message(STATUS "RISC-V GCC not found locally; fetching ${_xpack_archive} via CMake FetchContent...")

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
      xpack_riscv_gcc
      URL "${_xpack_url}"
      # xPack's own checksum (the .sha beside each archive).
      URL_HASH SHA256=${_xpack_sha256}
      ${_embr_fc_ts_args}
    )
    FetchContent_MakeAvailable(xpack_riscv_gcc)

    foreach(_name IN LISTS _candidate_names)
      if(EXISTS "${xpack_riscv_gcc_SOURCE_DIR}/bin/${_name}")
        _embr_find_riscv_root_from_gcc("${xpack_riscv_gcc_SOURCE_DIR}/bin/${_name}" _resolved_root _resolved_prefix)
        break()
      endif()
      file(GLOB _nested_gcc "${xpack_riscv_gcc_SOURCE_DIR}/*/bin/${_name}")
      if(_nested_gcc)
        list(GET _nested_gcc 0 _first_nested)
        _embr_find_riscv_root_from_gcc("${_first_nested}" _resolved_root _resolved_prefix)
        if(_resolved_root)
          break()
        endif()
      endif()
    endforeach()

    if(NOT _resolved_root)
      message(FATAL_ERROR
        "Fetched xPack RISC-V GCC archive to '${xpack_riscv_gcc_SOURCE_DIR}', "
        "but no RISC-V GCC binary was found under bin/."
      )
    endif()
  endif()

  file(TO_CMAKE_PATH "${_resolved_root}" _resolved_root)
  set(EMBR_RISCV_TOOLCHAIN_PATH "${_resolved_root}" CACHE PATH "Root directory of the RISC-V GCC toolchain" FORCE)
  set(EMBR_RISCV_TOOLCHAIN_PREFIX "${_resolved_prefix}" CACHE STRING "RISC-V GCC target triplet prefix" FORCE)
  set(ENV{EMBR_RISCV_TOOLCHAIN_PATH} "${_resolved_root}")
  message(STATUS "Using RISC-V GCC Toolchain (${EMBR_RISCV_TOOLCHAIN_PREFIX}): ${EMBR_RISCV_TOOLCHAIN_PATH}")
  embr_check_toolchain_version("${_resolved_root}/bin/${_resolved_prefix}-gcc${_embr_exe}"
    "${EMBR_RISCV_GCC_VERSION}" "${_resolved_prefix}-gcc" "xPack RISC-V Embedded GCC ${EMBR_RISCV_TOOLCHAIN_RELEASE}"
    EMBR_FORCE_FETCH_RISCV_TOOLCHAIN)
endfunction()
