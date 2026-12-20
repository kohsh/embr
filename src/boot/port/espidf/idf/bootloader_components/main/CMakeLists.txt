# ESP-IDF's bootloader `main`, replaced: Embr Boot's boot decision (built by
# ESP-IDF's bootloader subproject; cmake/EmbrEspIdf.cmake passes
# EMBR_SOURCE_DIR, EMBR_MONOCYPHER_DIR and the product's
# EMBR_ESPIDF_BOOTLOADER_* through EXTRA_CMAKE_ARGS).

set(_embr "${EMBR_SOURCE_DIR}/src")
foreach(_v IN ITEMS SOURCES INCLUDE_DIRS DEFINITIONS)
  string(REPLACE "|" ";" EMBR_ESPIDF_BOOTLOADER_${_v} "${EMBR_ESPIDF_BOOTLOADER_${_v}}")
endforeach()
set(_idf_main "${IDF_PATH}/components/bootloader/subproject/main")

idf_component_register(
  SRCS
    bootloader_start.c
    ${_embr}/boot/port/espidf/hal.c
    ${_embr}/boot/port/espidf/platform.c
    ${_embr}/boot/core/bl_boot.c
    ${_embr}/boot/core/bl_slot.c
    ${_embr}/boot/contract/boot_contract.c
    ${_embr}/boot/image/crc32.c
    ${_embr}/boot/image/image_crypto.c
    ${_embr}/boot/image/image_header.c
    ${EMBR_MONOCYPHER_DIR}/src/monocypher.c
    ${EMBR_MONOCYPHER_DIR}/src/optional/monocypher-ed25519.c
    ${EMBR_ESPIDF_BOOTLOADER_SOURCES}
  INCLUDE_DIRS
    ${_embr}/boot/port/espidf/include
    ${_embr}/boot/core/include
    ${_embr}/boot/contract/include
    ${_embr}/boot/image/include
    ${_embr}/boot/protocol/include
    ${EMBR_MONOCYPHER_DIR}/src
    ${EMBR_MONOCYPHER_DIR}/src/optional
    ${EMBR_ESPIDF_BOOTLOADER_INCLUDE_DIRS}
  REQUIRES bootloader bootloader_support esp_hw_support esp_rom hal soc log spi_flash efuse
)

if(EMBR_ESPIDF_BOOTLOADER_DEFINITIONS)
  target_compile_definitions(${COMPONENT_LIB} PRIVATE ${EMBR_ESPIDF_BOOTLOADER_DEFINITIONS})
endif()
target_compile_options(${COMPONENT_LIB} PRIVATE -Os)

# ESP-IDF's own bootloader linker scripts (as its `main` component uses them).
idf_build_get_property(target IDF_TARGET)
if(CONFIG_ESP32P4_REV_MIN_300)
  set(scripts "${_idf_main}/ld/${target}/bootloader.rev3.ld")
else()
  set(scripts "${_idf_main}/ld/${target}/bootloader.ld")
endif()
list(APPEND scripts "${_idf_main}/ld/${target}/bootloader.rom.ld")
target_linker_script(${COMPONENT_LIB} INTERFACE "${scripts}")
