# Moving to HAL 3.0

Embr 3.0 changed how a board describes its hardware. Code that uses drivers stays
as it is; the files that fill in configs change. VMX Deck's three board files lost
285 lines in the move.

## Pins

`embrHalGpioAfPin_t` and the port enum are gone. A pin is one value:

| Before | After |
| :-- | :-- |
| `.port = EMBR_HAL_GPIO_PORT_C, .pin = 13U` | `.pin = EMBR_HAL_STM32_PIN(C, 13)` |
| `{.port = EMBR_HAL_GPIO_PORT_A, .pin = 9U, .pull = ..., .speed = ..., .alternate = 7U}` | `EMBR_HAL_STM32_PIN_AF(A, 9, 7)` |
| `.port = EMBR_HAL_GPIO_PORT_FLAT, .pin = 25U` | `.pin = EMBR_HAL_PIN(25)` |

The backend picks a peripheral pin's pull and drive strength: UART and encoder
inputs are pulled up. The STM32 macros are in `<embr/hal/stm32/pin.h>`.
`embrHalGpioConfigureAf()` is gone: each peripheral sets up its own pins.

## SPI

| Before | After |
| :-- | :-- |
| `.prescaler = EMBR_HAL_SPI_PRESCALER_4` | `.maxHz = 24000000U`, the device's limit |
| always mode 0 | `.mode`, mode 0 if left out |
| `.dmaTx = {.bEnabled = true, .irqPrio = 7U}` | `.bDma = true, .irqPrio = 7U` |
| `.dmaTx.controller`, `.stream` and `.channel` (STM32) | `.pBackend = &dma`, an `embrHalStm32SpiDma_t` with the controller and the stream. The request follows from the SPI |

The bus never runs faster than `maxHz`. A divider that rounded the other way
before may give a different speed now.

## PWM

| Before | After |
| :-- | :-- |
| `.timerId`, `.channel` | `.unit`, `.channel` (the RP2350 takes both from the pin) |
| `.prescaler = 47U, .period = 99U` | `.frequencyHz = 20000U` |
| `embrHalPwmSetCompare(&pwm, 50U)` | `embrHalPwmSetDuty(&pwm, EMBR_HAL_PWM_DUTY_FULL / 2U)` |

`embrDrvBacklightConfig_t` has no `maxCompare` any more.

An emulator model that read the compare register needs the new scale: the timer
clock divided by the frequency, 4800 for 20 kHz at 96 MHz
(`EmbrPanelBridge.cs`, `backlightMax`).

## Encoders

| Before | After |
| :-- | :-- |
| `.timerId` | `.unit` |
| `.icFilter = 6U` | `.glitchNs = 250U` |

## The tick

`embrHalTimebaseConfig_t` calls its timer `.unit` too; it was `.timerId`.

## ESP32: task stacks

`embrOsTaskCreate()` takes words of 32 bits, but on the ESP32s it passed them on as
bytes: a task got a quarter of its stack. It gets all of it now
(`os_espidf` 2.0.0). Divide sizes that made up for this by four. `getTaskStackHwm`
had the same mistake, and reports a quarter of what it did.

## Sharing objects between tasks

`EMBR_HAL_THREAD_SAFE` gives each object a lock
([Where the HAL and the OS meet](../../src/os_hal/README.md)). It is off by default,
as before.

## Renode

The board files (`renode/boards/*.repl`) use more of Embr's models than before, so a
script that includes those one by one stops with `Could not resolve type`. Include Embr's
whole machine, then add what is wired to your board:

```
include @renode/models/EmbrSt7789.cs
include @renode/embr_stm32f411.resc
machine LoadPlatformDescription @my_panel.repl
```

`my_panel.repl` has no `using`, and an SPI needs no `DMASend`: Embr's asks the DMA itself.
