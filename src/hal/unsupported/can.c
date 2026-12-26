/**
 * @file can.c
 * @brief Shared fallback for chips without a CAN controller.
 */

/* ==== Library Includes ==================================================== */
#include <embr/hal/can.h>

/* ==== Public Function Implementations ===================================== */

bool
embrHalCanCreate
(
    embrHalCanObj_t          *pObj,
    const embrHalCanConfig_t *pCfg
)
{
    (void)pObj;
    (void)pCfg;
    return false;
}

void
embrHalCanIrqHandler
(
    embrHalCanObj_t *pObj
)
{
    (void)pObj;
}
