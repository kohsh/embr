include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# Targets:
# - embr_link_secure (`embr::link_secure`): the secure channel's transports
#   around any ITransport: SecureHostTransport (the host's end, with its
#   HostKey; it can also let plain clients through) and
#   SecureClientTransport (a client's end, pinning the host key's
#   fingerprint). Host only.

# ==== Sources =================================================================

set(embr_link_secure_sources
  OrderedSender.cpp
  OrderedSender.h
  SecureClientTransport.cpp
  SecureHostTransport.cpp
  SecureLink.cpp
  SecureLink.h
  include/embr/link/secure/SecureClientTransport.h
  include/embr/link/secure/SecureHostTransport.h
)

# ==== Target Definition =======================================================

add_library(embr_link_secure STATIC ${embr_link_secure_sources})
add_library(embr::link_secure ALIAS embr_link_secure)

# ==== Include Directories =====================================================

target_include_directories(embr_link_secure
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(embr_link_secure
  PUBLIC embr::link_transport
  PUBLIC embr::link_channel
  PUBLIC embr::link_pairing
)

# ==== Compile Features & Options ==============================================

target_compile_features(embr_link_secure PUBLIC cxx_std_20)
embr_enable_strict_cxx_warnings(embr_link_secure)
