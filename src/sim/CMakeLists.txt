# The host side of an emulated board (host only).
#
# - test_support: a loopback socket, a pseudo terminal and planned failures
#   for unit tests
# - panel: the panel simulator's engine

embr_add_module(sim_test_support test_support)
embr_add_module(sim_panel panel)
if(EMBR_BUILD_TESTS OR EMBR_BUILD_FUZZERS)
  add_subdirectory(fuzz)
endif()
