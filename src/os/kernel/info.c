/**
 * @file info.c
 * @brief `info.h` on FreeRTOS and ESP-IDF.
 */

/* ==== Application Includes ================================================ */
#include "port.h"

/* ==== Library Includes ==================================================== */
#include <embr/os/info.h>

/* ==== System Includes ===================================================== */
#if defined(ESP_PLATFORM)
#include <esp_heap_caps.h>
#endif

/* ==== Function Implementations ============================================ */

embrOsStatus_t
embrOsHeapInfo
(
    embrOsHeapInfo_t *pInfo
)
{
    if (pInfo == NULL)
    {
        return EMBR_OS_INVALID;
    }
    *pInfo = (embrOsHeapInfo_t){0};
#if defined(ESP_PLATFORM)
    pInfo->freeBytes = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_DEFAULT);
    pInfo->leastFreeBytes =
        (uint32_t)heap_caps_get_minimum_free_size(MALLOC_CAP_DEFAULT);
    pInfo->largestFreeBlock =
        (uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_DEFAULT);
    return EMBR_OS_OK;
#elif configSUPPORT_DYNAMIC_ALLOCATION == 1
    HeapStats_t stats;
    vPortGetHeapStats(&stats);
    pInfo->freeBytes        = (uint32_t)stats.xAvailableHeapSpaceInBytes;
    pInfo->leastFreeBytes   = (uint32_t)stats.xMinimumEverFreeBytesRemaining;
    pInfo->largestFreeBlock = (uint32_t)stats.xSizeOfLargestFreeBlockInBytes;
    return EMBR_OS_OK;
#else
    return EMBR_OS_UNSUPPORTED;
#endif
}

embrOsStatus_t
embrOsTaskStackLeft
(
    embrOsTaskRef_t task,
    uint32_t       *pBytes
)
{
    if (task == NULL || pBytes == NULL)
    {
        return EMBR_OS_INVALID;
    }
    *pBytes = (uint32_t)uxTaskGetStackHighWaterMark((TaskHandle_t)task) *
              (uint32_t)sizeof(StackType_t);
    return EMBR_OS_OK;
}
