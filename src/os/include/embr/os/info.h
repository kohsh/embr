/**
 * @file info.h
 * @brief How much memory is left: of the kernel's heap, and of each stack.
 * @addtogroup embr_os
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/os/status.h>
#include <embr/os/task.h>

/* ==== Standard Library Includes =========================================== */
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/** @brief The kernel's heap, which embr::os itself doesn't use. @since os 2.0.0 */
typedef struct embrOsHeapInfo
{
    uint32_t freeBytes;
    uint32_t leastFreeBytes;   /**< The least there has ever been. */
    uint32_t largestFreeBlock; /**< Less than #freeBytes in a heap in pieces. */
} embrOsHeapInfo_t;

/* ==== Public Function Declarations ======================================== */

/** @brief Asks for the heap's figures. From a task.
 *  @return #EMBR_OS_UNSUPPORTED, and all 0, if the kernel has no heap. @since os 2.0.0 */
embrOsStatus_t embrOsHeapInfo(embrOsHeapInfo_t *pInfo);

/** @brief The least that @p task has ever had left of its stack, in bytes. From a task.
 *  @return #EMBR_OS_UNSUPPORTED, and 0, on a kernel that can't tell. @since os 2.0.0 */
embrOsStatus_t embrOsTaskStackLeft(embrOsTaskRef_t task, uint32_t *pBytes);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_os */
