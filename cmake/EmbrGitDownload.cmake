# Fetching one commit of a Git repository, and only the folders Embr uses.
#
# CMake's GIT_SHALLOW still downloads the tip of every branch, which for
# FreeRTOS and CMSIS is as large as a full clone. This fetches one commit.
#
#   embr_declare_git(<name>
#     GIT_REPOSITORY <url>
#     GIT_TAG        <commit or tag>
#     [SUBMODULES <path>...]    # none unless listed
#     [EXCLUDE <folder>...]     # left out of the checkout and the download
#     [SOURCE_SUBDIR <folder>]  # as in FetchContent_Declare()
#   )
#
# Then FetchContent_MakeAvailable(<name>) as usual. FETCHCONTENT_SOURCE_DIR_<NAME>
# works too, and so does an earlier declaration by the product.

if(CMAKE_SCRIPT_MODE_FILE)
  # The download step: cmake -DREPOSITORY= -DTAG= -DDIR= ... -P this file.
  find_program(_git NAMES git REQUIRED)
  string(REPLACE "|" ";" SUBMODULES "${SUBMODULES}")
  string(REPLACE "|" ";" EXCLUDE "${EXCLUDE}")
  set(_patterns "/*")
  foreach(_folder IN LISTS EXCLUDE)
    list(APPEND _patterns "!/${_folder}/")
  endforeach()

  function(_git_step result)
    execute_process(COMMAND "${_git}" -c advice.detachedHead=false ${ARGN}
      WORKING_DIRECTORY "${DIR}" RESULT_VARIABLE _rc)
    set(${result} ${_rc} PARENT_SCOPE)
  endfunction()

  foreach(_try RANGE 1 3)
    file(REMOVE_RECURSE "${DIR}")
    file(MAKE_DIRECTORY "${DIR}")
    _git_step(_rc init --quiet)
    if(_rc EQUAL 0)
      _git_step(_rc remote add origin "${REPOSITORY}")
    endif()
    if(_rc EQUAL 0 AND EXCLUDE)
      _git_step(_rc sparse-checkout set --no-cone ${_patterns})
    endif()
    if(_rc EQUAL 0)
      _git_step(_rc fetch --quiet --depth 1 --filter=blob:none origin "${TAG}")
    endif()
    if(_rc EQUAL 0)
      _git_step(_rc checkout --quiet FETCH_HEAD)
    endif()
    if(_rc EQUAL 0 AND SUBMODULES)
      _git_step(_rc submodule --quiet update --init --depth 1 -- ${SUBMODULES})
    endif()
    if(_rc EQUAL 0)
      return()
    endif()
    message(STATUS "Fetching ${REPOSITORY} at ${TAG} failed (try ${_try} of 3)")
    execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep 5)
  endforeach()
  message(FATAL_ERROR "Could not fetch ${REPOSITORY} at ${TAG}")
endif()

include_guard(GLOBAL)
include(FetchContent)
set(_EMBR_GIT_DOWNLOAD "${CMAKE_CURRENT_LIST_FILE}")

function(embr_declare_git name)
  cmake_parse_arguments(PARSE_ARGV 1 _arg "" "GIT_REPOSITORY;GIT_TAG;SOURCE_SUBDIR" "SUBMODULES;EXCLUDE")
  if(_arg_UNPARSED_ARGUMENTS OR NOT _arg_GIT_REPOSITORY OR NOT _arg_GIT_TAG)
    message(FATAL_ERROR "embr_declare_git(${name}): needs GIT_REPOSITORY and GIT_TAG; unknown: '${_arg_UNPARSED_ARGUMENTS}'")
  endif()
  set(_more "")
  if(_arg_SOURCE_SUBDIR)
    set(_more SOURCE_SUBDIR "${_arg_SOURCE_SUBDIR}")
  endif()
  list(JOIN _arg_SUBMODULES "|" _submodules)
  list(JOIN _arg_EXCLUDE "|" _exclude)
  FetchContent_Declare(${name}
    DOWNLOAD_COMMAND "${CMAKE_COMMAND}"
      "-DREPOSITORY=${_arg_GIT_REPOSITORY}" "-DTAG=${_arg_GIT_TAG}" "-DDIR=<SOURCE_DIR>"
      "-DSUBMODULES=${_submodules}" "-DEXCLUDE=${_exclude}"
      -P "${_EMBR_GIT_DOWNLOAD}"
    ${_more}
  )
endfunction()
