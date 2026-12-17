include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# Targets:
# - embr_link_pairing (`embr::link_pairing`): pairing network clients with a
#   host: PairingStore (six-digit codes, paired clients and their access
#   tokens, kept as SHA-256 hashes in a file the product names), HostKey (the
#   host's long-term channel key and its file), and Sha256, Hex and
#   SecureRandom (the OS random generator). Host only.

# ==== Sources =================================================================

set(embr_link_pairing_sources
  Hex.cpp
  HostKey.cpp
  PairingStore.cpp
  PairingTypes.cpp
  Sha256.cpp
  include/embr/link/pairing/Hex.h
  include/embr/link/pairing/HostKey.h
  include/embr/link/pairing/PairingStore.h
  include/embr/link/pairing/PairingTypes.h
  include/embr/link/pairing/SecureRandom.h
  include/embr/link/pairing/Sha256.h
)

# The OS random generator: one source per platform.
if(WIN32)
  list(APPEND embr_link_pairing_sources SecureRandom_windows.cpp)
  set(embr_link_pairing_platform_libs bcrypt)
else()
  list(APPEND embr_link_pairing_sources SecureRandom_posix.cpp)
  set(embr_link_pairing_platform_libs "")
endif()

# ==== Target Definition =======================================================

add_library(embr_link_pairing STATIC ${embr_link_pairing_sources})
add_library(embr::link_pairing ALIAS embr_link_pairing)

# ==== Include Directories =====================================================

target_include_directories(embr_link_pairing
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(embr_link_pairing
  PRIVATE embr::link_channel
  PRIVATE ${embr_link_pairing_platform_libs}
)

# ==== Compile Features & Options ==============================================

target_compile_features(embr_link_pairing PUBLIC cxx_std_20)
embr_enable_strict_cxx_warnings(embr_link_pairing)
