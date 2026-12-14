# Targets:
# - embr_test_app_<kind> (executables, .elf/.bin): the five test apps
#   (good, nusb, hang, crsh, late) linked into the reference board's app slot.

set(_embr_test_app_kinds good nusb hang crsh late)

foreach(kind IN LISTS _embr_test_app_kinds)
  list(FIND _embr_test_app_kinds ${kind} index)
  math(EXPR kind_id "${index} + 1")
  set(target embr_test_app_${kind})
  add_executable(${target} main.c)
  target_link_libraries(${target}
    PRIVATE
      embr::reference_blackpill_bsp
      CMSIS::STM32::${EMBR_STM32_DEVICE}
      STM32::NoSys
  )
  stm32_add_linker_script(${target} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/test_app.ld)
  target_compile_definitions(${target} PRIVATE EMBR_TEST_APP_KIND=${kind_id})
  target_compile_features(${target} PRIVATE c_std_11)
  embr_enable_strict_c_warnings(${target})
  stm32_print_size_of_target(${target})
  stm32_generate_binary_file(${target})
endforeach()
