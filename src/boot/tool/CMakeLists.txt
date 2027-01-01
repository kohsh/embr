# Targets:
# - embr_boot_tool_lib: internal library holding embr_boot_tool's units
#   (option parsing, commands, runner, AnswerTimes, EmulatorClock), shared
#   between the executable and its unit tests.
# - embr_boot_tool: the bootloader's test host. Makes signing keys and .embr
#   packages, and drives a bootloader (info, update, reboot, the 1200-baud
#   touch) over a serial port or a TCP socket (Renode). Host only.

# ==== Sources =================================================================

set(embr_boot_tool_lib_sources
  AnswerTimes.cpp
  AnswerTimes.h
  EmulatorClock.cpp
  EmulatorClock.h
  ToolCommands.cpp
  ToolCommands.h
  ToolOptions.cpp
  ToolOptions.h
  ToolRunner.cpp
  ToolRunner.h
)

# ==== Library Target ==========================================================

add_library(embr_boot_tool_lib STATIC ${embr_boot_tool_lib_sources})
target_include_directories(embr_boot_tool_lib
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
)
target_link_libraries(embr_boot_tool_lib
  PUBLIC
    embr::boot_update
    embr::link_serial
  PRIVATE
    CLI11::CLI11
)
target_compile_features(embr_boot_tool_lib PUBLIC cxx_std_20)
embr_enable_strict_cxx_warnings(embr_boot_tool_lib)

# ==== Executable Target =======================================================

add_executable(embr_boot_tool main.cpp)
target_link_libraries(embr_boot_tool
  PRIVATE
    embr_boot_tool_lib
)
target_compile_features(embr_boot_tool PRIVATE cxx_std_20)
embr_enable_strict_cxx_warnings(embr_boot_tool)

# ==== Tests ===================================================================

if(EMBR_BUILD_TESTS AND TARGET embr_boot_sim)
  add_subdirectory(tests)
endif()
