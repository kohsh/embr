# Every Embr module. Each declares its version and requirements in its
# module.cmake (cmake/EmbrModule.cmake).
#
# - codec: COBS and CRC-16
# - boot: Embr Boot, a signed single-slot USB bootloader (EMBR_WITH_BOOT)

add_subdirectory(codec)
add_subdirectory(lite)
if(EMBR_WITH_BOOT)
  add_subdirectory(boot)
endif()
