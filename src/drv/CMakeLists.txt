# The drivers: one module each, on the HAL interface (and the OS interface
# where a driver waits or locks), with the HAL backend linked privately.
# Host and firmware; on the host they link the stub backend and test with
# fakes (tests/).

# embr_add_driver(<name> [OS] SOURCES <file>...)
#   Defines embr_drv_<name> (`embr::drv_<name>`) in the calling directory,
#   with its include/ folder public.
function(embr_add_driver name)
  cmake_parse_arguments(PARSE_ARGV 1 _drv "OS" "" "SOURCES")
  set(target embr_drv_${name})
  add_library(${target} STATIC ${_drv_SOURCES})
  add_library(embr::drv_${name} ALIAS ${target})
  target_include_directories(${target}
    PUBLIC
      ${CMAKE_CURRENT_SOURCE_DIR}/include
  )
  set(_drv_public_deps embr::hal)
  if(_drv_OS)
    list(APPEND _drv_public_deps embr::os)
  endif()
  target_link_libraries(${target}
    PUBLIC
      ${_drv_public_deps}
    PRIVATE
      embr::hal_backend
  )
  target_compile_features(${target} PUBLIC c_std_11)
  embr_enable_strict_c_warnings(${target})
endfunction()

foreach(_embr_drv backlight encoder led serial_uart serial_usb st7789)
  add_subdirectory(${_embr_drv})
endforeach()

if((EMBR_BUILD_TESTS OR EMBR_BUILD_FUZZERS) AND EMBR_TARGET STREQUAL "host")
  if(EMBR_BUILD_TESTS)
    add_subdirectory(tests)
  endif()
  add_subdirectory(fuzz)
endif()

# embr::drv: every driver, for a product that wants them all.
add_library(embr_drv INTERFACE)
add_library(embr::drv ALIAS embr_drv)
target_link_libraries(embr_drv
  INTERFACE
    embr::drv_backlight
    embr::drv_encoder
    embr::drv_led
    embr::drv_serial_uart
    embr::drv_serial_usb
    embr::drv_st7789
)
