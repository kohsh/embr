include_guard(GLOBAL)

# Building an app for an Embr Boot app slot (firmware builds).
#
# embr_boot_app_link(<target>
#   SLOT_ADDRESS <addr> SLOT_SIZE <size> RAM_ADDRESS <addr> RAM_SIZE <size>
#   [HEAP_SIZE <size>] [STACK_SIZE <size>] [HEADER_OFFSET <offset>]
#   [PARTITIONS_CSV <file>])
#
#   Links <target> into the slot:
#   - On stm32f4 / stm32g4: generates its linker script from
#     templates/embr_boot_app.ld.in (the body 0x200 into the slot, the mailbox
#     in the top 64 bytes of RAM) and sets EMBR_OWN_LINKER_SCRIPT.
#   - On rp2350: generates its XIP slot linker script from
#     templates/embr_boot_app_rp2350.ld.in (slot + HEADER_OFFSET, mailbox at
#     top 64 bytes of RAM) and wires pico_set_linker_script() if available.
#   - On espidf: records the partition layout & load address without overriding
#     ESP-IDF's linker scripts.
#   HEAP_SIZE defaults to 0x200, STACK_SIZE to 0x400, HEADER_OFFSET to 0x200.
#
# embr_boot_app_package(<target> BOARD_ID <id> VERSION <x.y.z>
#   [KEY <seed file> KEY_ID <n>] [OUTPUT <file>] [TOOL <embr_boot_tool>]
#   [UF2_OUTPUT <file>])
#
#   Adds <target>_package (built with ALL), which packs <target>'s body
#   into a .embr package with embr_boot_tool: signed when KEY is given.
#   OUTPUT defaults to <target>.embr beside the ELF; TOOL defaults to the
#   EMBR_BOOT_TOOL cache variable. embr_boot_tool is a host program, so a
#   firmware build names one built elsewhere; without one, the package is
#   skipped with a message.
#
# embr_link_map(<target>)
#
#   Writes the linker's map of <target> beside its ELF, as <file>.elf.map (the name the
#   Pico SDK gives it too, so either -Map makes the same file), for
#   python/embr/layout.py (the check of what the linker script can't order).
#   embr_boot_app_link() calls it; a product's own image, such as a
#   bootloader with its own linker script, may too.

set(EMBR_BOOT_TOOL "" CACHE FILEPATH
  "embr_boot_tool from a host build, for embr_boot_app_package()")

function(embr_link_map target)
  target_link_options(${target} PRIVATE "LINKER:-Map=$<TARGET_FILE:${target}>.map")
endfunction()

function(embr_boot_app_link target)
  cmake_parse_arguments(PARSE_ARGV 1 arg ""
    "SLOT_ADDRESS;SLOT_SIZE;RAM_ADDRESS;RAM_SIZE;HEAP_SIZE;STACK_SIZE;HEADER_OFFSET;PARTITIONS_CSV" "")
  foreach(required SLOT_ADDRESS SLOT_SIZE RAM_ADDRESS RAM_SIZE)
    if(NOT DEFINED arg_${required})
      message(FATAL_ERROR "embr_boot_app_link(${target}): ${required} is required")
    endif()
  endforeach()
  if(NOT DEFINED arg_HEAP_SIZE)
    set(arg_HEAP_SIZE 0x200)
  endif()
  if(NOT DEFINED arg_STACK_SIZE)
    set(arg_STACK_SIZE 0x400)
  endif()
  if(NOT DEFINED arg_HEADER_OFFSET)
    if(EMBR_HAL_BACKEND STREQUAL "espidf")
      set(arg_HEADER_OFFSET 0x0)
    else()
      set(arg_HEADER_OFFSET 0x200)
    endif()
  endif()

  math(EXPR load "${arg_SLOT_ADDRESS} + ${arg_HEADER_OFFSET}" OUTPUT_FORMAT HEXADECIMAL)

  if(EMBR_HAL_BACKEND STREQUAL "espidf")
    set_target_properties(${target} PROPERTIES
      EMBR_OWN_LINKER_SCRIPT ON
      EMBR_BOOT_APP_LOAD_ADDRESS ${load}
    )
    if(DEFINED arg_PARTITIONS_CSV)
      set_target_properties(${target} PROPERTIES
        EMBR_BOOT_APP_PARTITIONS_CSV "${arg_PARTITIONS_CSV}"
      )
    endif()
    return()
  endif()

  set(EMBR_LD_TARGET ${target})
  set(EMBR_LD_SLOT_ADDRESS ${arg_SLOT_ADDRESS})
  set(EMBR_LD_SLOT_SIZE ${arg_SLOT_SIZE})
  set(EMBR_LD_RAM_ADDRESS ${arg_RAM_ADDRESS})
  set(EMBR_LD_RAM_SIZE ${arg_RAM_SIZE})
  set(EMBR_LD_HEAP_SIZE ${arg_HEAP_SIZE})
  set(EMBR_LD_STACK_SIZE ${arg_STACK_SIZE})
  set(EMBR_LD_HEADER_OFFSET ${arg_HEADER_OFFSET})

  set(script "${CMAKE_CURRENT_BINARY_DIR}/${target}.ld")
  if(EMBR_HAL_BACKEND STREQUAL "rp2350")
    configure_file("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/templates/embr_boot_app_rp2350.ld.in"
      "${script}" @ONLY)
    if(COMMAND pico_set_linker_script)
      pico_set_linker_script(${target} "${script}")
    else()
      target_link_options(${target} PRIVATE -T "${script}")
      set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS "${script}")
    endif()
  else()
    configure_file("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/templates/embr_boot_app.ld.in"
      "${script}" @ONLY)
    target_link_options(${target} PRIVATE -T "${script}")
    set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS "${script}")
  endif()
  # No page alignment: else the first segment starts at the slot and takes the ELF file's own
  # header into the room for the image header, from where a .uf2 or a probe would flash it.
  target_link_options(${target} PRIVATE "LINKER:-n")
  if(NOT EMBR_RP2350_ISA STREQUAL "riscv")
    # Arm: each veneer after the code that calls it, so in the sorted order, and not in the
    # order the linker met the calls, which is the link line's. A veneer called from several
    # places is there once for each: 40 bytes more in Embr's test apps. The order of one
    # caller's veneers still follows the link line: the linker names them by section numbers.
    target_link_options(${target} PRIVATE "LINKER:--stub-group-size=4")
  endif()

  embr_link_map(${target})
  set_target_properties(${target} PROPERTIES
    EMBR_OWN_LINKER_SCRIPT ON
    EMBR_BOOT_APP_LOAD_ADDRESS ${load}
  )
endfunction()

function(embr_boot_app_package target)
  cmake_parse_arguments(PARSE_ARGV 1 arg ""
    "BOARD_ID;VERSION;KEY;KEY_ID;OUTPUT;TOOL;UF2_OUTPUT" "")
  foreach(required BOARD_ID VERSION)
    if(NOT DEFINED arg_${required})
      message(FATAL_ERROR "embr_boot_app_package(${target}): ${required} is required")
    endif()
  endforeach()
  get_target_property(load ${target} EMBR_BOOT_APP_LOAD_ADDRESS)
  if(NOT load)
    message(FATAL_ERROR "embr_boot_app_package(${target}): link it with embr_boot_app_link() first")
  endif()
  if(NOT DEFINED arg_TOOL)
    set(arg_TOOL "${EMBR_BOOT_TOOL}")
  endif()
  if(NOT arg_TOOL)
    message(STATUS "${target}: no .embr package (set EMBR_BOOT_TOOL to a host build's embr_boot_tool)")
    return()
  endif()
  if(NOT DEFINED arg_OUTPUT)
    set(arg_OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/${target}.embr")
  endif()

  get_filename_component(name "${arg_OUTPUT}" NAME)
  set(body "${CMAKE_CURRENT_BINARY_DIR}/${target}_body.bin")
  set(sign)
  if(DEFINED arg_KEY)
    if(NOT DEFINED arg_KEY_ID)
      set(arg_KEY_ID 0)
    endif()
    set(sign --key "${arg_KEY}" --key-id ${arg_KEY_ID})
  endif()

  if(EMBR_HAL_BACKEND STREQUAL "espidf")
    # For ESP-IDF ota_0 builds, the .bin generated by esptool/CMake sits next to the ELF.
    set(esp_bin "${CMAKE_CURRENT_BINARY_DIR}/${target}.bin")
    add_custom_command(
      OUTPUT "${arg_OUTPUT}"
      COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${esp_bin}" "${body}"
      COMMAND "${arg_TOOL}" pack --in "${body}" --out "${arg_OUTPUT}"
              --version ${arg_VERSION} --board-id ${arg_BOARD_ID}
              --load-address ${load} ${sign}
      DEPENDS ${target} "${arg_TOOL}" ${arg_KEY}
      COMMENT "Packing ${target} into ${name}"
      VERBATIM
    )
  else()
    add_custom_command(
      OUTPUT "${arg_OUTPUT}"
      COMMAND "${CMAKE_OBJCOPY}" -O binary "$<TARGET_FILE:${target}>" "${body}"
      COMMAND "${arg_TOOL}" pack --in "${body}" --out "${arg_OUTPUT}"
              --version ${arg_VERSION} --board-id ${arg_BOARD_ID}
              --load-address ${load} ${sign}
      DEPENDS ${target} "${arg_TOOL}" ${arg_KEY}
      COMMENT "Packing ${target} into ${name}"
      VERBATIM
    )
  endif()
  add_custom_target(${target}_package ALL DEPENDS "${arg_OUTPUT}")

  if(DEFINED arg_UF2_OUTPUT AND EMBR_HAL_BACKEND STREQUAL "rp2350" AND COMMAND pico_add_extra_outputs)
    pico_add_extra_outputs(${target})
    get_filename_component(_embr_uf2_dir "${arg_UF2_OUTPUT}" DIRECTORY)
    add_custom_command(
      TARGET ${target} POST_BUILD
      COMMAND "${CMAKE_COMMAND}" -E make_directory "${_embr_uf2_dir}"
      COMMAND "${CMAKE_COMMAND}" -E copy_if_different
              "$<TARGET_FILE_DIR:${target}>/$<TARGET_FILE_BASE_NAME:${target}>.uf2"
              "${arg_UF2_OUTPUT}"
      COMMENT "Copying ${target}.uf2 to ${arg_UF2_OUTPUT}"
      VERBATIM
    )
  endif()
endfunction()
