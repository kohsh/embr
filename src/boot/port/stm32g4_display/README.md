# Embr Boot Port: STM32G4 Display

**Component** (C11, firmware). A bootloader's status screen on an ST7789
panel through [Embr Lite: STM32G4](../../../lite/stm32g4/README.md)'s `lcd.h`:
a title, two lines, a progress bar, a notice and a footer, drawn in 16-row
bands with a 5x7 font.

A product opts in by linking `embr::boot_port_stm32g4_display` and giving
`embrBootPortHal()` a display function that words the core's
`embrBootView_t` as an `embrBootScreen_t` and draws it with
`embrBootDisplayDraw()`; the wording is the product's. One that doesn't links no
display code and keeps the 10 KB band buffer out of RAM. It costs about
3 KB of flash.

API: [`embr_boot_port_stm32g4_display`](https://kohsh.github.io/embr/group__embr__boot__port__stm32g4__display.html).
