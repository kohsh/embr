# Codec

**Component** (C11, host and firmware; `embr::codec`). Byte stuffing and
checksums for framed serial links: COBS (`cobs.h`) and CRC-16/CCITT-FALSE
(`crc16.h`). No OS, no HAL, no allocation.

Used by [Embr Boot Protocol](../boot/protocol/README.md). Tests:
`tests/` (ctest label `codec`).

API: [`embr_codec`](https://kohsh.github.io/embr/group__embr__codec.html).
