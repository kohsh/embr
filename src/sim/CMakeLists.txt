# The host side of an emulated board (host only).
#
# - test_support: a loopback socket and a pseudo terminal for unit tests
# - panel: the panel simulator's engine

add_subdirectory(test_support)
add_subdirectory(panel)
if(EMBR_BUILD_TESTS OR EMBR_BUILD_FUZZERS)
  add_subdirectory(fuzz)
endif()
