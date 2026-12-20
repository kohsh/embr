# Targets:
# - embr_test_app_<kind> (executables, .elf/.bin): the five test apps
#   (good, nusb, hang, crsh, late) linked into the reference board's app slot.

set(_embr_test_app_kinds good nusb hang crsh late)

if(EMBR_HAL_BACKEND STREQUAL "espidf")
  if(EMBR_REF_BOARD STREQUAL "esp32s3_feather")
    set(_embr_ref_esp_bsp embr::reference_esp32s3_bsp)
    set(_embr_ref_esp_board_def EMBR_REF_BOARD_ESP32S3_FEATHER)
  else()
    set(_embr_ref_esp_bsp embr::reference_esp32p4_bsp)
    set(_embr_ref_esp_board_def EMBR_REF_BOARD_ESP32P4_PICO)
  endif()
  # ESP-IDF apps; <target>.bin (esptool elf2image) is the body the slot holds.
  foreach(kind IN LISTS _embr_test_app_kinds)
    list(FIND _embr_test_app_kinds ${kind} index)
    math(EXPR kind_id "${index} + 1")
    set(target embr_test_app_${kind})
    add_executable(${target} main_espidf.c)
    target_link_libraries(${target}
      PRIVATE
        ${_embr_ref_esp_bsp}
        embr::boot_app_espidf
    )
    embr_espidf_add_app(${target})
    target_compile_definitions(${target}
      PRIVATE
        ${_embr_ref_esp_board_def}
        EMBR_TEST_APP_KIND=${kind_id}
    )
    target_compile_features(${target} PRIVATE c_std_11)
  endforeach()
  embr_enable_strict_c_warnings_on_sources(main_espidf.c)
  return()
endif()

if(EMBR_REF_BOARD STREQUAL "stm32g474ce_weact")
  set(_embr_ref_bsp_target embr::reference_weact_g474_bsp)
  set(_embr_ref_board_def EMBR_REF_BOARD_STM32G474CE_WEACT)
  set(_embr_ref_slot_addr 0x0800C000)
  set(_embr_ref_slot_size 0x74000)
  set(_embr_ref_ram_addr 0x20000000)
  set(_embr_ref_ram_size 0x20000)
elseif(EMBR_REF_BOARD STREQUAL "rp2350_pico2_arm")
  set(_embr_ref_bsp_target embr::reference_pico2_bsp)
  set(_embr_ref_board_def EMBR_REF_BOARD_RP2350_PICO2_ARM)
  set(_embr_ref_slot_addr 0x10011000)
  set(_embr_ref_slot_size 0x3EF000)
  set(_embr_ref_ram_addr 0x20000000)
  set(_embr_ref_ram_size 0x82000)
elseif(EMBR_REF_BOARD STREQUAL "rp2350_pico2_riscv")
  set(_embr_ref_bsp_target embr::reference_pico2_bsp)
  set(_embr_ref_board_def EMBR_REF_BOARD_RP2350_PICO2_RISCV)
  set(_embr_ref_slot_addr 0x10011000)
  set(_embr_ref_slot_size 0x3EF000)
  set(_embr_ref_ram_addr 0x20000000)
  set(_embr_ref_ram_size 0x82000)
else()
  set(_embr_ref_bsp_target embr::reference_blackpill_bsp)
  set(_embr_ref_board_def EMBR_REF_BOARD_STM32F411CE_BLACKPILL)
  set(_embr_ref_slot_addr 0x08010000)
  set(_embr_ref_slot_size 0x70000)
  set(_embr_ref_ram_addr 0x20000000)
  set(_embr_ref_ram_size 0x20000)
endif()

foreach(kind IN LISTS _embr_test_app_kinds)
  list(FIND _embr_test_app_kinds ${kind} index)
  math(EXPR kind_id "${index} + 1")
  set(target embr_test_app_${kind})
  add_executable(${target} main.c)
  if(EMBR_HAL_BACKEND STREQUAL "rp2350")
    target_link_libraries(${target}
      PRIVATE
        ${_embr_ref_bsp_target}
    )
  else()
    target_link_libraries(${target}
      PRIVATE
        ${_embr_ref_bsp_target}
        CMSIS::STM32::${EMBR_STM32_DEVICE}
        STM32::NoSys
    )
  endif()
  # The reference board's slot (EMBR_REF_SLOT_ADDRESS, EMBR_REF_SLOT_SIZE).
  embr_boot_app_link(${target}
    SLOT_ADDRESS ${_embr_ref_slot_addr} SLOT_SIZE ${_embr_ref_slot_size}
    RAM_ADDRESS ${_embr_ref_ram_addr} RAM_SIZE ${_embr_ref_ram_size}
    HEAP_SIZE 0 STACK_SIZE 0x1000
  )
  target_compile_definitions(${target}
    PRIVATE
      ${_embr_ref_board_def}
      EMBR_TEST_APP_KIND=${kind_id}
  )
  target_compile_features(${target} PRIVATE c_std_11)
  embr_enable_strict_c_warnings_on_sources(main.c)
  if(EMBR_HAL_BACKEND STREQUAL "rp2350")
    set(_embr_app_bin "${CMAKE_CURRENT_BINARY_DIR}/${target}.bin")
    add_custom_command(
      OUTPUT "${_embr_app_bin}"
      COMMAND "${CMAKE_OBJCOPY}" -O binary
              "$<TARGET_FILE:${target}>" "${_embr_app_bin}"
      DEPENDS ${target}
      COMMENT "Generating ${target}.bin"
      VERBATIM
    )
    add_custom_target(${target}_bin ALL DEPENDS "${_embr_app_bin}")
    pico_add_extra_outputs(${target})
  else()
    stm32_print_size_of_target(${target})
    stm32_generate_binary_file(${target})
  endif()
endforeach()
