# Embr Lite: STM32F4

**Component** (C11, firmware). A small HAL on the STM32F4's registers
through CMSIS: no ST HAL, no USB stack, no registered callbacks. It is for
code that must stay small and self-contained, such as a bootloader. It owns
no pin, clock or peripheral: the caller passes each function its part of the
board's wiring.

| Header | What it does | Configured by |
| :-- | :-- | :-- |
| `chip.h` | reset causes, unique ID, CRC unit, watchdog, option bytes, vector table, reset, jump to an image | nothing |
| `flash.h` | word programming and asynchronous sector erase, by address and sector number | nothing |
| `clock.h` | SysTick polled at the reset clock; HSE and PLL with a 1 ms tick | `embrLiteClock_t` |
| `button.h` | a button on a pin | `embrLiteButton_t` |
| `usb_cdc.h` | a CDC-ACM serial port on OTG_FS, served from its interrupt, with the 1200-baud touch | `embrLiteUsb_t`, `embrLiteUsbIdentity_t` |
| `lcd.h` | an ST7789 panel over SPI, pixels by DMA, completion polled | `embrLiteLcd_t` |

`flash.h` has no policy: what may be written is the caller's to decide
(Embr Boot's port allows only the app slot).

Interrupt handlers are defined by name (`OTG_FS_IRQHandler`,
`SysTick_Handler`), replacing the startup file's weak ones. The target also
adds `syscalls.c`, the newlib I/O stubs, to each executable that links it.

API: [`embr_lite_stm32f4`](https://kohsh.github.io/embr/group__embr__lite__stm32f4.html).
