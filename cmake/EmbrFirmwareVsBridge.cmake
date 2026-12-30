# Bridge for Visual Studio generators when building STM32 firmware (EMBR_TARGET=firmware).
#
# MSBuild / Visual Studio project generators cannot directly invoke arm-none-eabi-gcc
# as a native compiler toolset. Rather than aborting when a developer runs
# `cmake --preset firmware-debug` on Windows (which defaults to the Visual Studio
# generator), this bridge generates a lightweight Visual Studio solution whose `firmware`
# target delegates cross-compilation to an inner Ninja build in `${CMAKE_BINARY_DIR}/ninja`,
# reusing Visual Studio's bundled Ninja (or auto-fetching ninja-win.zip via FetchContent)
# and staging the files it names in this build tree.

function(_embr_find_or_fetch_ninja out_var)
  # 1. Check PATH.
  find_program(_embr_ninja_exe NAMES ninja ninja.exe)
  if(_embr_ninja_exe)
    file(TO_CMAKE_PATH "${_embr_ninja_exe}" _embr_ninja_exe)
    set(${out_var} "${_embr_ninja_exe}" PARENT_SCOPE)
    unset(_embr_ninja_exe CACHE)
    return()
  endif()
  unset(_embr_ninja_exe CACHE)

  # 2. Check Visual Studio's bundled Ninja installation.
  set(_vs_ninja_candidates "")
  if(DEFINED ENV{VSINSTALLDIR} AND NOT "$ENV{VSINSTALLDIR}" STREQUAL "")
    list(APPEND _vs_ninja_candidates
      "$ENV{VSINSTALLDIR}/Common7/IDE/CommonExtensions/Microsoft/CMake/Ninja/ninja.exe"
    )
  endif()
  if(CMAKE_MAKE_PROGRAM)
    # Typical path: <VS_ROOT>/MSBuild/Current/Bin[/amd64]/MSBuild.exe
    get_filename_component(_p "${CMAKE_MAKE_PROGRAM}" DIRECTORY)
    foreach(_step RANGE 1 5)
      list(APPEND _vs_ninja_candidates
        "${_p}/Common7/IDE/CommonExtensions/Microsoft/CMake/Ninja/ninja.exe"
      )
      get_filename_component(_p "${_p}" DIRECTORY)
    endforeach()
  endif()

  foreach(_cand IN LISTS _vs_ninja_candidates)
    if(EXISTS "${_cand}")
      file(TO_CMAKE_PATH "${_cand}" _cand)
      set(${out_var} "${_cand}" PARENT_SCOPE)
      return()
    endif()
  endforeach()

  foreach(_pattern
    "C:/Program Files/Microsoft Visual Studio/*/*/Common7/IDE/CommonExtensions/Microsoft/CMake/Ninja/ninja.exe"
    "C:/Program Files (x86)/Microsoft Visual Studio/*/*/Common7/IDE/CommonExtensions/Microsoft/CMake/Ninja/ninja.exe"
  )
    file(GLOB _matches "${_pattern}")
    if(_matches)
      list(SORT _matches ORDER DESCENDING)
      list(GET _matches 0 _found_vs_ninja)
      file(TO_CMAKE_PATH "${_found_vs_ninja}" _found_vs_ninja)
      set(${out_var} "${_found_vs_ninja}" PARENT_SCOPE)
      return()
    endif()
  endforeach()

  # 3. Fallback: fetch official prebuilt Ninja binary via CMake FetchContent.
  set(_embr_ninja_ver "1.12.1")
  message(STATUS "Ninja not found locally; fetching Ninja ${_embr_ninja_ver} via CMake FetchContent...")

  include(FetchContent)
  set(_embr_fc_ts_args "")
  if(CMAKE_VERSION VERSION_GREATER_EQUAL "3.24")
    set(_embr_fc_ts_args DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  endif()

  FetchContent_Declare(
    ninja_prebuilt
    URL "https://github.com/ninja-build/ninja/releases/download/v${_embr_ninja_ver}/ninja-win.zip"
    # Ninja publishes no checksum: this is the download's, the same as in winget's manifest.
    URL_HASH SHA256=f550fec705b6d6ff58f2db3c374c2277a37691678d6aba463adcbb129108467a
    ${_embr_fc_ts_args}
  )
  FetchContent_MakeAvailable(ninja_prebuilt)

  find_program(_embr_fetched_ninja
    NAMES ninja ninja.exe
    PATHS "${ninja_prebuilt_SOURCE_DIR}"
    NO_DEFAULT_PATH
    REQUIRED
  )
  file(TO_CMAKE_PATH "${_embr_fetched_ninja}" _embr_fetched_ninja)
  set(${out_var} "${_embr_fetched_ninja}" PARENT_SCOPE)
  unset(_embr_fetched_ninja CACHE)
endfunction()

# embr_configure_firmware_vs_bridge(<project> [STAGE <path>...] [SOURCES <glob>...]
#                                   [FORWARD <prefix>...])
#   Call instead of project() when a firmware build is configured with a
#   Visual Studio generator. Declares <project> with no languages, configures
#   an inner Ninja build of the same source tree (EMBR_TARGET=firmware) and
#   adds an ALL target `firmware` that builds it and copies each STAGE path
#   (relative to the build tree, e.g. src/client/client.elf) to the same place
#   in this one. SOURCES globs show sources in Solution Explorer. Cache
#   variables starting with EMBR_, FETCHCONTENT_SOURCE_DIR_ or a FORWARD
#   prefix, and IDF_TARGET, are passed on to the inner build.
macro(embr_configure_firmware_vs_bridge _embr_project)
  cmake_parse_arguments(_embr_vsb "" "" "STAGE;SOURCES;FORWARD" ${ARGN})
  set(_embr_fw_cfg "${CMAKE_BUILD_TYPE}")
  if(NOT _embr_fw_cfg)
    set(_embr_fw_cfg "Debug")
  endif()
  set(CMAKE_CONFIGURATION_TYPES "${_embr_fw_cfg}" CACHE STRING "Firmware bridge build configuration" FORCE)

  project(${_embr_project} LANGUAGES NONE)

  _embr_find_or_fetch_ninja(_embr_ninja_exe)
  message(STATUS "Visual Studio firmware bridge active (Ninja: ${_embr_ninja_exe}, config: ${_embr_fw_cfg}).")

  set(_embr_inner_dir "${CMAKE_BINARY_DIR}/ninja")
  set(_embr_inner_args
    -S "${CMAKE_SOURCE_DIR}"
    -B "${_embr_inner_dir}"
    -G Ninja
    "-DCMAKE_MAKE_PROGRAM=${_embr_ninja_exe}"
    "-DCMAKE_BUILD_TYPE=${_embr_fw_cfg}"
    "-DFETCHCONTENT_BASE_DIR=${CMAKE_BINARY_DIR}/_deps"
    # Fetched sources sit in the build tree, so their objects' paths name it twice. A cross
    # build's platform (Generic) leaves the limit at 1000, past Windows' 260 for a path;
    # past this one CMake shortens an object's path with a hash.
    "-DCMAKE_OBJECT_PATH_MAX=240"
  )
  if(DEFINED STM32_TOOLCHAIN_PATH AND NOT "${STM32_TOOLCHAIN_PATH}" STREQUAL "")
    list(APPEND _embr_inner_args "-DSTM32_TOOLCHAIN_PATH=${STM32_TOOLCHAIN_PATH}")
  endif()
  # IDF_TARGET too: without it an ESP-IDF build takes its default chip, the ESP32-P4.
  set(_embr_forward_regex "^(EMBR_|FETCHCONTENT_SOURCE_DIR_|IDF_TARGET$")
  foreach(_embr_prefix IN LISTS _embr_vsb_FORWARD)
    string(APPEND _embr_forward_regex "|${_embr_prefix}")
  endforeach()
  string(APPEND _embr_forward_regex ")")
  get_cmake_property(_embr_cache_vars CACHE_VARIABLES)
  foreach(_embr_var IN LISTS _embr_cache_vars)
    if(_embr_var MATCHES "${_embr_forward_regex}")
      # A list stays one argument: unescaped, each `;` would start another.
      string(REPLACE ";" "\\;" _embr_value "${${_embr_var}}")
      list(APPEND _embr_inner_args "-D${_embr_var}=${_embr_value}")
    endif()
  endforeach()

  message(STATUS "Configuring inner Ninja firmware build in ${_embr_inner_dir}...")
  execute_process(
    COMMAND "${CMAKE_COMMAND}" ${_embr_inner_args}
    RESULT_VARIABLE _embr_inner_rc
  )
  if(NOT _embr_inner_rc EQUAL 0)
    message(FATAL_ERROR "Inner Ninja firmware configure failed with exit code ${_embr_inner_rc}.")
  endif()

  set(_embr_fw_sources "")
  if(_embr_vsb_SOURCES)
    file(GLOB_RECURSE _embr_fw_sources ${_embr_vsb_SOURCES})
  endif()
  set(_embr_stage_commands "")
  foreach(_embr_path IN LISTS _embr_vsb_STAGE)
    get_filename_component(_embr_stage_dir "${CMAKE_BINARY_DIR}/${_embr_path}" DIRECTORY)
    list(APPEND _embr_stage_commands
      COMMAND "${CMAKE_COMMAND}" -E make_directory "${_embr_stage_dir}"
      COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${_embr_inner_dir}/${_embr_path}" "${CMAKE_BINARY_DIR}/${_embr_path}")
  endforeach()

  add_custom_target(firmware ALL
    COMMAND "${CMAKE_COMMAND}" --build "${_embr_inner_dir}"
    ${_embr_stage_commands}
    SOURCES ${_embr_fw_sources}
    COMMENT "Cross-compiling the firmware via Ninja + arm-none-eabi-gcc"
    VERBATIM
  )
endmacro()
