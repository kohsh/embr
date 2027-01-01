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
# - sim (host): a simulated board running the core, for tests
# - port/stm32f4 (firmware): the lite HAL for STM32F4 boards

# ==== Dependencies (FetchContent / find_package) ==============================

include(EmbrMonocypher)
embr_fetch_monocypher()

# ==== Subdirectories ==========================================================

embr_add_module(boot_image image)
embr_add_module(boot_protocol protocol)
embr_add_module(boot_contract contract)
embr_add_module(boot_core core)
embr_add_module(boot_app app)
if(EMBR_TARGET STREQUAL "host")
  embr_fetch_asio()
  embr_fetch_cli11()
  embr_add_module(boot_update update)
  embr_add_module(boot_bench bench)
  embr_add_module(boot_sim sim)
  embr_add_module(boot_update tool)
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
    if(TARGET ${_embr_target})
      target_compile_options(${_embr_target} PRIVATE -Os)
    endif()
  endforeach()
  if(EMBR_HAL_BACKEND STREQUAL "stm32f4")
    embr_add_module(boot_port_stm32f4 port/stm32f4)
    embr_add_module(boot_port_stm32f4_display port/stm32f4_display)
    embr_add_module(boot_app_stm32f4 app/stm32f4)
  elseif(EMBR_HAL_BACKEND STREQUAL "stm32g4")
    embr_add_module(boot_port_stm32g4 port/stm32g4)
    embr_add_module(boot_port_stm32g4_display port/stm32g4_display)
    embr_add_module(boot_app_stm32g4 app/stm32g4)
  elseif(EMBR_HAL_BACKEND STREQUAL "rp2350")
    embr_add_module(boot_port_rp2350 port/rp2350)
    embr_add_module(boot_port_rp2350_display port/rp2350_display)
    embr_add_module(boot_app_rp2350 app/rp2350)
  elseif(EMBR_HAL_BACKEND STREQUAL "espidf")
    embr_add_module(boot_port_espidf port/espidf)
    embr_add_module(boot_app_espidf app/espidf)
  endif()
endif()
