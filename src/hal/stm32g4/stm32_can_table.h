/**
 * @file stm32_can_table.h
 * @brief STM32G474 FDCAN instance table (RM0440 §44.3.3, Table 399).
 */

#pragma once

/* ==== Application Includes ================================================ */
#include "stm32_family.h"

/* ==== Standard Library Includes =========================================== */
#include <stdint.h>

/* ==== Types =============================================================== */

/** @brief One FDCAN peripheral, its fixed Message RAM base, and IT0 IRQ. */
typedef struct stm32FdcanInfo
{
    uint8_t               unit;
    FDCAN_GlobalTypeDef  *pInstance;
    uintptr_t             ramBase;
    IRQn_Type             it0Irqn;
} stm32FdcanInfo_t;

/* ==== Constants =========================================================== */

/** @brief Fixed Message RAM size per FDCAN instance on STM32G4 (0x350 bytes). */
#define STM32_FDCAN_RAM_STRIDE (0x350U)

/* clang-format off */
#define EMBR_HAL_STM32G4_FDCANS                                                \
    {0U, FDCAN1, (uintptr_t)SRAMCAN_BASE,                              FDCAN1_IT0_IRQn}, \
    {1U, FDCAN2, (uintptr_t)(SRAMCAN_BASE + STM32_FDCAN_RAM_STRIDE),   FDCAN2_IT0_IRQn}, \
    {2U, FDCAN3, (uintptr_t)(SRAMCAN_BASE + (2U * STM32_FDCAN_RAM_STRIDE)), FDCAN3_IT0_IRQn},
/* clang-format on */
