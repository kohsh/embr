# embr::sim_panel: the panel simulator's engine. A product draws its own
# window on it.

include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

find_package(Threads REQUIRED)

set(embr_sim_panel_sources
  BridgeSocket.h
  KnobController.cpp
  PanelCli.cpp
  PanelLayout.cpp
  PanelProtocol.cpp
  RenodeBridgeClient.cpp
  UsbHostLink.cpp
  include/embr/sim/panel/KnobController.h
  include/embr/sim/panel/PanelCli.h
  include/embr/sim/panel/PanelLayout.h
  include/embr/sim/panel/PanelProtocol.h
  include/embr/sim/panel/RenodeBridgeClient.h
  include/embr/sim/panel/UsbHostLink.h
)
if(WIN32)
  list(APPEND embr_sim_panel_sources BridgeSocket_windows.cpp)
else()
  list(APPEND embr_sim_panel_sources BridgeSocket_posix.cpp)
endif()

add_library(embr_sim_panel STATIC ${embr_sim_panel_sources})
add_library(embr::sim_panel ALIAS embr_sim_panel)
target_include_directories(embr_sim_panel
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(embr_sim_panel PRIVATE Threads::Threads)
if(WIN32)
  target_link_libraries(embr_sim_panel PRIVATE ws2_32)
endif()
target_compile_features(embr_sim_panel PUBLIC cxx_std_20)
embr_enable_strict_cxx_warnings(embr_sim_panel)

if(EMBR_BUILD_TESTS)
  add_executable(embr_sim_panel_tests
    tests/PanelControlsTest.cpp
    tests/PanelSimTest.cpp
  )
  target_link_libraries(embr_sim_panel_tests
    PRIVATE embr::sim_panel embr::sim_test_support GTest::gtest_main
  )
  target_compile_features(embr_sim_panel_tests PRIVATE cxx_std_20)
  embr_enable_strict_cxx_warnings(embr_sim_panel_tests BASIC)
  gtest_discover_tests(embr_sim_panel_tests
    PROPERTIES
      LABELS "sim"
      TIMEOUT 120
  )
endif()
