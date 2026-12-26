include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# Targets:
# - embr_link_transport (`embr::link_transport`): the ITransport byte-stream
#   interface, TCP transports on Standalone Asio (client, server, and a
#   listener that hands out one transport per client) and InMemoryTransport,
#   a connected pair for tests. Host only.

# ==== Sources =================================================================

set(embr_link_transport_sources
  InMemoryTransport.cpp
  TcpBind.h
  TcpClientTransport.cpp
  TcpConnectionTransport.cpp
  TcpConnectionTransport.h
  TcpListener.cpp
  TcpServerTransport.cpp
  TcpStreamSession.cpp
  TcpStreamSession.h
  include/embr/link/transport/ITransport.h
  include/embr/link/transport/InMemoryTransport.h
  include/embr/link/transport/TcpClientTransport.h
  include/embr/link/transport/TcpListener.h
  include/embr/link/transport/TcpServerTransport.h
)

if (WIN32)
  list(APPEND embr_link_transport_sources TcpBind_windows.cpp)
else()
  list(APPEND embr_link_transport_sources TcpBind_posix.cpp)
endif()

# ==== Target Definition =======================================================

add_library(embr_link_transport STATIC ${embr_link_transport_sources})
add_library(embr::link_transport ALIAS embr_link_transport)

# ==== Include Directories =====================================================

target_include_directories(embr_link_transport
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(embr_link_transport
  PRIVATE asio_standalone
  PRIVATE Threads::Threads
)

# ==== Compile Features & Options ==============================================

target_compile_features(embr_link_transport PUBLIC cxx_std_20)
embr_enable_strict_cxx_warnings(embr_link_transport)
