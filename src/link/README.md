# Embr Link

**Part** (C++20, host; `EMBR_WITH_LINK`). Byte streams between a host
program and a device, on Standalone Asio:

- [Link Transport](transport/README.md) (`embr::link_transport`): the
  `ITransport` interface, TCP (client, server, and a listener that hands out
  one transport per client) and an in-memory pair for tests.
- [Link Serial](serial/README.md) (`embr::link_serial`): serial ports:
  listing them with their USB strings, watching them come and go, picking a
  product's port by its USB identity, a serial `ITransport`, and the
  1200-baud touch.

A product passes its own USB identity (manufacturer, product and serial
number prefix, the strings its firmware advertises) as a
`SerialMatchCriteria`; nothing here knows a product.
[Embr Boot Update](../boot/update/README.md) runs on these modules, so
`EMBR_WITH_BOOT` builds them too.

Their tests are in `tests/` (ctest labels `link_transport`, `link_serial`).
