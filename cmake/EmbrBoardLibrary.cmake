# A bare board's own files, for src/board/: an interface library's sources.
#
# embr_board_sources(<target> <source>...)
#   Adds the sources to <target>, an INTERFACE library, so that each executable that
#   links the board compiles them as its own objects. Not an OBJECT library: CMake's
#   generators put another target's objects at different places on the link line (Ninja
#   before the executable's own, Makefiles after them), and a line's order can reach the
#   image (the order of one caller's Arm veneers;
#   docs/future_work/2026-12-28_reproducible_firmware_plan.md). Only an executable takes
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

