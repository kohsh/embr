/**
 * @file main.c
 * @brief Keeps data in the last sector of the flash: erases it, writes it, reads
 *        it back, and tries what must not work.
 */

/* ==== Library Includes ==================================================== */
#include <embr/example/example.h>
#include <embr/hal/flash.h>

/* ==== Standard Library Includes =========================================== */
#include <string.h>

/* ==== Constants =========================================================== */

#define DATA_BYTES 512U /**< Whole units on every chip. */

/* ==== Static Variables ==================================================== */

static embrHalFlashObj_t s_flash;
static uint8_t           s_data[DATA_BYTES];
static uint8_t           s_back[DATA_BYTES];

/* ==== Forward Declarations ================================================ */

static bool s_isErased(uint32_t offset, uint32_t len);

/* ==== Function Implementations ============================================ */

int
main
(
    void
)
{
    embrExampleInit("flash");

    // All of it, to find the last sector; then only that one.
    const embrHalFlashConfig_t all = {0};
    embrHalFlashInfo_t         info;
    embrHalFlashSector_t       last;
    embrExampleRequire(embrHalFlashCreate(&s_flash, &all), "no flash");
    const embrHalFlash_t *pFlash = &s_flash.iface;
    (void)embrHalFlashGetInfo(pFlash, &info);
    (void)embrHalFlashGetSector(pFlash, info.sizeBytes - 1U, &last);
    embrExamplePrintValue("flash bytes", info.sizeBytes);
    embrExamplePrintValue("programmed at once", info.programBytes);
    embrExamplePrintValue("last sector at", last.offset);
    embrExamplePrintValue("last sector bytes", last.sizeBytes);
    const embrHalFlashConfig_t region = {
        .start     = last.offset,
        .sizeBytes = last.sizeBytes,
    };
    embrExampleRequire(embrHalFlashCreate(&s_flash, &region), "no region");

    embrExampleRequire(
        embrHalFlashErase(pFlash, 0U, last.sizeBytes) == EMBR_HAL_OK, "erase"
    );
    embrExampleRequire(s_isErased(0U, last.sizeBytes), "not all ones");

    for (uint32_t i = 0U; i < DATA_BYTES; ++i)
    {
        s_data[i] = (uint8_t)((i * 7U) ^ (i >> 8U));
    }
    // At both ends of the sector.
    const uint32_t end = last.sizeBytes - DATA_BYTES;
    embrExampleRequire(
        embrHalFlashProgram(pFlash, 0U, s_data, DATA_BYTES) == EMBR_HAL_OK &&
            embrHalFlashProgram(pFlash, end, s_data, DATA_BYTES) == EMBR_HAL_OK,
        "program"
    );
    (void)embrHalFlashRead(pFlash, 0U, s_back, DATA_BYTES);
    embrExampleRequire(memcmp(s_data, s_back, DATA_BYTES) == 0, "read back");
    (void)embrHalFlashRead(pFlash, end, s_back, DATA_BYTES);
    embrExampleRequire(memcmp(s_data, s_back, DATA_BYTES) == 0, "at the end");
    embrExampleRequire(
        s_isErased(DATA_BYTES, end - DATA_BYTES), "wrote somewhere else, too"
    );

    embrExampleRequire(
        embrHalFlashProgram(pFlash, end, s_data, 2U * DATA_BYTES) ==
            EMBR_HAL_INVALID,
        "wrote past the region"
    );
    embrExampleRequire(
        embrHalFlashProgram(pFlash, 1U, s_data, DATA_BYTES) == EMBR_HAL_INVALID,
        "wrote half a unit"
    );

    embrExampleRequire(
        embrHalFlashErase(pFlash, 0U, last.sizeBytes) == EMBR_HAL_OK &&
            s_isErased(0U, last.sizeBytes),
        "second erase"
    );
    embrExamplePass();
}

/* ==== Static Function Implementations ===================================== */

static bool
s_isErased
(
    uint32_t offset,
    uint32_t len
)
{
    for (uint32_t at = 0U; at < len; at += DATA_BYTES)
    {
        const uint32_t n = ((len - at) < DATA_BYTES) ? (len - at) : DATA_BYTES;
        (void)embrHalFlashRead(&s_flash.iface, offset + at, s_back, n);
        for (uint32_t i = 0U; i < n; ++i)
        {
            if (s_back[i] != 0xFFU)
            {
                return false;
            }
        }
    }
    return true;
}
