# Embr Boot: a signed, single-slot bootloader. A product supplies its board's
# flash map, its identity and its keys (reference/ has Embr's own).
#
# - image (C11): the image header, CRC, body hash, signatures
# - protocol (C11): the frozen wire protocol
# - contract (C11): the mailbox and slot words the bootloader and apps share
# - core (C11): the platform-free boot decision and upload logic
# - update (C++20, host): packages, the protocol client and the updater
# - tool (host): the command-line host over those
# - port/stm32f4 (firmware): the lite HAL for STM32F4 boards

# ==== Dependencies (FetchContent / find_package) ==============================

include(EmbrMonocypher)
embr_fetch_monocypher()

# ==== Subdirectories ==========================================================

add_subdirectory(image)
add_subdirectory(protocol)
add_subdirectory(contract)
add_subdirectory(core)
if(EMBR_TARGET STREQUAL "host")
  embr_fetch_asio()
  embr_fetch_cli11()
  add_subdirectory(update)
  add_subdirectory(tool)
  if(EMBR_BUILD_TESTS)
    add_subdirectory(tests)
  endif()
elseif(EMBR_TARGET STREQUAL "firmware")
  add_subdirectory(port/stm32f4)
endif()
