# ESP-IDF integration for EMBR_HAL_BACKEND=espidf (ESP32-P4 and ESP32-S3).
#
# Discovers an ESP-IDF installation from IDF_PATH, $ENV{IDF_PATH}, or the
# repository-local .espidf/esp-idf checkout, selects IDF_TARGET (esp32p4 or
# esp32s3), and isolates ESP-IDF's CMake scripts from Embr's strict warning
# flags.

include_guard(GLOBAL)

function(embr_resolve_espidf_path out_var)
  set(_resolved "")
  if(IDF_PATH AND EXISTS "${IDF_PATH}/tools/cmake/idf.cmake")
    set(_resolved "${IDF_PATH}")
  elseif(DEFINED ENV{IDF_PATH} AND NOT "$ENV{IDF_PATH}" STREQUAL ""
         AND EXISTS "$ENV{IDF_PATH}/tools/cmake/idf.cmake")
    set(_resolved "$ENV{IDF_PATH}")
  else()
    foreach(_cand IN ITEMS
      "${CMAKE_SOURCE_DIR}/.espidf/esp-idf"
      "${CMAKE_CURRENT_LIST_DIR}/../.espidf/esp-idf"
    )
      if(EXISTS "${_cand}/tools/cmake/idf.cmake")
        get_filename_component(_resolved "${_cand}" ABSOLUTE)
        break()
      endif()
    endforeach()
  endif()
  if(_resolved)
    file(TO_CMAKE_PATH "${_resolved}" _resolved)
  endif()
  set(${out_var} "${_resolved}" PARENT_SCOPE)
endfunction()

macro(embr_configure_espidf_toolchain)
  if(NOT IDF_TARGET)
    if(DEFINED ENV{IDF_TARGET} AND NOT "$ENV{IDF_TARGET}" STREQUAL "")
      set(IDF_TARGET "$ENV{IDF_TARGET}" CACHE STRING "ESP-IDF target chip" FORCE)
    elseif(EMBR_ESP_TARGET)
      set(IDF_TARGET "${EMBR_ESP_TARGET}" CACHE STRING "ESP-IDF target chip" FORCE)
    else()
      set(IDF_TARGET "esp32p4" CACHE STRING "ESP-IDF target chip" FORCE)
    endif()
  endif()

  if(NOT IDF_TARGET MATCHES "^(esp32p4|esp32s3)$")
    message(FATAL_ERROR "IDF_TARGET for EMBR_HAL_BACKEND=espidf must be 'esp32p4' or 'esp32s3' (got '${IDF_TARGET}').")
  endif()
  set(EMBR_ESP_TARGET "${IDF_TARGET}" CACHE STRING "ESP-IDF target chip" FORCE)

  embr_resolve_espidf_path(_embr_idf_path)
  if(NOT _embr_idf_path)
    message(FATAL_ERROR
      "ESP-IDF not found. Set IDF_PATH or install ESP-IDF into .espidf/esp-idf "
      "(e.g. via `embr.workbench` prerequisite installer)."
    )
  endif()

  set(IDF_PATH "${_embr_idf_path}" CACHE PATH "Path to ESP-IDF" FORCE)
  set(ENV{IDF_PATH} "${_embr_idf_path}")
  set(ENV{IDF_TARGET} "${IDF_TARGET}")

  if(NOT DEFINED ENV{IDF_TOOLS_PATH} OR "$ENV{IDF_TOOLS_PATH}" STREQUAL "")
    get_filename_component(_embr_idf_parent "${_embr_idf_path}" DIRECTORY)
    if(IS_DIRECTORY "${_embr_idf_parent}/tools")
      set(ENV{IDF_TOOLS_PATH} "${_embr_idf_parent}/tools")
    endif()
    unset(_embr_idf_parent)
  endif()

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

  set(_embr_idf_toolchain "${IDF_PATH}/tools/cmake/toolchain-${IDF_TARGET}.cmake")
  if(EXISTS "${_embr_idf_toolchain}")
    set(CMAKE_TOOLCHAIN_FILE "${_embr_idf_toolchain}")
  endif()
  include("${IDF_PATH}/tools/cmake/project.cmake" OPTIONAL)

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
  unset(_embr_idf_toolchain)
  unset(_embr_idf_path)

  set(_embr_languages_fw C CXX ASM)
endmacro()

macro(embr_espidf_configure_warnings)
  # ESP-IDF components remain exempt from Embr's strict compiler flags;
  # first-party targets apply EmbrWarnings helpers explicitly per target.
endmacro()
