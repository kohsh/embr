# Embr Boot App Port: STM32F4

**Port** (C11, firmware; `embr::boot_app_stm32f4`). The
[Embr Boot App](../README.md)'s platform for STM32F4 apps:
`embrBootAppStm32f4Port()` programs flash words, feeds the IWDG and resets
through the [lite HAL](../../../lite/stm32f4/README.md)'s register code, and
reads `VTOR`. It adds no interrupt handlers or state, so an app on ST's HAL
(`embr::hal_stm32f4`) links it too.

API: [`embr_boot_app_stm32f4`](https://kohsh.github.io/embr/group__embr__boot__app__stm32f4.html).
