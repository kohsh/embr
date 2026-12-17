# Embr Link

**Part** (C++20 and C11, host; `EMBR_WITH_LINK`). Byte streams between a
host program and a device, on Standalone Asio, and the secure channel and
pairing over them:

- [Link Transport](transport/README.md) (`embr::link_transport`): the
  `ITransport` interface, TCP (client, server, and a listener that hands out
  one transport per client) and an in-memory pair for tests.
- [Link Serial](serial/README.md) (`embr::link_serial`): serial ports:
  listing them with their USB strings, watching them come and go, picking a
  product's port by its USB identity, a serial `ITransport`, and the
  1200-baud touch.
- [Link Channel](channel/README.md) (`embr::link_channel`, C11): the
  encrypted channel under a product's protocol; it also builds for
  WebAssembly (the only module an Emscripten build gets).
- [Link Pairing](pairing/README.md) (`embr::link_pairing`): pairing codes,
  paired clients' access tokens and the host's key, in files the product
  names.
- [Link Secure](secure/README.md) (`embr::link_secure`): the channel's
  transports around any `ITransport`, for a host and its clients.

A product passes its own identity in: its USB strings (manufacturer,
product and serial number prefix, as its firmware advertises them) as a
`SerialMatchCriteria`, its channel protocol as an
`embrLinkChannelIdentity_t`, and its pairing files' tags. Nothing here knows
a product.
[Embr Boot Update](../boot/update/README.md) runs on these modules, so
`EMBR_WITH_BOOT` builds them too.

Their tests are in `tests/` (ctest labels `link_transport`, `link_serial`,
`link_pairing`, `link_secure`).
