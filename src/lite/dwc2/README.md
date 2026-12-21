# Lite DWC2 USB Driver

**Component** (C11, host and firmware; `embr::lite_dwc2`). Shared
register-level Synopsys DWC2 USB OTG device controller driver with zero global
state. It exposes two caller-owned interfaces over an instance's base
address (`embrLiteDwc2Config_t`) and optional platform hooks
(`embrLiteDwc2Platform_t`):

- `embrHalUsbPcdOps_t` adapter (`embrLiteDwc2PcdInit()`,
  `embrLiteDwc2PcdIrqHandler()`), storing its state inside an
  `embrHalUsbPcdObj_t` (used by [`embr::hal_espidf`](../../hal/espidf/README.md)
  on ESP32-P4 and ESP32-S3).
- Minimal CDC-ACM device transport (`embrLiteDwc2CdcStart()`,
  `embrLiteDwc2CdcRead()`, `embrLiteDwc2CdcWrite()`,
  `embrLiteDwc2CdcTakeTouch()`, `embrLiteDwc2CdcStop()`,
  `embrLiteDwc2CdcIrqHandler()`), used by bootloader ports such as
  [`embr::lite_stm32f4`](../stm32f4/README.md) and
  [`embr::boot_port_espidf`](../../boot/port/espidf/README.md).

API: [`embr_lite_dwc2`](https://kohsh.github.io/embr/group__embr__lite__dwc2.html).
