include(EmbrFuzz)

embr_add_fuzzer(f20_panel_tools
  SOURCES f20_panel_tools.cpp
  LIBS embr::sim_panel
  CORPUS corpus/f20_panel_tools
)
