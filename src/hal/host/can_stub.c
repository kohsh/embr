/**
 * @file can_stub.c
 * @brief Host-build stub for `embr/hal/can.h`.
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
