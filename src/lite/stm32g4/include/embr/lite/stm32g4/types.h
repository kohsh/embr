/**
 * @file types.h
 * @ingroup embr_lite_stm32g4
 * @brief What a board tells the STM32G4 lite HAL: pins, clocks, the button,
 *        the USB port and the panel, each as a plain constant.
 *
 * The lite HAL has no pin, clock or peripheral of its own: the caller passes
 * each module its board's part (usually from one BSP constant), so moving
 * to another STM32G4 board is a new BSP, not a new port.
 *
 * @defgroup embr_lite_stm32g4 Lite HAL: STM32G4 (C11 firmware)
 * @brief A small HAL on the STM32G4 registers through CMSIS, for code that
 *        must stay small and self-contained (a bootloader): no ST HAL, no
 *        USB stack, no RTOS, no registered callbacks.
 */
#pragma once

/* ==== System Includes ===================================================== */
#include <stm32g4xx.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/**
 * @brief GPIO port numbers for #embrLitePin_t::port.
 * @since lite_stm32g4 1.0.0
 */
#define EMBR_LITE_PORT_A 0U
/** @since lite_stm32g4 1.0.0 */
#define EMBR_LITE_PORT_B 1U
/** @since lite_stm32g4 1.0.0 */
#define EMBR_LITE_PORT_C 2U
/** @since lite_stm32g4 1.0.0 */
#define EMBR_LITE_PORT_D 3U
/** @since lite_stm32g4 1.0.0 */
#define EMBR_LITE_PORT_E 4U
/** @since lite_stm32g4 1.0.0 */
#define EMBR_LITE_PORT_F 5U
/** @since lite_stm32g4 1.0.0 */
#define EMBR_LITE_PORT_G 6U

/* ==== Types =============================================================== */

/** @brief One GPIO pin. @since lite_stm32g4 1.0.0 */
typedef struct embrLiteG4Pin
{
    /** @brief The port, #EMBR_LITE_PORT_A to #EMBR_LITE_PORT_G. */
    uint8_t port;
    /** @brief The pin, 0-15. */
    uint8_t pin;
} embrLitePin_t;

/**
 * @brief The clock tree for update mode, from the HSE crystal through the
 *        PLL (RM0440 §7.2): SYSCLK = HSE / M * N / R, with optional HSI48 +
 *        CRS for 48 MHz USB.
 * @since lite_stm32g4 1.0.0
 */
typedef struct embrLiteG4Clock
{
    /** @brief PLLM, 1-16. */
    uint8_t pllM;
    /** @brief PLLN, 8-127. */
    uint8_t pllN;
    /** @brief PLLR: 2, 4, 6 or 8. */
    uint8_t pllR;
    /** @brief APB1 divider: 1, 2, 4, 8 or 16. */
    uint8_t apb1Div;
    /** @brief APB2 divider: 1, 2, 4, 8 or 16. */
    uint8_t apb2Div;
    /** @brief Flash wait states for SYSCLK (RM0440 table 12). */
    uint8_t flashLatency;
    /** @brief True to enable Range 1 Boost mode (> 150 MHz). */
    bool bRange1Boost;
    /** @brief True to enable HSI48 + CRS for the 48 MHz USB clock. */
    bool bUseHsi48Usb;
    /** @brief The resulting SYSCLK, for the 1 ms tick. */
    uint32_t sysclkHz;
} embrLiteClock_t;

/**
 * @brief The update button: held at reset, or pressed to accept an image.
 * @since lite_stm32g4 1.0.0
 */
typedef struct embrLiteG4Button
{
    /** @brief Its pin. */
    embrLitePin_t pin;
    /** @brief True if pressed reads low (the pin is then pulled up), false
     *         if pressed reads high (pulled down). */
    bool bActiveLow;
} embrLiteButton_t;

/** @brief The USB FS device port. @since lite_stm32g4 1.0.0 */
typedef struct embrLiteG4Usb
{
    /** @brief D- (PA11 on the G474). */
    embrLitePin_t dm;
    /** @brief D+ (PA12 on the G474). */
    embrLitePin_t dp;
    /** @brief The USB_LP interrupt's priority. */
    uint8_t irqPriority;
} embrLiteUsb_t;

/** @brief An ST7789 panel on SPI, written by DMA + DMAMUX1. @since lite_stm32g4 1.0.0 */
typedef struct embrLiteG4Lcd
{
    /** @brief The SPI peripheral (SPI1-SPI3). */
    SPI_TypeDef *pSpi;
    /** @brief The SPI baud-rate prescaler field, 0-7 (PCLK / 2^(br+1)). */
    uint8_t spiBaudRate;
    /** @brief SPI clock. */
    embrLitePin_t sck;
    /** @brief SPI data out. */
    embrLitePin_t mosi;
    /** @brief Their alternate function. */
    uint8_t af;
    /** @brief Chip select, active low. */
    embrLitePin_t cs;
    /** @brief Data (high) or command (low). */
    embrLitePin_t dc;
    /** @brief Reset, active low. */
    embrLitePin_t rst;
    /** @brief Backlight, on when high. */
    embrLitePin_t backlight;
    /** @brief The DMA channel wired to the SPI's TX request. */
    DMA_Channel_TypeDef *pDmaChannel;
    /** @brief The DMAMUX1 request ID for SPI TX (e.g. 11 for SPI1_TX). */
    uint8_t dmamuxReqId;
    /** @brief The panel's MADCTL (orientation), e.g. 0xA0 for landscape. */
    uint8_t madctl;
    /** @brief Width in pixels, in that orientation. */
    uint16_t width;
    /** @brief Height in pixels, in that orientation. */
    uint16_t height;
} embrLiteLcd_t;

#ifdef __cplusplus
}
#endif
