include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# Targets:
# - embr_boot_update (`embr::boot_update`): the host side of
#   firmware updates: Package / PackageBuilder (.embr files, Ed25519
#   signing), BootloaderClient (typed protocol v1 requests over a
#   ByteTransport), LinkByteTransport (a ByteTransport over any Embr Link
#   transport), StreamTransport (a serial port or TCP socket, on Embr Link),
#   ReleaseCatalog (release lists, board filtering and SHA256SUMS checks),
#   Updater (the whole update procedure) and DeviceUpdater (end-to-end host
#   update: touch, bootloader port discovery, Updater, and app return).
#   Host only.

# ==== Sources =================================================================

set(embr_boot_update_sources
  BootloaderClient.cpp
  DeviceUpdater.cpp
  JsonValue.cpp
  JsonValue.h
  LinkByteTransport.cpp
  Package.cpp
  PackageBuilder.cpp
  ReleaseCatalog.cpp
  StreamTransport.cpp
  Updater.cpp
  include/embr/boot/update/BootloaderClient.h
  include/embr/boot/update/ByteTransport.h
  include/embr/boot/update/DeviceUpdater.h
  include/embr/boot/update/LinkByteTransport.h
  include/embr/boot/update/Package.h
  include/embr/boot/update/PackageBuilder.h
  include/embr/boot/update/ReleaseCatalog.h
  include/embr/boot/update/StreamTransport.h
  include/embr/boot/update/Updater.h
)

# ==== Target Definition =======================================================

add_library(embr_boot_update STATIC ${embr_boot_update_sources})
add_library(embr::boot_update ALIAS embr_boot_update)

# ==== Include Directories =====================================================

target_include_directories(embr_boot_update
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(embr_boot_update
  PUBLIC embr::boot_protocol embr::boot_image embr::link_transport embr::link_serial monocypher_ed25519
  PRIVATE embr::link_pairing
)

# ==== Compile Features & Options ==============================================

target_compile_features(embr_boot_update PUBLIC cxx_std_20)
embr_enable_strict_cxx_warnings(embr_boot_update)
