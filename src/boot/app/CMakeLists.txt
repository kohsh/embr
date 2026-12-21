include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# Targets:
# - embr_boot_app (`embr::boot_app`): the app's side of the boot contract
#   (watchdog check-ins, confirmation, the crash count, fault records, the
#   request for update mode) on a small platform port. C11; host and
#   firmware.

# ==== Sources =================================================================

set(embr_boot_app_sources
  boot_app.c
  include/embr/boot/app/boot_app.h
)

# ==== Target Definition =======================================================

add_library(embr_boot_app STATIC ${embr_boot_app_sources})
add_library(embr::boot_app ALIAS embr_boot_app)

# ==== Include Directories =====================================================

target_include_directories(embr_boot_app
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(embr_boot_app
  PUBLIC embr::boot_contract
  PRIVATE embr::hal
)

# ==== Compile Features & Options ==============================================

target_compile_features(embr_boot_app PUBLIC c_std_11)
embr_enable_strict_c_warnings(embr_boot_app)
