include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# Targets:
# - embr_link_serial (`embr::link_serial`): serial ports for host programs:
#   enumerating them with their USB strings (IOKit, SetupAPI, sysfs), scoring
#   them against a product's USB identity, watching them come and go,
#   SerialTransport (an ITransport on Standalone Asio) and the 1200-baud
#   touch. Host only.

# ==== Sources =================================================================

set(embr_link_serial_sources
  SerialDiscovery.cpp
  SerialEnumerator.h
  SerialEnumeratorSysfs.cpp
  SerialEnumeratorSysfs.h
  SerialPortControl.h
  SerialPortWatcher.cpp
  SerialTouch.cpp
  SerialTransport.cpp
  include/embr/link/serial/SerialDiscovery.h
  include/embr/link/serial/SerialPortWatcher.h
  include/embr/link/serial/SerialTouch.h
  include/embr/link/serial/SerialTransport.h
)

# One enumerator and one port-control file per platform: no platform #if in
# shared sources.
if(WIN32)
  list(APPEND embr_link_serial_sources
    SerialEnumeratorSystem_windows.h
    SerialEnumerator_windows.cpp
    SerialPortControlSystem_windows.h
    SerialPortControl_windows.cpp
  )
  set(embr_link_serial_platform_libs setupapi)
elseif(APPLE)
  list(APPEND embr_link_serial_sources
    SerialEnumeratorSystem_macos.h
    SerialEnumerator_macos.cpp
    SerialPortControl_posix.cpp
  )
  set(embr_link_serial_platform_libs "-framework IOKit" "-framework CoreFoundation")
elseif(UNIX)
  list(APPEND embr_link_serial_sources
    SerialEnumerator_linux.cpp
    SerialPortControl_posix.cpp
  )
  set(embr_link_serial_platform_libs "")
else()
  message(FATAL_ERROR "embr::link_serial: no serial port backend for ${CMAKE_SYSTEM_NAME}")
endif()

# ==== Target Definition =======================================================

add_library(embr_link_serial STATIC ${embr_link_serial_sources})
add_library(embr::link_serial ALIAS embr_link_serial)

# ==== Include Directories =====================================================

target_include_directories(embr_link_serial
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(embr_link_serial
  PUBLIC embr::link_transport
  PRIVATE asio_standalone
  PRIVATE Threads::Threads
  PRIVATE ${embr_link_serial_platform_libs}
)

# ==== Compile Features & Options ==============================================

target_compile_features(embr_link_serial PUBLIC cxx_std_20)
embr_enable_strict_cxx_warnings(embr_link_serial)
