include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# Targets:
# - embr_hal_host (`embr::hal_host`): the HAL's factories on the host: each
#   embrHal*Create() fails, so drivers link everywhere and host tests
#   give them fakes. C11.

file(GLOB _embr_hal_host_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.c")
add_library(embr_hal_host STATIC ${_embr_hal_host_sources} ../irq/sleep.c)
add_library(embr::hal_host ALIAS embr_hal_host)

target_link_libraries(embr_hal_host PUBLIC embr::hal)
target_compile_features(embr_hal_host PUBLIC c_std_11)
embr_enable_strict_c_warnings(embr_hal_host)

# ==== Tests ===================================================================

if(EMBR_BUILD_TESTS AND EMBR_TARGET STREQUAL "host")
  add_subdirectory(tests)
endif()
