# Module versions and the requirements between them.
#
# Every module declares itself in a `module.cmake` beside its sources:
#
#   embr_module(drv_st7789
#     VERSION 1.2.0
#     REQUIRES os 1.3 hal 2.0
#   )
#
# - embr_module(): records the module's version and requirements. Call it
#   from module.cmake, included at the top of the module's CMakeLists.txt.
# - embr_check_modules(): after every module is declared, checks each
#   requirement and gives each module's target the generated header
#   <embr/version/<module>.h> (EMBR_<MODULE>_VERSION_MAJOR, _MINOR, _PATCH,
#   _STRING). Embr's top level calls it.
# - embr_require(<module> <minimum>): a consumer's minimum for a module it
#   uses; fails the configure if the fetched Embr's module is older.
#
# A requirement "<dep> <major>.<minor>" holds when <dep> has that major and
# at least that minor; a different major is a breaking change and fails.

include_guard(GLOBAL)

set(_EMBR_VERSION_TEMPLATE "${CMAKE_CURRENT_LIST_DIR}/templates/version.h.in")

function(embr_module name)
  cmake_parse_arguments(PARSE_ARGV 1 _arg "" "VERSION" "REQUIRES")
  if(NOT _arg_VERSION MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
    message(FATAL_ERROR "embr_module(${name}): VERSION must be MAJOR.MINOR.PATCH (got '${_arg_VERSION}')")
  endif()
  get_property(_known GLOBAL PROPERTY EMBR_MODULES)
  if(name IN_LIST _known)
    message(FATAL_ERROR "embr_module(${name}): declared twice")
  endif()
  list(LENGTH _arg_REQUIRES _n)
  math(EXPR _odd "${_n} % 2")
  if(_odd)
    message(FATAL_ERROR "embr_module(${name}): REQUIRES takes <module> <major.minor> pairs")
  endif()
  set_property(GLOBAL APPEND PROPERTY EMBR_MODULES ${name})
  set_property(GLOBAL PROPERTY EMBR_MODULE_${name}_VERSION ${_arg_VERSION})
  set_property(GLOBAL PROPERTY EMBR_MODULE_${name}_REQUIRES "${_arg_REQUIRES}")
endfunction()

# _embr_satisfies(<out> <found> <minimum>)
function(_embr_satisfies out found minimum)
  string(REPLACE "." ";" _f "${found}")
  string(REPLACE "." ";" _m "${minimum}")
  list(GET _f 0 _fmaj)
  list(GET _m 0 _mmaj)
  if(_fmaj EQUAL _mmaj AND found VERSION_GREATER_EQUAL minimum)
    set(${out} TRUE PARENT_SCOPE)
  else()
    set(${out} FALSE PARENT_SCOPE)
  endif()
endfunction()

function(embr_require name minimum)
  get_property(_found GLOBAL PROPERTY EMBR_MODULE_${name}_VERSION)
  if(NOT _found)
    message(FATAL_ERROR "embr_require(${name} ${minimum}): this Embr has no module '${name}' (or its option is off)")
  endif()
  _embr_satisfies(_ok ${_found} ${minimum})
  if(NOT _ok)
    message(FATAL_ERROR "embr_require(${name} ${minimum}): this Embr has ${name} ${_found}")
  endif()
endfunction()

function(embr_check_modules)
  get_property(_modules GLOBAL PROPERTY EMBR_MODULES)
  set(_gen "${CMAKE_BINARY_DIR}/embr_generated/include")
  foreach(name IN LISTS _modules)
    get_property(_version GLOBAL PROPERTY EMBR_MODULE_${name}_VERSION)
    get_property(_requires GLOBAL PROPERTY EMBR_MODULE_${name}_REQUIRES)
    if(EMBR_SKIP_REQUIRES)
      set(_requires "")  # versioning/min_builds.py mixes in older modules
    endif()
    while(_requires)
      list(POP_FRONT _requires _dep _minimum)
      # Embr Boot stays optional: nothing outside it may need it.
      if(_dep MATCHES "^boot_" AND NOT name MATCHES "^boot_")
        message(FATAL_ERROR "Embr module ${name} requires ${_dep}: only boot_* modules may require Embr Boot")
      endif()
      get_property(_found GLOBAL PROPERTY EMBR_MODULE_${_dep}_VERSION)
      if(NOT _found)
        message(FATAL_ERROR "Embr module ${name} ${_version} requires ${_dep} ${_minimum}, which is not in this build")
      endif()
      _embr_satisfies(_ok ${_found} ${_minimum})
      if(NOT _ok)
        message(FATAL_ERROR "Embr module ${name} ${_version} requires ${_dep} ${_minimum}; found ${_dep} ${_found}")
      endif()
    endwhile()

    string(TOUPPER "${name}" EMBR_MODULE_UPPER)
    set(EMBR_MODULE_NAME "${name}")
    string(REPLACE "." ";" _parts "${_version}")
    list(GET _parts 0 EMBR_MODULE_MAJOR)
    list(GET _parts 1 EMBR_MODULE_MINOR)
    list(GET _parts 2 EMBR_MODULE_PATCH)
    set(EMBR_MODULE_VERSION "${_version}")
    configure_file("${_EMBR_VERSION_TEMPLATE}" "${_gen}/embr/version/${name}.h" @ONLY)
    if(TARGET embr_${name})
      get_target_property(_type embr_${name} TYPE)
      if(_type STREQUAL "INTERFACE_LIBRARY")
        target_include_directories(embr_${name} INTERFACE "$<BUILD_INTERFACE:${_gen}>")
      else()
        target_include_directories(embr_${name} PUBLIC "$<BUILD_INTERFACE:${_gen}>")
      endif()
    endif()
  endforeach()
endfunction()
