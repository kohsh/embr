/**
 * @file pins.h
 * @brief SPI pins, DMA streams, and IRQ glue for the `spi` example on each
 *        reference board.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/gpio.h>
#include <embr/hal/spi.h>

#if defined(EMBR_EXAMPLE_BOARD_STM32F411CE_BLACKPILL) ||                       \
    defined(EMBR_EXAMPLE_BOARD_STM32G474CE_WEACT)
#include <embr/hal/stm32/dma.h>
#include <embr/hal/stm32/pin.h>
#endif

/* ==== Board-Specific SPI Definitions ====================================== */

#if defined(EMBR_EXAMPLE_BOARD_STM32F411CE_BLACKPILL)

#define EXAMPLE_SPI_ID        EMBR_HAL_SPI_1
#define EXAMPLE_SPI_PIN_SCK   EMBR_HAL_STM32_PIN_AF(A, 5, 5)
#define EXAMPLE_SPI_PIN_MISO  EMBR_HAL_STM32_PIN_AF(A, 6, 5)
#define EXAMPLE_SPI_PIN_MOSI  EMBR_HAL_STM32_PIN_AF(A, 7, 5)
#define EXAMPLE_SPI_PIN_CS    EMBR_HAL_STM32_PIN(A, 4)
#define EXAMPLE_SPI_TX_IN_RAM 0

static const embrHalStm32SpiDma_t kExampleSpiDma = {
    .tx = {.controller = 2U, .stream = 3U},
    .rx = {.controller = 2U, .stream = 2U},
};
#define EXAMPLE_SPI_BACKEND (&kExampleSpiDma)

static embrHalSpiObj_t *s_pIrqSpi = NULL;

void SPI1_IRQHandler(void);
void DMA2_Stream2_IRQHandler(void);
void DMA2_Stream3_IRQHandler(void);

void
SPI1_IRQHandler(
    void
)
{
    embrHalSpiIrqHandler(s_pIrqSpi);
}

void
DMA2_Stream2_IRQHandler(
    void
)
{
    embrHalSpiDmaRxIrqHandler(s_pIrqSpi);
}

void
DMA2_Stream3_IRQHandler(
    void
)
{
    embrHalSpiDmaTxIrqHandler(s_pIrqSpi);
}

#elif defined(EMBR_EXAMPLE_BOARD_STM32G474CE_WEACT)

#define EXAMPLE_SPI_ID        EMBR_HAL_SPI_1
#define EXAMPLE_SPI_PIN_SCK   EMBR_HAL_STM32_PIN_AF(A, 5, 5)
#define EXAMPLE_SPI_PIN_MISO  EMBR_HAL_STM32_PIN_AF(A, 6, 5)
#define EXAMPLE_SPI_PIN_MOSI  EMBR_HAL_STM32_PIN_AF(A, 7, 5)
#define EXAMPLE_SPI_PIN_CS    EMBR_HAL_STM32_PIN(A, 4)
#define EXAMPLE_SPI_TX_IN_RAM 0

static const embrHalStm32SpiDma_t kExampleSpiDma = {
    .tx = {.controller = 1U, .stream = 1U},
    .rx = {.controller = 1U, .stream = 0U},
};
#define EXAMPLE_SPI_BACKEND   (&kExampleSpiDma)

static embrHalSpiObj_t *s_pIrqSpi = NULL;

void SPI1_IRQHandler(void);
void DMA1_Channel1_IRQHandler(void);
void DMA1_Channel2_IRQHandler(void);

void
SPI1_IRQHandler(
    void
)
{
    embrHalSpiIrqHandler(s_pIrqSpi);
}

void
DMA1_Channel1_IRQHandler(
    void
)
{
    embrHalSpiDmaRxIrqHandler(s_pIrqSpi);
}

void
DMA1_Channel2_IRQHandler(
    void
)
{
    embrHalSpiDmaTxIrqHandler(s_pIrqSpi);
}

#elif defined(EMBR_EXAMPLE_BOARD_RP2350_PICO2_ARM) ||                          \
    defined(EMBR_EXAMPLE_BOARD_RP2350_PICO2_RISCV)

#define EXAMPLE_SPI_ID        EMBR_HAL_SPI_0
#define EXAMPLE_SPI_PIN_MISO  EMBR_HAL_PIN(4U)
#define EXAMPLE_SPI_PIN_CS    EMBR_HAL_PIN(5U)
#define EXAMPLE_SPI_PIN_SCK   EMBR_HAL_PIN(6U)
#define EXAMPLE_SPI_PIN_MOSI  EMBR_HAL_PIN(7U)
#define EXAMPLE_SPI_BACKEND   NULL
#define EXAMPLE_SPI_TX_IN_RAM 0

static embrHalSpiObj_t *s_pIrqSpi = NULL;

#elif defined(EMBR_EXAMPLE_BOARD_ESP32P4_PICO)

#define EXAMPLE_SPI_ID        EMBR_HAL_SPI_2
#define EXAMPLE_SPI_PIN_MISO  EMBR_HAL_PIN(27U)
#define EXAMPLE_SPI_PIN_SCK   EMBR_HAL_PIN(28U)
#define EXAMPLE_SPI_PIN_MOSI  EMBR_HAL_PIN(29U)
#define EXAMPLE_SPI_PIN_CS    EMBR_HAL_PIN(30U)
#define EXAMPLE_SPI_BACKEND   NULL
#define EXAMPLE_SPI_TX_IN_RAM 1

static embrHalSpiObj_t *s_pIrqSpi = NULL;

#elif defined(EMBR_EXAMPLE_BOARD_ESP32S3_FEATHER)

#define EXAMPLE_SPI_ID        EMBR_HAL_SPI_2
#define EXAMPLE_SPI_PIN_CS    EMBR_HAL_PIN(10U)
#define EXAMPLE_SPI_PIN_MOSI  EMBR_HAL_PIN(11U)
#define EXAMPLE_SPI_PIN_SCK   EMBR_HAL_PIN(12U)
#define EXAMPLE_SPI_PIN_MISO  EMBR_HAL_PIN(14U)
#define EXAMPLE_SPI_BACKEND   NULL
#define EXAMPLE_SPI_TX_IN_RAM 1

static embrHalSpiObj_t *s_pIrqSpi = NULL;

#else
#error "unsupported board for spi example"
#endif
