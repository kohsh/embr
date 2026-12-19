/**
 * @file app_port.h
 * @brief The RP2350 port of the app's side of the boot contract: SRAM-resident
 *        256-byte QSPI flash programming, watchdog refresh, software reset,
 *        and XIP slot base reporting.
 *
 * @defgroup embr_boot_app_rp2350 Boot App Port: RP2350 (C11 firmware)
 * @brief embrBootAppPort_t for RP2350 apps on Pico SDK `hardware_flash` and
 *        `hardware_watchdog`.
 */
#pragma once

/* ==== Application Includes ================================================ */

#include <embr/boot/app/boot_app.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Public Function Declarations ======================================== */

/**
 * @brief The RP2350 port, for embrBootAppConfig_t::pPort.
 * @since boot_app_rp2350 1.0.0
 */
const embrBootAppPort_t *embrBootAppRp2350Port(void);

#ifdef __cplusplus
}
#endif
