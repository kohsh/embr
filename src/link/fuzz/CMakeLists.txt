include(EmbrFuzz)

embr_add_fuzzer(f10_channel
  SOURCES f10_channel.cpp
  LIBS embr::link_channel
  CORPUS corpus/f10_channel
)

embr_add_fuzzer(f11_secure_transport
  SOURCES f11_secure_transport.cpp
  LIBS embr::link_secure embr::link_transport embr::link_pairing embr::link_channel
  CORPUS corpus/f11_secure_transport
)

embr_add_fuzzer(f12_pairing_files
  SOURCES f12_pairing_files.cpp
  LIBS embr::link_pairing
  CORPUS corpus/f12_pairing_files
)

embr_add_fuzzer(f13_pairing_store
  SOURCES f13_pairing_store.cpp
  LIBS embr::link_pairing
  CORPUS corpus/f13_pairing_store
)

embr_add_fuzzer(f21_port_choice
  SOURCES f21_port_choice.cpp
  LIBS embr::link_serial
  CORPUS corpus/f21_port_choice
)
