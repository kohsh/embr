include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# Targets:
# - embr_hal_host (`embr::hal_host`): the HAL's factories on the host: each
#   embrHal*Create() fails, so drivers link everywhere and host tests
#   give them fakes. C11.

add_library(embr_hal_host STATIC host_hal_stub.c)
add_library(embr::hal_host ALIAS embr_hal_host)

target_link_libraries(embr_hal_host PUBLIC embr::hal)
target_compile_features(embr_hal_host PUBLIC c_std_11)
embr_enable_strict_c_warnings(embr_hal_host)
