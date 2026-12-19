# Embr Lite: STM32G4

**Component** (C11, firmware). A small HAL on the STM32G4's registers
through CMSIS: no ST HAL, no USB stack, no registered callbacks. It is for
code that must stay small and self-contained, such as a bootloader. It owns
no pin, clock or peripheral: the caller passes each function its part of the
board's wiring.

| Header | What it does | Configured by |
| :-- | :-- | :-- |
| `chip.h` | reset causes, unique ID, CRC unit, watchdog, option bytes, vector table, reset, jump to an image | nothing |
| `flash.h` | 64-bit double-word programming and asynchronous dual-bank 2 KB page erase | nothing |
| `clock.h` | SysTick polled at the reset clock; HSE + 170 MHz PLL + HSI48/CRS with a 1 ms tick | `embrLiteClock_t` |
| `button.h` | a button on a pin | `embrLiteButton_t` |
| `usb_cdc.h` | a CDC-ACM serial port on RM0440 §48 `USB_FS` + 1 KB PMA SRAM, served from `USB_LP_IRQHandler`, with the 1200-baud touch | `embrLiteUsb_t`, `embrLiteUsbIdentity_t` |
| `lcd.h` | an ST7789 panel over SPI, pixels by DMA + DMAMUX1, completion polled | `embrLiteLcd_t` |

`flash.h` has no policy: what may be written is the caller's to decide
(Embr Boot's port allows only the app slot).

Interrupt handlers are defined by name (`USB_LP_IRQHandler`,
`SysTick_Handler`), replacing the startup file's weak ones. The target also
adds `syscalls.c`, the newlib I/O stubs, to each executable that links it.

API: [`embr_lite_stm32g4`](https://kohsh.github.io/embr/group__embr__lite__stm32g4.html).
