# ESP-IDF integration for EMBR_HAL_BACKEND=espidf (ESP32-P4 and ESP32-S3).
#
# ESP-IDF is used as a library (tools/cmake/idf.cmake + idf_build_process()),
# so Embr stays an ordinary CMake project and its targets link idf::<component>
# targets. The installation comes from IDF_PATH, $ENV{IDF_PATH}, or the
# repository-local .espidf/ (python/embr/workbench installs it there).
#
# Before project():  embr_configure_espidf_toolchain()
#   - IDF_TARGET (esp32p4 or esp32s3), the ESP-IDF toolchain file, the
#     toolchain's bin directory and ESP-IDF's Python environment, found under
#     IDF_TOOLS_PATH so no `export.sh` is needed.
# After project():   embr_init_espidf()
#   - idf_build_process() with Embr's sdkconfig defaults, the board's
#     (EMBR_ESPIDF_BOARD_SDKCONFIG), and a consumer's
#     (EMBR_ESPIDF_SDKCONFIG_DEFAULTS, a list); ESP-IDF headers become
#     SYSTEM includes so Embr's strict warnings stay on Embr's sources only.
#   - With EMBR_ESPIDF_EMBR_BOOTLOADER, ESP-IDF's 2nd-stage bootloader is
#     built with Embr Boot's boot decision (src/boot/port/espidf/idf).
# Per image:         embr_espidf_add_app(<target>)
#   - links the executable as an ESP-IDF app and writes <target>.bin with
#     esptool elf2image, using the sdkconfig's flash and revision settings.

include_guard(GLOBAL)

set(_EMBR_ESPIDF_CMAKE_DIR "${CMAKE_CURRENT_LIST_DIR}")

function(embr_resolve_espidf_path out_var)
  set(_resolved "")
  if(IDF_PATH AND EXISTS "${IDF_PATH}/tools/cmake/idf.cmake")
    set(_resolved "${IDF_PATH}")
  elseif(DEFINED ENV{IDF_PATH} AND NOT "$ENV{IDF_PATH}" STREQUAL ""
         AND EXISTS "$ENV{IDF_PATH}/tools/cmake/idf.cmake")
    set(_resolved "$ENV{IDF_PATH}")
  else()
    foreach(_cand IN ITEMS
      "${CMAKE_SOURCE_DIR}/.espidf/esp-idf"
      "${_EMBR_ESPIDF_CMAKE_DIR}/../.espidf/esp-idf"
    )
      if(EXISTS "${_cand}/tools/cmake/idf.cmake")
        get_filename_component(_resolved "${_cand}" ABSOLUTE)
        break()
      endif()
    endforeach()
  endif()
  if(_resolved)
    file(TO_CMAKE_PATH "${_resolved}" _resolved)
  endif()
  set(${out_var} "${_resolved}" PARENT_SCOPE)
endfunction()

# ESP-IDF's CMake predates Embr's strict CMake diagnostics (presets make
# developer and deprecation warnings errors): quiet them for ESP-IDF only.
# (No PUSH/POP: ESP-IDF's macros may return() out of the calling function;
# the previous actions are read back and restored instead.)
set(_EMBR_ESPIDF_QUIET_CATEGORIES AUTHOR DEPRECATED POLICY NON_TARGET_DIRECTIVE)
macro(_embr_espidf_quiet_push)
  if(COMMAND cmake_diagnostic)
    foreach(_c IN LISTS _EMBR_ESPIDF_QUIET_CATEGORIES)
      cmake_diagnostic(GET CMD_${_c} _embr_quiet_prev_${_c})
      cmake_diagnostic(SET CMD_${_c} IGNORE RECURSE)
    endforeach()
    if(CMAKE_VERSION VERSION_GREATER_EQUAL 4.5)
      cmake_diagnostic(GET CMD_STRICT _embr_quiet_prev_STRICT)
      cmake_diagnostic(SET CMD_STRICT IGNORE RECURSE)
    endif()
  endif()
  set(_embr_prev_warn_deprecated "${CMAKE_WARN_DEPRECATED}")
  set(CMAKE_WARN_DEPRECATED OFF)
  # The presets' -Werror=dev / -Werror=deprecated live in these cache entries.
  foreach(_v IN ITEMS CMAKE_SUPPRESS_DEVELOPER_ERRORS CMAKE_SUPPRESS_DEVELOPER_WARNINGS
                      CMAKE_ERROR_DEPRECATED CMAKE_WARN_DEPRECATED)
    if(DEFINED CACHE{${_v}})
      set(_embr_quiet_had_${_v} TRUE)
      set(_embr_quiet_cache_${_v} "$CACHE{${_v}}")
    else()
      set(_embr_quiet_had_${_v} FALSE)
    endif()
  endforeach()
  set(CMAKE_SUPPRESS_DEVELOPER_ERRORS TRUE CACHE INTERNAL "")
  set(CMAKE_SUPPRESS_DEVELOPER_WARNINGS TRUE CACHE INTERNAL "")
  set(CMAKE_ERROR_DEPRECATED FALSE CACHE INTERNAL "")
  set(CMAKE_WARN_DEPRECATED FALSE CACHE INTERNAL "")
endmacro()

macro(_embr_espidf_quiet_pop)
  if(COMMAND cmake_diagnostic)
    foreach(_c IN LISTS _EMBR_ESPIDF_QUIET_CATEGORIES)
      cmake_diagnostic(SET CMD_${_c} ${_embr_quiet_prev_${_c}})
    endforeach()
    if(CMAKE_VERSION VERSION_GREATER_EQUAL 4.5)
      cmake_diagnostic(SET CMD_STRICT ${_embr_quiet_prev_STRICT})
    endif()
  endif()
  foreach(_v IN ITEMS CMAKE_SUPPRESS_DEVELOPER_ERRORS CMAKE_SUPPRESS_DEVELOPER_WARNINGS
                      CMAKE_ERROR_DEPRECATED CMAKE_WARN_DEPRECATED)
    if(_embr_quiet_had_${_v})
      set(${_v} "${_embr_quiet_cache_${_v}}" CACHE INTERNAL "")
    else()
      unset(${_v} CACHE)
    endif()
  endforeach()
  set(CMAKE_WARN_DEPRECATED "${_embr_prev_warn_deprecated}")
endmacro()

macro(embr_configure_espidf_toolchain)
  if(NOT IDF_TARGET)
    if(DEFINED ENV{IDF_TARGET} AND NOT "$ENV{IDF_TARGET}" STREQUAL "")
      set(IDF_TARGET "$ENV{IDF_TARGET}" CACHE STRING "ESP-IDF target chip" FORCE)
    elseif(EMBR_ESP_TARGET)
      set(IDF_TARGET "${EMBR_ESP_TARGET}" CACHE STRING "ESP-IDF target chip" FORCE)
    else()
      set(IDF_TARGET "esp32p4" CACHE STRING "ESP-IDF target chip" FORCE)
    endif()
  endif()
  if(NOT IDF_TARGET MATCHES "^(esp32p4|esp32s3)$")
    message(FATAL_ERROR "IDF_TARGET for EMBR_HAL_BACKEND=espidf must be 'esp32p4' or 'esp32s3' (got '${IDF_TARGET}').")
  endif()
  set(EMBR_ESP_TARGET "${IDF_TARGET}" CACHE STRING "ESP-IDF target chip" FORCE)

  embr_resolve_espidf_path(_embr_idf_path)
  if(NOT _embr_idf_path)
    message(FATAL_ERROR
      "ESP-IDF not found. Set IDF_PATH or install ESP-IDF into .espidf/esp-idf "
      "(python3 embr.py, prerequisites)."
    )
  endif()
  set(IDF_PATH "${_embr_idf_path}" CACHE PATH "Path to ESP-IDF" FORCE)
  set(ENV{IDF_PATH} "${_embr_idf_path}")
  set(ENV{IDF_TARGET} "${IDF_TARGET}")
  if(NOT DEFINED ENV{IDF_TOOLS_PATH} OR "$ENV{IDF_TOOLS_PATH}" STREQUAL "")
    get_filename_component(_embr_idf_parent "${_embr_idf_path}" DIRECTORY)
    if(IS_DIRECTORY "${_embr_idf_parent}/tools")
      set(ENV{IDF_TOOLS_PATH} "${_embr_idf_parent}/tools")
    endif()
    unset(_embr_idf_parent)
  endif()
  set(EMBR_IDF_TOOLS_PATH "$ENV{IDF_TOOLS_PATH}" CACHE PATH "ESP-IDF tools directory")

  # The toolchain: on PATH (export.sh), else under IDF_TOOLS_PATH.
  if(IDF_TARGET STREQUAL "esp32s3")
    set(_embr_idf_gcc "xtensa-esp32s3-elf-gcc")
    set(_embr_idf_tool_glob "tools/xtensa-esp-elf/*/xtensa-esp-elf/bin")
  else()
    set(_embr_idf_gcc "riscv32-esp-elf-gcc")
    set(_embr_idf_tool_glob "tools/riscv32-esp-elf/*/riscv32-esp-elf/bin")
  endif()
  find_program(_embr_idf_gcc_path NAMES ${_embr_idf_gcc} NO_CACHE)
  if(NOT _embr_idf_gcc_path AND EMBR_IDF_TOOLS_PATH)
    file(GLOB _embr_idf_bins LIST_DIRECTORIES true "${EMBR_IDF_TOOLS_PATH}/${_embr_idf_tool_glob}")
    list(SORT _embr_idf_bins)
    list(REVERSE _embr_idf_bins)
    foreach(_bin IN LISTS _embr_idf_bins)
      if(EXISTS "${_bin}/${_embr_idf_gcc}")
        set(_embr_idf_gcc_path "${_bin}/${_embr_idf_gcc}")
        break()
      endif()
    endforeach()
    unset(_embr_idf_bins)
  endif()
  if(NOT _embr_idf_gcc_path)
    message(FATAL_ERROR
      "${_embr_idf_gcc} not found on PATH or under IDF_TOOLS_PATH ('${EMBR_IDF_TOOLS_PATH}'). "
      "Install the ESP-IDF tools (idf_tools.py install).")
  endif()
  get_filename_component(EMBR_IDF_TOOLCHAIN_BIN "${_embr_idf_gcc_path}" DIRECTORY CACHE)
  list(APPEND CMAKE_PROGRAM_PATH "${EMBR_IDF_TOOLCHAIN_BIN}")
  unset(_embr_idf_gcc_path)

  # ESP-IDF's Python environment (its build scripts need its packages).
  if(NOT PYTHON)
    file(GLOB _embr_idf_pys "${EMBR_IDF_TOOLS_PATH}/python_env/idf*_env/bin/python"
                            "${EMBR_IDF_TOOLS_PATH}/python_env/idf*_env/Scripts/python.exe")
    if(_embr_idf_pys)
      list(SORT _embr_idf_pys)
      list(REVERSE _embr_idf_pys)
      list(GET _embr_idf_pys 0 _embr_idf_py)
      set(PYTHON "${_embr_idf_py}" CACHE FILEPATH "ESP-IDF Python")
      unset(_embr_idf_py)
    elseif(DEFINED ENV{IDF_PYTHON_ENV_PATH})
      # A venv keeps its Python in Scripts/ on Windows, in bin/ elsewhere.
      file(TO_CMAKE_PATH "$ENV{IDF_PYTHON_ENV_PATH}" _embr_idf_env)
      if(CMAKE_HOST_WIN32)
        set(_embr_idf_py "${_embr_idf_env}/Scripts/python.exe")
      else()
        set(_embr_idf_py "${_embr_idf_env}/bin/python")
      endif()
      if(NOT EXISTS "${_embr_idf_py}")
        message(FATAL_ERROR
          "ESP-IDF's Python environment '${_embr_idf_env}' has no ${_embr_idf_py}. "
          "Run idf_tools.py install-python-env to make it again.")
      endif()
      set(PYTHON "${_embr_idf_py}" CACHE FILEPATH "ESP-IDF Python")
      unset(_embr_idf_py)
      unset(_embr_idf_env)
    else()
      message(FATAL_ERROR
        "ESP-IDF's Python environment not found under '${EMBR_IDF_TOOLS_PATH}/python_env'. "
        "Run idf_tools.py install-python-env to make it.")
    endif()
    unset(_embr_idf_pys)
  endif()

  # ESP-IDF's toolchain file for IDF_TARGET, then its build system.
  set(_embr_had_suppress_dev FALSE)
  if(DEFINED CMAKE_SUPPRESS_DEVELOPER_WARNINGS)
    set(_embr_had_suppress_dev TRUE)
    set(_embr_prev_suppress_dev "${CMAKE_SUPPRESS_DEVELOPER_WARNINGS}")
  endif()
  set(CMAKE_SUPPRESS_DEVELOPER_WARNINGS TRUE)
  set(CMAKE_TOOLCHAIN_FILE "${IDF_PATH}/tools/cmake/toolchain-${IDF_TARGET}.cmake")
  # ESP-IDF's Python tools refuse an MSYS environment (MSYSTEM, set by Git
  # Bash on Windows) though the toolchain is native; idf.cmake's own use of
  # it is for Windows hosts, which CMAKE_HOST_WIN32 covers anyway.
  unset(ENV{MSYSTEM})
  include("${IDF_PATH}/tools/cmake/idf.cmake")
  if(_embr_had_suppress_dev)
    set(CMAKE_SUPPRESS_DEVELOPER_WARNINGS "${_embr_prev_suppress_dev}")
    unset(_embr_prev_suppress_dev)
  else()
    unset(CMAKE_SUPPRESS_DEVELOPER_WARNINGS)
  endif()
  unset(_embr_had_suppress_dev)
  unset(_embr_idf_tool_glob)
  unset(_embr_idf_gcc)
  unset(_embr_idf_path)

  set(_embr_languages_fw C CXX ASM)
endmacro()

option(EMBR_ESPIDF_EMBR_BOOTLOADER
  "Build ESP-IDF's 2nd-stage bootloader with Embr Boot's boot decision" ON)
set(EMBR_ESPIDF_BOARD_SDKCONFIG "" CACHE FILEPATH "The board's sdkconfig defaults")
set(EMBR_ESPIDF_SDKCONFIG_DEFAULTS "" CACHE STRING "More sdkconfig defaults files (a list), applied last")
option(EMBR_ESPIDF_AUTO_SLEEP "Configure ESP-IDF for embrOsHalPowerStart() (cmake/espidf/sdkconfig.power)" OFF)
set(EMBR_ESPIDF_PARTITIONS_CSV "" CACHE FILEPATH "The partition table (CSV)")
# The product's part of Embr Boot's 2nd-stage bootloader: the definition of
# embrBootEspidfConfigure() (embr/boot/port/espidf/bootloader.h) and what it
# needs.
set(EMBR_ESPIDF_BOOTLOADER_SOURCES "" CACHE STRING "Sources compiled into the 2nd-stage bootloader (a list)")
set(EMBR_ESPIDF_BOOTLOADER_INCLUDE_DIRS "" CACHE STRING "Include directories for those sources (a list)")
set(EMBR_ESPIDF_BOOTLOADER_DEFINITIONS "" CACHE STRING "Compile definitions for the 2nd-stage bootloader (a list)")

set(EMBR_ESPIDF_COMPONENTS "" CACHE STRING "More ESP-IDF components for the build (a list)")

# _embr_espidf_components(<out>)
#   The components Embr's modules and apps link, without the drivers of
#   peripherals and the update parts that the modules in EMBR_MODULES don't use.
function(_embr_espidf_components out)
  include(EmbrModule)
  embr_select_modules("${_EMBR_ESPIDF_CMAKE_DIR}/../src")
  # Not in the cache: a build folder must not keep an older Embr's list.
  set(_list
    freertos esp_system esp_hw_support esp_timer esp_pm esp_common log newlib
    esp_driver_gpio esp_driver_ledc esp_driver_pcnt esp_driver_spi esp_driver_uart esp_mm usb
    spi_flash esp_partition app_update efuse bootloader_support
    bootloader partition_table esptool_py
  )
  embr_module_selected(_boot "boot_.*")
  foreach(_pair pwm=esp_driver_ledc quad_timer=esp_driver_pcnt spi=esp_driver_spi uart=esp_driver_uart usb_pcd=usb)
    string(REPLACE "=" ";" _pair "${_pair}")
    list(GET _pair 0 _peripheral)
    list(GET _pair 1 _component)
    embr_hal_has(_has ${_peripheral})
    if(_component STREQUAL "usb" AND _boot)
      set(_has TRUE)  # Embr Boot has its own USB port
    endif()
    if(NOT _has)
      list(REMOVE_ITEM _list ${_component})
    endif()
  endforeach()
  if(NOT _boot)
    list(REMOVE_ITEM _list app_update esp_partition efuse)
    embr_hal_has(_rng rng)
    if(NOT _rng)
      list(REMOVE_ITEM _list bootloader_support)
    endif()
  endif()
  list(APPEND _list ${EMBR_ESPIDF_COMPONENTS})
  list(REMOVE_DUPLICATES _list)
  set(${out} ${_list} PARENT_SCOPE)
endfunction()

function(_embr_espidf_process)
  _embr_espidf_components(_components)
  set(_defaults "${_EMBR_ESPIDF_CMAKE_DIR}/espidf/sdkconfig.defaults")
  if(EMBR_ESPIDF_BOARD_SDKCONFIG)
    list(APPEND _defaults "${EMBR_ESPIDF_BOARD_SDKCONFIG}")
  endif()
  if(EMBR_ESPIDF_AUTO_SLEEP)
    list(APPEND _defaults "${_EMBR_ESPIDF_CMAKE_DIR}/espidf/sdkconfig.power")
  endif()
  # Paths only known at configure time.
  set(_gen "${CMAKE_BINARY_DIR}/embr_sdkconfig.defaults")
  set(_text "")
  if(EMBR_ESPIDF_PARTITIONS_CSV)
    string(APPEND _text
      "CONFIG_PARTITION_TABLE_CUSTOM=y\n"
      "CONFIG_PARTITION_TABLE_CUSTOM_FILENAME=\"${EMBR_ESPIDF_PARTITIONS_CSV}\"\n")
  endif()
  # One slot for the application, one for embr::os's signals.
  string(APPEND _text "CONFIG_FREERTOS_TASK_NOTIFICATION_ARRAY_ENTRIES=2\n")
  if(EMBR_OS_TICK_HZ)
    string(APPEND _text "CONFIG_FREERTOS_HZ=${EMBR_OS_TICK_HZ}\n")
  endif()
  if(EMBR_OS_CPU_STATS)
    string(APPEND _text
      "CONFIG_FREERTOS_GENERATE_RUN_TIME_STATS=y\n"
      "CONFIG_FREERTOS_RUN_TIME_COUNTER_TYPE_U64=y\n")
  endif()
  file(WRITE "${_gen}" "${_text}")
  list(APPEND _defaults "${_gen}")
  foreach(_d IN LISTS EMBR_ESPIDF_SDKCONFIG_DEFAULTS)
    list(APPEND _defaults "${_d}")
  endforeach()

  # ESP-IDF only reads the defaults when there is no sdkconfig yet. Changed ones, after an
  # update of Embr for example, would go unnoticed in a build directory that exists.
  set(_digest "")
  foreach(_d IN LISTS _defaults)
    file(SHA256 "${_d}" _one)
    string(APPEND _digest "${_one}\n")
  endforeach()
  set(_digest_file "${CMAKE_BINARY_DIR}/embr_sdkconfig.sha256")
  set(_old_digest "")
  if(EXISTS "${_digest_file}")
    file(READ "${_digest_file}" _old_digest)
  endif()
  if(NOT _digest STREQUAL _old_digest)
    if(EXISTS "${CMAKE_BINARY_DIR}/sdkconfig")
      message(STATUS "Embr: the sdkconfig defaults have changed; making sdkconfig anew")
      file(REMOVE "${CMAKE_BINARY_DIR}/sdkconfig")
    endif()
    file(WRITE "${_digest_file}" "${_digest}")
  endif()

  # The bootloader subproject finds its component overrides in
  # ${PROJECT_SOURCE_DIR}/bootloader_components, and its compilers through
  # CMAKE_PROGRAM_PATH (no PATH change at build time needed).
  if(EMBR_ESPIDF_EMBR_BOOTLOADER)
    set(PROJECT_SOURCE_DIR "${_EMBR_ESPIDF_CMAKE_DIR}/../src/boot/port/espidf/idf")
  else()
    set(PROJECT_SOURCE_DIR "${CMAKE_BINARY_DIR}/embr_no_bootloader_components")
  endif()
  get_filename_component(PROJECT_SOURCE_DIR "${PROJECT_SOURCE_DIR}" ABSOLUTE)
  set(_extra
    "-DCMAKE_PROGRAM_PATH=${EMBR_IDF_TOOLCHAIN_BIN}"
    "-DEMBR_SOURCE_DIR=${_EMBR_ESPIDF_CMAKE_DIR}/.."
    "-DEMBR_MONOCYPHER_DIR=${monocypher_SOURCE_DIR}"
  )
  # ExternalProject splits its arguments at ';': lists travel joined by '|'.
  foreach(_v IN ITEMS SOURCES INCLUDE_DIRS DEFINITIONS)
    string(REPLACE ";" "|" _joined "${EMBR_ESPIDF_BOOTLOADER_${_v}}")
    list(APPEND _extra "-DEMBR_ESPIDF_BOOTLOADER_${_v}=${_joined}")
  endforeach()
  if(EMBR_ESPIDF_EMBR_BOOTLOADER AND NOT EMBR_ESPIDF_BOOTLOADER_SOURCES)
    message(FATAL_ERROR "EMBR_ESPIDF_EMBR_BOOTLOADER needs EMBR_ESPIDF_BOOTLOADER_SOURCES "
      "(the product's embrBootEspidfConfigure()), or turn it off for ESP-IDF's own bootloader")
  endif()
  idf_build_set_property(EXTRA_CMAKE_ARGS "${_extra}")

  set(CMAKE_SUPPRESS_DEVELOPER_WARNINGS TRUE)
  _embr_espidf_quiet_push()
  idf_build_process(${IDF_TARGET}
    COMPONENTS ${_components}
    SDKCONFIG "${CMAKE_BINARY_DIR}/sdkconfig"
    SDKCONFIG_DEFAULTS ${_defaults}
    BUILD_DIR "${CMAKE_BINARY_DIR}"
  )
  _embr_espidf_quiet_pop()

  # ESP-IDF applies its global definitions (ESP_PLATFORM, IDF_VER, ...) only
  # to its own components; give Embr's targets the same, as its headers
  # expect (Xtensa's portYIELD_FROM_ISR needs ESP_PLATFORM's trace hooks).
  idf_build_get_property(_idf_defs COMPILE_DEFINITIONS)
  set_property(DIRECTORY "${CMAKE_SOURCE_DIR}" APPEND PROPERTY COMPILE_DEFINITIONS ${_idf_defs})

  # ESP-IDF's headers are not Embr's: compile them as system headers.
  # BUILD_COMPONENT_TARGETS names the component records (___idf_<name>);
  # each one's COMPONENT_LIB is the library consumers link.
  idf_build_get_property(_components BUILD_COMPONENTS)
  foreach(_component IN LISTS _components)
    idf_component_get_property(_lib ${_component} COMPONENT_LIB)
    if(_lib AND TARGET ${_lib})
      set_target_properties(${_lib} PROPERTIES SYSTEM TRUE)
    endif()
  endforeach()
endfunction()

macro(embr_init_espidf)
  include(EmbrWarnings)
  include(EmbrMonocypher)
  embr_fetch_monocypher()
  _embr_espidf_process()
  cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL _embr_espidf_anchor)
  idf_build_get_config(EMBR_ESPIDF_FLASHMODE CONFIG_ESPTOOLPY_FLASHMODE)
  idf_build_get_config(EMBR_ESPIDF_FLASHFREQ CONFIG_ESPTOOLPY_FLASHFREQ)
  idf_build_get_config(EMBR_ESPIDF_FLASHSIZE CONFIG_ESPTOOLPY_FLASHSIZE)
  idf_build_get_config(EMBR_ESPIDF_REV_MIN CONFIG_ESP_REV_MIN_FULL)
  idf_build_get_config(EMBR_ESPIDF_REV_MAX CONFIG_ESP_REV_MAX_FULL)
endmacro()

# embr_espidf_add_app(<target>)
#   Makes <target> (an executable) an ESP-IDF app: ESP-IDF's link options and
#   startup, and <target>.bin from esptool elf2image next to the ELF.
function(embr_espidf_add_app target)
  target_link_libraries(${target} PRIVATE idf::freertos idf::esp_system idf::newlib)
  idf_build_get_property(_link_options LINK_OPTIONS)
  set_property(TARGET ${target} APPEND PROPERTY LINK_OPTIONS "${_link_options}")
  idf_build_get_property(_link_depends __LINK_DEPENDS)
  set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS "${_link_depends}")
  add_dependencies(${target} __idf_build_target)
  set_target_properties(${target} PROPERTIES SUFFIX ".elf")
  target_link_options(${target}
    PRIVATE
      "-Wl,-Map=$<TARGET_FILE_DIR:${target}>/${target}.map"
      # ESP-IDF's own linker scripts put IRAM's code and data in one segment.
      -Wl,--no-warn-rwx-segments
  )

  idf_build_get_property(_python PYTHON)
  set(_bin "$<TARGET_FILE_DIR:${target}>/${target}.bin")
  add_custom_command(TARGET ${target} POST_BUILD
    COMMAND ${_python} "${IDF_PATH}/components/esptool_py/esptool/esptool.py"
            --chip ${IDF_TARGET} elf2image
            --flash_mode ${EMBR_ESPIDF_FLASHMODE} --flash_freq ${EMBR_ESPIDF_FLASHFREQ}
            --flash_size ${EMBR_ESPIDF_FLASHSIZE} --elf-sha256-offset 0xb0
            --min-rev-full ${EMBR_ESPIDF_REV_MIN} --max-rev-full ${EMBR_ESPIDF_REV_MAX}
            -o "${_bin}" "$<TARGET_FILE:${target}>"
    COMMENT "Generating ${target}.bin"
    VERBATIM
  )
endfunction()

# embr_espidf_add_flash_image(<target> FLASH_SIZE <n>MB BOOTLOADER_OFFSET <address>)
#   <target>-full.bin, a whole flash for a new chip or for Renode: ESP-IDF's 2nd-stage
#   bootloader, the partition table (at 0x10000) and the app (at 0x20000).
function(embr_espidf_add_flash_image target)
  cmake_parse_arguments(PARSE_ARGV 1 arg "" "FLASH_SIZE;BOOTLOADER_OFFSET" "")
  set(_image "${CMAKE_CURRENT_BINARY_DIR}/${target}-full.bin")
  idf_build_get_property(_python PYTHON)
  add_custom_command(
    OUTPUT "${_image}"
    COMMAND ${_python} "${IDF_PATH}/components/esptool_py/esptool/esptool.py"
            --chip ${IDF_TARGET} merge_bin --fill-flash-size ${arg_FLASH_SIZE} -o "${_image}"
            ${arg_BOOTLOADER_OFFSET} "${CMAKE_BINARY_DIR}/bootloader/bootloader.bin"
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

# _embr_espidf_anchor()
#   Deferred to the end of the top directory: ESP-IDF's own build steps
#   (esptool_py's app.bin) name one executable, and generation fails when it
#   lives in a subdirectory. A minimal app in the top directory is that
#   executable; Embr's apps each make their own .bin (embr_espidf_add_app).
function(_embr_espidf_anchor)
  set(_src "${CMAKE_BINARY_DIR}/embr_espidf_anchor.c")
  file(WRITE "${_src}" "void app_main(void);\nvoid app_main(void)\n{\n}\n")
  add_executable(embr_espidf_anchor "${_src}")
  embr_espidf_add_app(embr_espidf_anchor)
  idf_build_set_property(EXECUTABLE embr_espidf_anchor)
  idf_build_set_property(EXECUTABLE_NAME embr_espidf_anchor)
  idf_build_set_property(EXECUTABLE_DIR "${CMAKE_BINARY_DIR}")
endfunction()

macro(embr_espidf_configure_warnings)
  # ESP-IDF components keep their own flags; Embr's targets add Embr's.
endmacro()
