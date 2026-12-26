/**
 * @file dac_stub.c
 * @brief Host-build stub for `embr/hal/dac.h`.
 */

/* ==== Library Includes ==================================================== */
#include <embr/hal/dac.h>

/* ==== Public Function Implementations ===================================== */

bool
embrHalDacCreate
(
    embrHalDacObj_t          *pObj,
    const embrHalDacConfig_t *pCfg
)
{
    (void)pObj;
    (void)pCfg;
    return false;
}

void
embrHalDacDmaIrqHandler
(
    embrHalDacObj_t *pObj
)
{
    (void)pObj;
}
