include_guard(GLOBAL)

# What a program on one of the boards that Embr knows needs from CMake, in two calls. The
# starter project (template/) shows both; a product with a board of its own sets the
# variables of embr_select_board() itself.
#
#   embr_select_board(<board>)     before project()
#   embr_add_program(<target> SOURCES <file>... [LIBRARIES <target>...])
#
# Boards: stm32f411ce_blackpill, stm32g474ce_weact, rp2350_pico2_arm, rp2350_pico2_riscv,
# esp32p4_pico and esp32s3_feather (with ESP-IDF installed, and its own bootloader), and
# "computer" for a program that runs here, on embr::os's own kernel.

set(_EMBR_PROJECT_CMAKE_DIR "${CMAKE_CURRENT_LIST_DIR}")
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}")
include("${CMAKE_CURRENT_LIST_DIR}/EmbrFirmwareTarget.cmake")

# Chooses the chip's backends and compiler. Sets EMBR_LANGUAGES, for project().
macro(embr_select_board board)
  set(EMBR_BOARD "${board}")
  if(EMBR_BOARD STREQUAL "computer")
    set(EMBR_TARGET "host" CACHE STRING "" FORCE)
    set(EMBR_LANGUAGES C CXX)
  else()
    set(EMBR_TARGET "firmware" CACHE STRING "" FORCE)
    set(EMBR_OS_BACKEND "freertos" CACHE STRING "" FORCE)
    if(EMBR_BOARD STREQUAL "stm32f411ce_blackpill")
      set(EMBR_HAL_BACKEND "stm32f4" CACHE STRING "" FORCE)
      set(EMBR_STM32_CHIP "STM32F411CE" CACHE STRING "" FORCE)
      set(EMBR_STM32_DEVICE "F411xE" CACHE STRING "" FORCE)
      set(_embr_board_module board_stm32f411ce_blackpill)
    elseif(EMBR_BOARD STREQUAL "stm32g474ce_weact")
      set(EMBR_HAL_BACKEND "stm32g4" CACHE STRING "" FORCE)
      set(EMBR_STM32_CHIP "STM32G474CE" CACHE STRING "" FORCE)
      set(EMBR_STM32_DEVICE "G474xx" CACHE STRING "" FORCE)
      set(_embr_board_module board_stm32g474ce_weact)
    elseif(EMBR_BOARD MATCHES "^rp2350_pico2_(arm|riscv)$")
      set(EMBR_RP2350_ISA "${CMAKE_MATCH_1}" CACHE STRING "" FORCE)
      set(EMBR_HAL_BACKEND "rp2350" CACHE STRING "" FORCE)
      set(_embr_board_module board_rp2350_pico2)
    elseif(EMBR_BOARD MATCHES "^(esp32p4)_pico$|^(esp32s3)_feather$")
      set(IDF_TARGET "${CMAKE_MATCH_1}${CMAKE_MATCH_2}" CACHE STRING "" FORCE)
      set(EMBR_HAL_BACKEND "espidf" CACHE STRING "" FORCE)
      set(EMBR_OS_BACKEND "espidf" CACHE STRING "" FORCE)
      set(EMBR_ESPIDF_EMBR_BOOTLOADER OFF CACHE BOOL "" FORCE)
      set(EMBR_ESPIDF_BOARD_SDKCONFIG
        "${_EMBR_PROJECT_CMAKE_DIR}/espidf/${EMBR_BOARD}.defaults" CACHE FILEPATH "" FORCE)
      set(_embr_board_module "")
    else()
      message(FATAL_ERROR "Embr has no board '${EMBR_BOARD}'. It has stm32f411ce_blackpill, "
        "stm32g474ce_weact, rp2350_pico2_arm, rp2350_pico2_riscv, esp32p4_pico, "
        "esp32s3_feather, and computer.")
    endif()
    embr_configure_firmware_toolchain()
    set(EMBR_LANGUAGES ${_embr_languages_fw})
  endif()
endmacro()

# After project(), before Embr is added: the chip's compiler flags, for everything built.
macro(embr_configure_board)
  if(NOT EMBR_BOARD STREQUAL "computer")
    embr_configure_firmware_target_abi()
  endif()
endmacro()

# An executable for the board. For a chip that is an .elf with its start-up code, the .bin
# and, for the Pico 2, the .uf2 beside it. For an ESP32 also <target>-full.bin, a whole flash.
function(embr_add_program target)
  cmake_parse_arguments(PARSE_ARGV 1 arg "" "" "SOURCES;LIBRARIES")
  add_executable(${target} ${arg_SOURCES})
  target_link_libraries(${target} PRIVATE ${arg_LIBRARIES} embr::os_backend)
  if(EMBR_BOARD STREQUAL "computer")
    return()
  endif()
  target_link_libraries(${target} PRIVATE embr::hal_backend)
  if(EMBR_HAL_BACKEND STREQUAL "espidf")
    embr_espidf_add_app(${target})
    if(IDF_TARGET STREQUAL "esp32p4")
      embr_espidf_add_flash_image(${target} FLASH_SIZE 16MB BOOTLOADER_OFFSET 0x2000)
    else()
      embr_espidf_add_flash_image(${target} FLASH_SIZE 4MB BOOTLOADER_OFFSET 0x0)
    endif()
    return()
  endif()
  target_link_libraries(${target} PRIVATE embr::${_embr_board_module})
  set_target_properties(${target} PROPERTIES SUFFIX ".elf")
  if(EMBR_HAL_BACKEND STREQUAL "rp2350")
    pico_add_extra_outputs(${target})
  else()
    stm32_print_size_of_target(${target})
    stm32_generate_binary_file(${target})
  endif()
endfunction()
