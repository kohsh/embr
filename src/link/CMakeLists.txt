# Embr Link: byte streams between a host program and a device, and the
# secure channel and pairing over them (EMBR_WITH_LINK).
#
# - channel (C11): the encrypted channel under a product's protocol; host and
#   WebAssembly (the only module an Emscripten build gets)
# - transport: ITransport, TCP (client, server, a listener for many clients)
#   and an in-memory pair for tests
# - serial: serial ports (listing, watching, picking a product's port by its
#   USB identity), a serial ITransport and the 1200-baud touch
# - pairing: pairing codes, paired clients' tokens and the host's key
# - secure: the secure channel's transports around any ITransport

# ==== Dependencies (FetchContent / find_package) ==============================

include(EmbrMonocypher)
embr_fetch_monocypher()

# ==== Subdirectories ==========================================================

embr_add_module(link_channel channel)
if(EMSCRIPTEN)
  return()
endif()

embr_fetch_asio()
find_package(Threads REQUIRED)

embr_add_module(link_transport transport)
embr_add_module(link_serial serial)
embr_add_module(link_pairing pairing)
embr_add_module(link_secure secure)
if(EMBR_BUILD_TESTS)
  add_subdirectory(tests)
  add_subdirectory(serial/tests)
endif()
if(EMBR_BUILD_TESTS OR EMBR_BUILD_FUZZERS)
  add_subdirectory(fuzz)
endif()
