/**
 * @file app_port.h
 * @brief The STM32F4 port of the app's side of the boot contract: flash word
 *        programming, the IWDG, reset and VTOR, at register level.
 *
 * @defgroup embr_boot_app_stm32f4 Boot App Port: STM32F4 (C11 firmware)
 * @brief embrBootAppPort_t for STM32F4 apps, on the lite HAL's register code.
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
 * @brief The STM32F4 port, for embrBootAppConfig_t::pPort.
 * @since boot_app_stm32f4 1.0.0
 */
const embrBootAppPort_t *embrBootAppStm32f4Port(void);

#ifdef __cplusplus
}
#endif
