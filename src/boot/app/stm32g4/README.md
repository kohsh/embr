# Embr Boot App Port: STM32G4

**Port** (C11, firmware; `embr::boot_app_stm32g4`). The
[Embr Boot App](../README.md)'s platform for STM32G4 apps:
`embrBootAppStm32g4Port()` programs 8-byte double-words into flash, feeds the
IWDG and resets through the [STM32G4 lite HAL](../../../lite/stm32g4/README.md)'s
register code, and reads `VTOR`. It adds no interrupt handlers or state, so an
app on ST's HAL (`embr::hal_stm32g4`) links it too.

API: [`embr_boot_app_stm32g4`](https://kohsh.github.io/embr/group__embr__boot__app__stm32g4.html).
