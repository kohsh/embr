# A bare board's own files, for src/board/: an interface library's sources.
#
# embr_board_sources(<target> <source>...)
#   Adds the sources to <target>, an INTERFACE library, so that each executable that
#   links the board compiles them as its own objects. Not an OBJECT library: CMake's
#   generators put another target's objects at different places on the link line (Ninja
#   before the executable's own, Makefiles after them), and a line's order can reach the
#   image (the order of one caller's Arm veneers;
#   docs/agent_archive/2026-12-28_reproducible_firmware_plan.md). Only an executable takes
#   them, so a library that links the board on the way compiles nothing twice.
#
#   An executable compiles them with its own options, not with Embr's strict warnings:
#   those are set per directory, on the source files. In Embr's own build,
#   <target>_strict compiles them again with the warnings, so that they are still checked
#   there; its objects are linked nowhere.
get_filename_component(_EMBR_BOARD_LIBRARY_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)

function(embr_board_sources target)
  set(files "")
  foreach(source IN LISTS ARGN)
    get_filename_component(file "${source}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
    list(APPEND files "${file}")
  endforeach()
  target_sources(${target} INTERFACE "$<$<STREQUAL:$<TARGET_PROPERTY:TYPE>,EXECUTABLE>:${files}>")

  if(_embr_top_level)
    add_library(${target}_strict OBJECT ${files})
    target_link_libraries(${target}_strict PRIVATE ${target})
    embr_enable_strict_c_warnings_on_sources(${files})
  endif()
endfunction()

# embr_check_object_libraries()
#   After every target is declared: fails the configure if a target of a firmware build
#   links one of Embr's OBJECT libraries or takes its $<TARGET_OBJECTS>, since its objects
#   would reach the link line at a place that depends on the generator. The <board>_strict
#   targets are OBJECT libraries, too, so nothing links those either. Embr's own targets:
#   those named embr_*, whose source folder is in Embr and out of the build folder (not
#   the SDKs and libraries it fetches, wherever they are).
function(embr_check_object_libraries)
  if(NOT EMBR_TARGET STREQUAL "firmware")
    return()
  endif()
  set(dirs "${_EMBR_BOARD_LIBRARY_ROOT}")
  set(ours "")
  while(dirs)
    list(POP_FRONT dirs dir)
    get_property(subdirs DIRECTORY "${dir}" PROPERTY SUBDIRECTORIES)
    list(APPEND dirs ${subdirs})
    cmake_path(IS_PREFIX _EMBR_BOARD_LIBRARY_ROOT "${dir}" NORMALIZE in_embr)
    cmake_path(IS_PREFIX CMAKE_BINARY_DIR "${dir}" NORMALIZE in_build)
    if(in_embr AND NOT in_build)
      get_property(targets DIRECTORY "${dir}" PROPERTY BUILDSYSTEM_TARGETS)
      list(FILTER targets INCLUDE REGEX "^embr_")
      list(APPEND ours ${targets})
    endif()
  endwhile()
  set(objects "")
  foreach(target IN LISTS ours)
    get_target_property(type ${target} TYPE)
    if(type STREQUAL "OBJECT_LIBRARY")
      list(APPEND objects ${target})
    endif()
  endforeach()
  foreach(target IN LISTS ours)
    get_target_property(links ${target} LINK_LIBRARIES)
    get_target_property(sources ${target} SOURCES)
    get_target_property(interface_links ${target} INTERFACE_LINK_LIBRARIES)
    get_target_property(interface_sources ${target} INTERFACE_SOURCES)
    foreach(link IN LISTS links interface_links)
      string(REGEX REPLACE "^\\$<LINK_ONLY:(.*)>$" "\\1" link "${link}")
      if(TARGET "${link}")
        get_target_property(real "${link}" ALIASED_TARGET)
        if(real)
          set(link "${real}")
        endif()
        if(link IN_LIST objects)
          message(FATAL_ERROR "${target} links ${link}, an OBJECT library: CMake's generators "
            "put its objects at different places on the link line (Ninja first, Makefiles "
            "last). Make it an INTERFACE library with embr_board_sources() "
            "(cmake/EmbrBoardLibrary.cmake).")
        endif()
      endif()
    endforeach()
    foreach(source IN LISTS sources interface_sources)
      foreach(object IN LISTS objects)
        if(source MATCHES "TARGET_OBJECTS:${object}>")
          message(FATAL_ERROR "${target} takes the objects of ${object}, an OBJECT library: "
            "their place on the link line depends on the generator.")
        endif()
      endforeach()
    endforeach()
  endforeach()
endfunction()
