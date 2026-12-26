# 25-Series SPI NOR Flash Driver

**Driver** (C11, host and firmware; `embr::drv_spi_nor`). Portable driver for
common 25-series SPI NOR flash devices up to 16 MB (24-bit addressing: Winbond
W25Q, Macronix MX25L, GigaDevice GD25Q, ISSI IS25LP, Micron N25Q).

- Identifies the chip from its JEDEC ID (`0x9F`) and derives its capacity.
- Reads arbitrary byte ranges (`0x03`), programs across 256-byte page
  boundaries (`0x02`), and erases 4 KB sectors (`0x20`) or 64 KB blocks
  (`0xD8`).
- Verifies the write-enable latch (`0x06` / `0x05`) before every write or
  erase, polls `WIP` with a timeout, and reports bus and status errors.
- Drives chip select through `embrHalGpio_t` and keeps zero global state.

API: `embr/drv/spi_nor/spi_nor.h` in `embr_drv_spi_nor`.
