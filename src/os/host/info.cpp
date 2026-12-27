/**
 * @file info.cpp
 * @brief `info.h` on a computer, whose memory isn't the kernel's.
 */

/* ==== Library Includes ==================================================== */
#include <embr/os/info.h>

/* ==== Standard Library Includes =========================================== */
#include <cstdint>

/* ==== Function Implementations ============================================ */

embrOsStatus_t
embrOsHeapInfo
(
    embrOsHeapInfo_t *pInfo
)
{
    if (pInfo == nullptr)
    {
        return EMBR_OS_INVALID;
    }
    *pInfo = embrOsHeapInfo_t{};
    return EMBR_OS_UNSUPPORTED;
}

embrOsStatus_t
embrOsTaskStackLeft
(
    embrOsTaskRef_t task,
    std::uint32_t  *pBytes
)
{
    if (task == nullptr || pBytes == nullptr)
    {
        return EMBR_OS_INVALID;
    }
    *pBytes = 0U;
    return EMBR_OS_UNSUPPORTED;
}
