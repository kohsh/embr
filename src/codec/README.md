# Codec

**Component** (C11, host and firmware; `embr::codec`). Byte stuffing,
checksums and framing for serial links: COBS (`cobs.h`), CRC-16/CCITT-FALSE
(`crc16.h`) and the frame layer on both (`frame.h`). No OS, no HAL, no
allocation.

A frame is COBS(packet || CRC-16, little-endian) followed by a 0x00
delimiter. The decoder works in a buffer the caller sizes with
`EMBR_FRAME_MAX_ENCODED_SIZE(largest packet)`, decodes in place, and drops
and counts corrupt, short and oversize frames; the stream recovers at the
next delimiter. What a packet holds is the caller's protocol.

Used by [Embr Boot Protocol](../boot/protocol/README.md). Tests:
`tests/` (ctest label `codec`).

API: [`embr_codec`](https://kohsh.github.io/embr/group__embr__codec.html).
