/**
 * @file st7789.h
 * @brief Portable ST7789VW 320x240 SPI+DMA display driver with LVGL-ready flush
 *        API.
 *
 * Decoupled from MCU peripherals via @ref embr_hal and OS synchronization
 * via @ref embr_os. All hardware handles (SPI, CS, DC, RST) and the
 * optional DMA completion semaphore are injected into `embrDrvSt7789Dev_t` at
 * initialization time.
 *
 * @defgroup embr_drv_st7789 Driver: ST7789 Display (C11)
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/drv/st7789/display_types.h>
#include <embr/hal/gpio.h>
#include <embr/hal/spi.h>
#include <embr/os/legacy.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/**
 * @brief Configuration passed to `embrDrvSt7789Init()`.
 * @since drv_st7789 1.0.0
 */
typedef struct embrDrvSt7789Config
{
    /** @brief Hardware SPI + DMA config (used when `spi.pOps == NULL`). */
    const embrHalSpiConfig_t *pSpiCfg;
    /** @brief Hardware CS GPIO config (used when `cs.pOps == NULL`). */
    const embrHalGpioConfig_t *pCsCfg;
    /** @brief Hardware DC GPIO config (used when `dc.pOps == NULL`). */
    const embrHalGpioConfig_t *pDcCfg;
    /** @brief Hardware RST GPIO config (used when `rst.pOps == NULL`). */
    const embrHalGpioConfig_t *pRstCfg;
    /** @brief Optional pre-bound SPI interface (for host mocks). */
    embrHalSpi_t spi;
    /** @brief Optional pre-bound CS GPIO interface (for host mocks). */
    embrHalGpio_t cs;
    /** @brief Optional pre-bound DC GPIO interface (for host mocks). */
    embrHalGpio_t dc;
    /** @brief Optional pre-bound RST GPIO interface (for host mocks). */
    embrHalGpio_t rst;
    /** @brief OS delay and semaphore operations. */
    embrOs_t os;
    /**
     * @brief Optional pre-created binary semaphore (NULL -> created via OS).
     */
    embrOsSem_t *pDmaDoneSem;
    /** @brief Required panel orientation (no default; 0 is rejected). */
    embrDrvDisplayOrientation_t orientation;
    /** @brief Required pixel format (no default; 0 is rejected). */
    embrDrvDisplayPixelFormat_t pixelFormat;
} embrDrvSt7789Config_t;

/**
 * @brief Per-instance ST7789VW display device owning its SPI + GPIO HAL
 *        objects.
 * @since drv_st7789 1.0.0
 */
typedef struct embrDrvSt7789Dev
{
    /** @brief Owned SPI + TX DMA HAL object. */
    embrHalSpiObj_t spi;
    /** @brief Owned chip-select GPIO HAL object. */
    embrHalGpioObj_t cs;
    /** @brief Owned data/command GPIO HAL object. */
    embrHalGpioObj_t dc;
    /** @brief Owned reset GPIO HAL object. */
    embrHalGpioObj_t rst;
    embrOs_t         os;
    embrOsSem_t     *pDmaDoneSem;
    /** @brief MADCTL byte derived from the configured orientation. */
    uint8_t madctl;
    /** @brief COLMOD byte derived from the configured pixel format. */
    uint8_t       colmod;
    volatile bool bDmaBusy;
    bool          bInitialized;
} embrDrvSt7789Dev_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Initializes an ST7789VW display instance and executes the panel
 *        startup sequence.
 * @param pDev Display device instance pointer.
 * @param pCfg Hardware/OS bindings and panel orientation/pixel-format
 *             configuration.
 * @return true on success; false if @p pCfg is NULL, a binding fails, or
 *         `orientation` / `pixelFormat` is not a supported enum value.
 * @since drv_st7789 1.0.0
 */
bool
embrDrvSt7789Init(embrDrvSt7789Dev_t *pDev, const embrDrvSt7789Config_t *pCfg);

/**
 * @brief Asynchronously flushes an RGB565 pixel rectangle over SPI DMA
 *        (LVGL-compatible boundary).
 *
 * Waits for any in-flight DMA strip transfer before starting the new rectangle,
 * then launches SPI DMA and returns immediately so the CPU can render the next
 * ping-pong strip.
 *
 * @note Byte-swaps @p pPixels in-place into big-endian SPI wire order.
 * @since drv_st7789 1.0.0
 */
void embrDrvSt7789FlushRect(
    embrDrvSt7789Dev_t *pDev,
    uint16_t            x0,
    uint16_t            y0,
    uint16_t            x1,
    uint16_t            y1,
    uint16_t           *pPixels
);

/**
 * @brief Blocks until any in-flight SPI DMA transfer has completed and CS is
 *        released.
 * @since drv_st7789 1.0.0
 */
void embrDrvSt7789WaitIdle(embrDrvSt7789Dev_t *pDev);

/**
 * @brief Callback invoked from SPI DMA TX-complete ISR for the given display
 *        instance.
 * @since drv_st7789 1.0.0
 */
void embrDrvSt7789OnTxCpltIsr(embrDrvSt7789Dev_t *pDev);

/**
 * @brief Dispatches the owned SPI peripheral interrupt for @p pDev.
 * @since drv_st7789 1.0.0
 */
void embrDrvSt7789SpiIrqHandler(embrDrvSt7789Dev_t *pDev);

/**
 * @brief Dispatches the owned SPI TX DMA interrupt for @p pDev.
 * @since drv_st7789 1.0.0
 */
void embrDrvSt7789DmaTxIrqHandler(embrDrvSt7789Dev_t *pDev);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_drv_st7789 */
