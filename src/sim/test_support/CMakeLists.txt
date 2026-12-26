# embr::sim_test_support: helpers for host unit tests of serial and network
# code. Tests check PseudoTerminal::isSupported() and skip where it is false.

include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

set(embr_sim_test_support_sources
  include/embr/sim/test_support/PseudoTerminal.h
  include/embr/sim/test_support/TestSocket.h
)
if(WIN32)
  list(APPEND embr_sim_test_support_sources PseudoTerminal_unsupported.cpp)
else()
  list(APPEND embr_sim_test_support_sources PseudoTerminal_posix.cpp)
endif()
if(WIN32)
  list(APPEND embr_sim_test_support_sources TestSocket_windows.cpp)
else()
  list(APPEND embr_sim_test_support_sources TestSocket_posix.cpp)
endif()

add_library(embr_sim_test_support STATIC ${embr_sim_test_support_sources})
add_library(embr::sim_test_support ALIAS embr_sim_test_support)
target_include_directories(embr_sim_test_support
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
if(WIN32)
  target_link_libraries(embr_sim_test_support PRIVATE ws2_32)
endif()
target_compile_features(embr_sim_test_support PUBLIC cxx_std_20)
embr_enable_strict_cxx_warnings(embr_sim_test_support)
