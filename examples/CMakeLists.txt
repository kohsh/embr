# The examples: one folder and one main.c (or main.cpp) per peripheral, for every reference
# board. `embr.py --run examples` runs the same programs in Renode. Firmware
# only; a program starts at the beginning of flash, without Embr Boot.

# ==== Languages ================================================================

enable_language(CXX) # For the examples in C++; the firmware itself is C

# ==== Support =================================================================

string(TOUPPER "EMBR_EXAMPLE_BOARD_${EMBR_REF_BOARD}" _embr_example_board_define)
set(_embr_example_sources support/example.c support/boards/console.c)
if(EMBR_HAL_BACKEND MATCHES "^stm32")
  list(APPEND _embr_example_sources support/boards/stm32.c)
  set(_embr_example_board embr::board_${EMBR_REF_BOARD})
elseif(EMBR_HAL_BACKEND STREQUAL "rp2350")
  list(APPEND _embr_example_sources support/boards/rp2350.c)
  set(_embr_example_board embr::board_rp2350_pico2)
else()
  list(APPEND _embr_example_sources support/boards/esp32.c)
  set(_embr_example_board idf::hal)
endif()

list(TRANSFORM _embr_example_sources PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/")
embr_enable_strict_c_warnings_on_sources(${_embr_example_sources})

function(_embr_example_flash_image target)
  set(_image "${CMAKE_CURRENT_BINARY_DIR}/${target}-full.bin")
  idf_build_get_property(_python PYTHON)
  add_custom_command(
    OUTPUT "${_image}"
    COMMAND ${_python} "${IDF_PATH}/components/esptool_py/esptool/esptool.py"
            --chip ${IDF_TARGET} merge_bin --fill-flash-size ${EMBR_REF_ESP_FLASH_SIZE} -o "${_image}"
            ${EMBR_REF_ESP_BOOTLOADER_OFFSET} "${CMAKE_BINARY_DIR}/bootloader/bootloader.bin"
            0x10000 "${CMAKE_BINARY_DIR}/partition_table/partition-table.bin"
            0x20000 "$<TARGET_FILE_DIR:${target}>/${target}.bin"
    DEPENDS ${target}
            bootloader "${CMAKE_BINARY_DIR}/bootloader/bootloader.bin"
            partition_table_bin "${CMAKE_BINARY_DIR}/partition_table/partition-table.bin"
    COMMENT "Generating ${target}-full.bin"
    VERBATIM
  )
  add_custom_target(${target}_full ALL DEPENDS "${_image}")
endfunction()

# embr_add_example(<name> [<extra library>...])
#   Defines embr_example_<name> from <name>/main.c, with its .bin (and, for the
#   Pico 2, .uf2) beside the .elf. On the ESP32s, embr_example_<name>-full.bin
#   is a whole flash: the bootloader starts the app in the factory partition, as
#   no update is installed.
function(embr_add_example name)
  set(target embr_example_${name})
  set(_main "${CMAKE_CURRENT_SOURCE_DIR}/${name}/main.c")
  embr_enable_strict_c_warnings_on_sources("${_main}" "${CMAKE_CURRENT_SOURCE_DIR}/support/sweep.c")
  if(NOT EXISTS "${_main}")
    set(_main "${CMAKE_CURRENT_SOURCE_DIR}/${name}/main.cpp")
    set_source_files_properties("${_main}" PROPERTIES
      COMPILE_OPTIONS "${EMBR_STRICT_CXX_WARNING_FLAGS};-fno-exceptions;-fno-rtti;-fno-threadsafe-statics"
    )
  endif()
  add_executable(${target} "${_main}" ${_embr_example_sources})
  target_include_directories(${target}
    PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/support/include
      ${CMAKE_CURRENT_SOURCE_DIR}/support/boards
      ${PROJECT_SOURCE_DIR}/src/os # The contract of embr::os
  )
  target_link_libraries(${target} PRIVATE embr::hal_backend ${_embr_example_board} ${ARGN})
  target_compile_definitions(${target} PRIVATE ${_embr_example_board_define})
  target_compile_features(${target} PRIVATE c_std_11 cxx_std_20)
  set_target_properties(${target} PROPERTIES SUFFIX ".elf")
  if(EMBR_HAL_BACKEND STREQUAL "espidf")
    embr_espidf_add_app(${target})
    # ESP-IDF's own linker scripts put IRAM's code and data in one segment.
    target_link_options(${target} PRIVATE -Wl,--no-warn-rwx-segments)
    _embr_example_flash_image(${target})
  elseif(EMBR_HAL_BACKEND STREQUAL "rp2350")
    pico_add_extra_outputs(${target})
  else()
    stm32_print_size_of_target(${target})
    stm32_generate_binary_file(${target})
  endif()
endfunction()

# ==== Examples ================================================================

# Every folder with a main.c or main.cpp. Its example.cmake, if there is one, may set
# EMBR_EXAMPLE_LIBRARIES, EMBR_EXAMPLE_SOURCES (beside main.c), or
# EMBR_EXAMPLE_SKIP on a board or in a build that can't run it.
file(GLOB _embr_examples CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}"
  "${CMAKE_CURRENT_SOURCE_DIR}/*/main.c" "${CMAKE_CURRENT_SOURCE_DIR}/*/main.cpp"
)
foreach(_embr_main IN LISTS _embr_examples)
  get_filename_component(_embr_name "${_embr_main}" DIRECTORY)
  set(EMBR_EXAMPLE_LIBRARIES "")
  set(EMBR_EXAMPLE_SOURCES "")
  set(EMBR_EXAMPLE_SKIP FALSE)
  include("${CMAKE_CURRENT_SOURCE_DIR}/${_embr_name}/example.cmake" OPTIONAL)
  if(NOT EMBR_EXAMPLE_SKIP)
    embr_add_example(${_embr_name} ${EMBR_EXAMPLE_LIBRARIES})
    list(TRANSFORM EMBR_EXAMPLE_SOURCES PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/${_embr_name}/")
    target_sources(embr_example_${_embr_name} PRIVATE ${EMBR_EXAMPLE_SOURCES})
  endif()
endforeach()

# ==== Checks ==================================================================

# A product with a FreeRTOSConfig.h of its own may leave the tickless idle out: what depends on
# it compiles then, too.
if(EMBR_OS_BACKEND STREQUAL "freertos")
  add_library(embr_check_no_tickless_idle OBJECT
    ${PROJECT_SOURCE_DIR}/src/os/freertos/port.c
    ${PROJECT_SOURCE_DIR}/src/os_hal/power_freertos.c
  )
  target_compile_definitions(embr_check_no_tickless_idle PRIVATE configUSE_TICKLESS_IDLE=0)
  target_include_directories(embr_check_no_tickless_idle
    PRIVATE
      ${EMBR_FREERTOS_CONFIG_DIR}
      ${PROJECT_SOURCE_DIR}/src/os
  )
  target_link_libraries(embr_check_no_tickless_idle PRIVATE embr::os_hal embr::os ${EMBR_FREERTOS_TARGET})
endif()
