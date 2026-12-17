include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# Targets:
# - embr_link_channel (`embr::link_channel`): the encrypted channel (X25519,
#   XChaCha20-Poly1305 and BLAKE2b on Monocypher) under a product's protocol,
#   which names it with an embrLinkChannelIdentity_t. C11, no allocation,
#   no clock or random source of its own; host and WebAssembly.

# ==== Sources =================================================================

set(embr_link_channel_sources
  channel.c
  include/embr/link/channel/channel.h
)

# ==== Target Definition =======================================================

add_library(embr_link_channel STATIC ${embr_link_channel_sources})
add_library(embr::link_channel ALIAS embr_link_channel)

# ==== Include Directories =====================================================

target_include_directories(embr_link_channel
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(embr_link_channel
  PRIVATE monocypher
)

# ==== Compile Features & Options ==============================================

target_compile_features(embr_link_channel PUBLIC c_std_11)
embr_enable_strict_c_warnings(embr_link_channel)
