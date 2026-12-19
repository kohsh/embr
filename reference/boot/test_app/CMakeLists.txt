# Targets:
# - embr_test_app_<kind> (executables, .elf/.bin): the five test apps
#   (good, nusb, hang, crsh, late) linked into the reference board's app slot.

set(_embr_test_app_kinds good nusb hang crsh late)

if(EMBR_REF_BOARD STREQUAL "stm32g474ce_weact")
  set(_embr_ref_bsp_target embr::reference_weact_g474_bsp)
  set(_embr_ref_board_def EMBR_REF_BOARD_STM32G474CE_WEACT)
  set(_embr_ref_slot_addr 0x0800C000)
  set(_embr_ref_slot_size 0x74000)
else()
  set(_embr_ref_bsp_target embr::reference_blackpill_bsp)
  set(_embr_ref_board_def EMBR_REF_BOARD_STM32F411CE_BLACKPILL)
  set(_embr_ref_slot_addr 0x08010000)
  set(_embr_ref_slot_size 0x70000)
endif()

foreach(kind IN LISTS _embr_test_app_kinds)
  list(FIND _embr_test_app_kinds ${kind} index)
  math(EXPR kind_id "${index} + 1")
  set(target embr_test_app_${kind})
  add_executable(${target} main.c)
  target_link_libraries(${target}
    PRIVATE
      ${_embr_ref_bsp_target}
      CMSIS::STM32::${EMBR_STM32_DEVICE}
      STM32::NoSys
  )
  # The reference board's slot (EMBR_REF_SLOT_ADDRESS, EMBR_REF_SLOT_SIZE).
  embr_boot_app_link(${target}
    SLOT_ADDRESS ${_embr_ref_slot_addr} SLOT_SIZE ${_embr_ref_slot_size}
    RAM_ADDRESS 0x20000000 RAM_SIZE 0x20000
    HEAP_SIZE 0 STACK_SIZE 0x1000
  )
  target_compile_definitions(${target}
    PRIVATE
      ${_embr_ref_board_def}
      EMBR_TEST_APP_KIND=${kind_id}
  )
  target_compile_features(${target} PRIVATE c_std_11)
  embr_enable_strict_c_warnings(${target})
  stm32_print_size_of_target(${target})
  stm32_generate_binary_file(${target})
endforeach()
