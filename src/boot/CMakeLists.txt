# Embr Boot: a signed, single-slot bootloader. A product supplies its board's
# flash map, its identity and its keys (reference/ has Embr's own).
#
# - image (C11): the image header, CRC, body hash, signatures
# - protocol (C11): the frozen wire protocol
# - contract (C11): the mailbox and slot words the bootloader and apps share
# - core (C11): the platform-free boot decision and upload logic
# - app (C11): the app's side of the contract; app/stm32f4 (firmware) its port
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
add_subdirectory(app)
if(EMBR_TARGET STREQUAL "host")
  embr_fetch_asio()
  embr_fetch_cli11()
  add_subdirectory(update)
  add_subdirectory(bench)
  add_subdirectory(tool)
  if(EMBR_BUILD_TESTS)
    add_subdirectory(tests)
  endif()
  if(EMBR_BUILD_TESTS OR EMBR_BUILD_FUZZERS)
    add_subdirectory(fuzz)
  endif()
elseif(EMBR_TARGET STREQUAL "firmware")
  # A bootloader has a size gate: its libraries build for size in every
  # configuration.
  foreach(_embr_target
      monocypher monocypher_ed25519 embr_boot_image embr_boot_protocol
      embr_boot_contract embr_boot_core embr_codec)
    target_compile_options(${_embr_target} PRIVATE -Os)
  endforeach()
  if(EMBR_HAL_BACKEND STREQUAL "stm32f4")
    add_subdirectory(port/stm32f4)
    add_subdirectory(port/stm32f4_display)
    add_subdirectory(app/stm32f4)
  elseif(EMBR_HAL_BACKEND STREQUAL "stm32g4")
    add_subdirectory(port/stm32g4)
    add_subdirectory(port/stm32g4_display)
    add_subdirectory(app/stm32g4)
  elseif(EMBR_HAL_BACKEND STREQUAL "rp2350")
    add_subdirectory(port/rp2350)
    add_subdirectory(port/rp2350_display)
    add_subdirectory(app/rp2350)
  elseif(EMBR_HAL_BACKEND STREQUAL "espidf")
    add_subdirectory(port/espidf)
    add_subdirectory(app/espidf)
  endif()
endif()
