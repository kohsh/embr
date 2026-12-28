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
# - embr_select_modules(<source dir>): with EMBR_MODULES set, reads every
#   declaration and works out what those modules need. Embr's top level calls
#   it before it enters any module.
# - embr_add_module(<module> <directory>): add_subdirectory() for a module
#   that is selected.
# - embr_module_uses(<module> <peripheral>...): in module.cmake: the HAL
#   peripherals the module calls (gpio, spi, ...). A list of modules compiles
#   those only.
# - embr_hal_has(<out> <peripheral>): whether this build has that one.
# - embr_module_selected(<out> <regex>...): whether a selected module matches.
#
# A requirement "<dep> <major>.<minor>" holds when <dep> has that major and
# at least that minor; a different major is a breaking change and fails.

include_guard(GLOBAL)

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
  get_property(_reading GLOBAL PROPERTY EMBR_READING_DECLARATIONS)
  if(_reading)
    set(_needs "${_arg_REQUIRES}")
    list(FILTER _needs EXCLUDE REGEX "^[0-9]")
    set_property(GLOBAL APPEND PROPERTY EMBR_DECLARED ${name})
    set_property(GLOBAL PROPERTY EMBR_DECLARED_${name}_NEEDS "${_needs}")
    return()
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

# The HAL's peripherals. `hal_<name>` in EMBR_MODULES selects one; GPIO, the
# clocks and the tick are always there.
# In the cache, as this file may first be included inside a function.
set(EMBR_HAL_PERIPHERALS
  adc
  can
  dac
  flash
  gpio
  i2c
  power
  retained
  pwm
  quad_timer
  rng
  sleep
  spi
  timer
  uart
  usb_pcd
  watchdog
  CACHE INTERNAL ""
)

function(embr_module_uses name)
  get_property(_reading GLOBAL PROPERTY EMBR_READING_DECLARATIONS)
  if(_reading)
    foreach(_peripheral IN LISTS ARGN)
      if(NOT _peripheral IN_LIST EMBR_HAL_PERIPHERALS)
        message(FATAL_ERROR "embr_module_uses(${name}): the HAL has no '${_peripheral}'")
      endif()
    endforeach()
    set_property(GLOBAL PROPERTY EMBR_DECLARED_${name}_USES "${ARGN}")
  endif()
endfunction()

function(embr_hal_has out peripheral)
  get_property(_all GLOBAL PROPERTY EMBR_ALL_PERIPHERALS)
  get_property(_used GLOBAL PROPERTY EMBR_USED_PERIPHERALS)
  if(_all OR peripheral STREQUAL "gpio" OR peripheral IN_LIST _used)
    set(${out} TRUE PARENT_SCOPE)
  else()
    set(${out} FALSE PARENT_SCOPE)
  endif()
endfunction()

# For a backend: adds SOURCES to _embr_hal_sources and LIBRARIES to
# _embr_hal_libraries if this build has <peripheral>.
function(embr_hal_peripheral peripheral)
  cmake_parse_arguments(PARSE_ARGV 1 _arg "" "" "SOURCES;LIBRARIES")
  embr_hal_has(_has ${peripheral})
  if(_has)
    set(_embr_hal_sources ${_embr_hal_sources} ${_arg_SOURCES} PARENT_SCOPE)
    set(_embr_hal_libraries ${_embr_hal_libraries} ${_arg_LIBRARIES} PARENT_SCOPE)
  endif()
endfunction()

# For a backend: every peripherals/<name>.cmake beside its CMakeLists.txt, each of
# which calls embr_hal_peripheral(). A chip without a peripheral has no file:
# embr::hal_backend gets EMBR_HAL_HAS_<NAME>=0 (1 when present), naming hal_<x>
# in EMBR_MODULES on such a chip fails the configure, and a shared fallback
# source in src/hal/unsupported/<name>.c supplies EMBR_HAL_UNSUPPORTED stubs.
macro(embr_hal_include_peripherals)
  get_property(_embr_used_peripherals GLOBAL PROPERTY EMBR_USED_PERIPHERALS)
  foreach(_embr_peripheral IN LISTS EMBR_HAL_PERIPHERALS)
    set(_embr_periph_cmake "${CMAKE_CURRENT_LIST_DIR}/peripherals/${_embr_peripheral}.cmake")
    if(_embr_peripheral STREQUAL "gpio" OR EXISTS "${_embr_periph_cmake}")
      set(_embr_has_periph 1)
      if(EXISTS "${_embr_periph_cmake}")
        include("${_embr_periph_cmake}")
      endif()
    else()
      set(_embr_has_periph 0)
      if(_embr_peripheral IN_LIST _embr_used_peripherals)
        message(FATAL_ERROR
          "EMBR_MODULES selects HAL peripheral 'hal_${_embr_peripheral}', "
          "which backend '${EMBR_HAL_BACKEND}' does not have")
      endif()
      set(_embr_fallback "${CMAKE_CURRENT_LIST_DIR}/../unsupported/${_embr_peripheral}.c")
      if(EXISTS "${_embr_fallback}")
        embr_hal_peripheral(${_embr_peripheral} SOURCES "${_embr_fallback}")
      endif()
    endif()
    string(TOUPPER "${_embr_peripheral}" _embr_periph_upper)
    if(TARGET embr_hal_backend)
      target_compile_definitions(embr_hal_backend INTERFACE
        EMBR_HAL_HAS_${_embr_periph_upper}=${_embr_has_periph})
    endif()
  endforeach()
  unset(_embr_used_peripherals)
  unset(_embr_periph_cmake)
  unset(_embr_has_periph)
  unset(_embr_fallback)
  unset(_embr_periph_upper)
endmacro()

function(embr_select_modules source_dir)
  # ESP-IDF needs the answer before Embr's own directory is entered.
  get_property(_done GLOBAL PROPERTY EMBR_SELECTION_DONE)
  if(_done)
    return()
  endif()
  set_property(GLOBAL PROPERTY EMBR_SELECTION_DONE TRUE)
  set_property(GLOBAL PROPERTY EMBR_ALL_PERIPHERALS TRUE)
  set_property(GLOBAL PROPERTY EMBR_SELECTED "")
  if(NOT EMBR_MODULES)
    return()
  endif()
  file(GLOB_RECURSE _files CONFIGURE_DEPENDS "${source_dir}/module.cmake")
  set_property(GLOBAL PROPERTY EMBR_DECLARED "")
  set_property(GLOBAL PROPERTY EMBR_READING_DECLARATIONS TRUE)
  foreach(_file IN LISTS _files)
    include("${_file}")
  endforeach()
  set_property(GLOBAL PROPERTY EMBR_READING_DECLARATIONS FALSE)
  get_property(_declared GLOBAL PROPERTY EMBR_DECLARED)

  # Naming the whole HAL means all of it.
  if(NOT "hal" IN_LIST EMBR_MODULES)
    set_property(GLOBAL PROPERTY EMBR_ALL_PERIPHERALS FALSE)
  endif()
  set(_used "")
  set(_todo "")
  foreach(_name IN LISTS EMBR_MODULES)
    if(_name MATCHES "^hal_(.+)$" AND CMAKE_MATCH_1 IN_LIST EMBR_HAL_PERIPHERALS)
      list(APPEND _used ${CMAKE_MATCH_1})
      list(APPEND _todo hal)
    else()
      list(APPEND _todo ${_name})
    endif()
  endforeach()
  set(_selected "")
  while(_todo)
    list(POP_FRONT _todo _name)
    if(_name IN_LIST _selected)
      continue()
    endif()
    if(NOT _name IN_LIST _declared)
      list(SORT _declared)
      list(JOIN _declared " " _known)
      message(FATAL_ERROR "EMBR_MODULES: Embr has no module '${_name}'. It has: ${_known}")
    endif()
    list(APPEND _selected ${_name})
    get_property(_needs GLOBAL PROPERTY EMBR_DECLARED_${_name}_NEEDS)
    list(APPEND _todo ${_needs})
    get_property(_uses GLOBAL PROPERTY EMBR_DECLARED_${_name}_USES)
    list(APPEND _used ${_uses})
    # The interfaces come with the backend this build is for.
    if(_name STREQUAL "hal")
      list(APPEND _todo hal_${EMBR_HAL_BACKEND})
      if(EMBR_HAL_THREAD_SAFE)
        list(APPEND _todo os_hal)
      endif()
    elseif(_name STREQUAL "os" AND NOT EMBR_OS_BACKEND STREQUAL "none")
      list(APPEND _todo os_${EMBR_OS_BACKEND})
    endif()
  endwhile()
  list(SORT _selected)
  set_property(GLOBAL PROPERTY EMBR_SELECTED "${_selected}")
  list(REMOVE_DUPLICATES _used)
  set_property(GLOBAL PROPERTY EMBR_USED_PERIPHERALS "${_used}")
  list(JOIN _selected " " _names)
  message(STATUS "Embr modules: ${_names}")
  if("hal" IN_LIST _selected AND NOT "hal" IN_LIST EMBR_MODULES)
    list(JOIN _used " " _names)
    message(STATUS "Embr's HAL: gpio and ${_names}")
  endif()
endfunction()

function(embr_module_selected out)
  get_property(_selected GLOBAL PROPERTY EMBR_SELECTED)
  set(${out} FALSE PARENT_SCOPE)
  if(NOT _selected)
    set(${out} TRUE PARENT_SCOPE)  # No list: everything
    return()
  endif()
  foreach(_regex IN LISTS ARGN)
    foreach(_name IN LISTS _selected)
      if(_name MATCHES "^(${_regex})$")
        set(${out} TRUE PARENT_SCOPE)
        return()
      endif()
    endforeach()
  endforeach()
endfunction()

function(embr_add_module name directory)
  embr_module_selected(_wanted ${name})
  if(_wanted)
    add_subdirectory(${directory})
  endif()
endfunction()

function(embr_check_modules)
  get_property(_selected GLOBAL PROPERTY EMBR_SELECTED)
  get_property(_present GLOBAL PROPERTY EMBR_MODULES)
  foreach(_name IN LISTS _selected)
    if(NOT _name IN_LIST _present)
      message(FATAL_ERROR "EMBR_MODULES needs ${_name}, which isn't available with "
        "EMBR_TARGET=${EMBR_TARGET}, EMBR_HAL_BACKEND=${EMBR_HAL_BACKEND} and EMBR_OS_BACKEND=${EMBR_OS_BACKEND}")
    endif()
  endforeach()
  get_property(_modules GLOBAL PROPERTY EMBR_MODULES)
  set(_gen "${CMAKE_BINARY_DIR}/embr_generated/include")
  set(_list "")  # For python/embr/module_builds.py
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
    configure_file("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/templates/version.h.in" "${_gen}/embr/version/${name}.h" @ONLY)
    if(TARGET embr_${name})
      get_target_property(_type embr_${name} TYPE)
      string(APPEND _list "${name} ${_type}\n")
      if(_type STREQUAL "INTERFACE_LIBRARY")
        target_include_directories(embr_${name} INTERFACE "$<BUILD_INTERFACE:${_gen}>")
      else()
        target_include_directories(embr_${name} PUBLIC "$<BUILD_INTERFACE:${_gen}>")
      endif()
    endif()
  endforeach()
  file(WRITE "${CMAKE_BINARY_DIR}/embr_modules.txt" "${_list}")
endfunction()
