/**
 * @file pins.h
 * @brief CAN controller, pins, and FD capability for each board that has CAN.
 */

#pragma once

#if defined(EMBR_EXAMPLE_BOARD_STM32G474CE_WEACT)
#include <embr/hal/stm32/pin.h>
#define CAN_UNIT         (0U)
#define CAN_PIN_TX       EMBR_HAL_STM32_PIN_AF(B, 9, 9)
#define CAN_PIN_RX       EMBR_HAL_STM32_PIN_AF(B, 8, 9)
#define CAN_BITRATE      (500000U)
#define CAN_DATA_BITRATE (2000000U)
#define CAN_HAS_FD       (1)
#define CAN_IRQ_HANDLER  FDCAN1_IT0_IRQHandler
#elif defined(EMBR_EXAMPLE_BOARD_ESP32P4_PICO)
#include <embr/hal/pin.h>
#define CAN_UNIT         (0U)
#define CAN_PIN_TX       EMBR_HAL_PIN(21)
#define CAN_PIN_RX       EMBR_HAL_PIN(22)
#define CAN_BITRATE      (500000U)
#define CAN_DATA_BITRATE (0U)
#define CAN_HAS_FD       (0)
#elif defined(EMBR_EXAMPLE_BOARD_ESP32S3_FEATHER)
#include <embr/hal/pin.h>
#define CAN_UNIT         (0U)
#define CAN_PIN_TX       EMBR_HAL_PIN(17)
#define CAN_PIN_RX       EMBR_HAL_PIN(18)
#define CAN_BITRATE      (500000U)
#define CAN_DATA_BITRATE (0U)
#define CAN_HAS_FD       (0)
#else
#error "CAN example has no pin map for this board"
#endif
