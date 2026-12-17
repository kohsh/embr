# Every Embr module. Each declares its version and requirements in its
# module.cmake (cmake/EmbrModule.cmake).
#
# - codec: COBS, CRC-16 and frames
# - os, hal: the OS and HAL interfaces and their backends
# - drv: the drivers, one module each
# - board: the bare boards (firmware)
# - lite: the lite HALs, for bootloaders (firmware)
# - boot: Embr Boot, a signed single-slot USB bootloader (EMBR_WITH_BOOT)
# - sim: the host side of an emulated board (host)
# - link: host byte streams to a device, TCP and serial (host; EMBR_WITH_LINK,
#   or EMBR_WITH_BOOT, whose update tools use it)

add_subdirectory(codec)
add_subdirectory(os)
add_subdirectory(hal)
add_subdirectory(drv)
add_subdirectory(board)
add_subdirectory(lite)
if(EMBR_TARGET STREQUAL "host")
  add_subdirectory(sim)
  if(EMBR_WITH_LINK OR EMBR_WITH_BOOT)
    add_subdirectory(link)
  endif()
endif()
if(EMBR_WITH_BOOT)
  add_subdirectory(boot)
endif()
