/**
 * @file i2c_stub.c
 * @brief Host-build stub definitions for `embr::hal_backend` I2C factory and
 *        IRQ dispatch symbols.
 */

/* ==== Library Includes ==================================================== */
#include <embr/hal/i2c.h>

/* ==== Public Function Implementations ===================================== */

bool
embrHalI2cCreate
(
    embrHalI2cObj_t          *pObj,
    const embrHalI2cConfig_t *pCfg
)
{
    (void)pObj;
    (void)pCfg;
    return false;
}

void
embrHalI2cIrqHandler
(
    embrHalI2cObj_t *pObj
)
{
    (void)pObj;
}
