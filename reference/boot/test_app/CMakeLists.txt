# Targets:
# - embr_test_app_<kind> (executables, .elf/.bin): the five test apps
#   (good, nusb, hang, crsh, late) linked into the reference board's app slot.

set(_embr_test_app_kinds good nusb hang crsh late)

if(EMBR_HAL_BACKEND STREQUAL "espidf")
  # ESP-IDF apps; <target>.bin (esptool elf2image) is the body the slot holds.
  foreach(kind IN LISTS _embr_test_app_kinds)
    list(FIND _embr_test_app_kinds ${kind} index)
    math(EXPR kind_id "${index} + 1")
    set(target embr_test_app_${kind})
    add_executable(${target} main_espidf.c)
    target_link_libraries(${target}
      PRIVATE
        ${EMBR_REF_BSP_TARGET}
        embr::boot_app_espidf
    )
    embr_espidf_add_app(${target})
    target_compile_definitions(${target}
      PRIVATE
        ${EMBR_REF_BOARD_DEFINE}
        EMBR_TEST_APP_KIND=${kind_id}
    )
    target_compile_features(${target} PRIVATE c_std_11)
  endforeach()
  embr_enable_strict_c_warnings_on_sources(main_espidf.c)
  return()
endif()

foreach(kind IN LISTS _embr_test_app_kinds)
  list(FIND _embr_test_app_kinds ${kind} index)
  math(EXPR kind_id "${index} + 1")
  set(target embr_test_app_${kind})
  add_executable(${target} main.c)
  if(EMBR_HAL_BACKEND STREQUAL "rp2350")
    target_link_libraries(${target}
      PRIVATE
        ${EMBR_REF_BSP_TARGET}
    )
  else()
    target_link_libraries(${target}
      PRIVATE
        ${EMBR_REF_BSP_TARGET}
        CMSIS::STM32::${EMBR_STM32_DEVICE}
        STM32::NoSys
    )
  endif()
  # The reference board's slot and RAM (its board.h, reference/CMakeLists.txt).
  embr_boot_app_link(${target}
    SLOT_ADDRESS ${EMBR_REF_SLOT_ADDRESS} SLOT_SIZE ${EMBR_REF_SLOT_SIZE}
    RAM_ADDRESS ${EMBR_REF_RAM_START} RAM_SIZE ${EMBR_REF_RAM_SIZE}
    HEAP_SIZE 0 STACK_SIZE 0x1000
  )
  target_compile_definitions(${target}
    PRIVATE
      ${EMBR_REF_BOARD_DEFINE}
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
