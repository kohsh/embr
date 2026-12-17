# Embr Link: byte streams between a host program and a device (EMBR_WITH_LINK).
# Host only, on Standalone Asio.
#
# - transport: ITransport, TCP (client, server, a listener for many clients)
#   and an in-memory pair for tests
# - serial: serial ports (listing, watching, picking a product's port by its
#   USB identity), a serial ITransport and the 1200-baud touch

# ==== Dependencies (FetchContent / find_package) ==============================

embr_fetch_asio()
find_package(Threads REQUIRED)

# ==== Subdirectories ==========================================================

add_subdirectory(transport)
add_subdirectory(serial)
if(EMBR_BUILD_TESTS)
  add_subdirectory(tests)
endif()
