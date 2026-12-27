/**
 * @file wait.h
 * @brief What semaphores, events, queues and streams have inside. Not for use by itself.
 * @addtogroup embr_os
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/os/mutex.h>

/* ==== Types =============================================================== */

/** @brief Embr's own business: the tasks that wait. @since os 2.0.0 */
typedef struct embrOsWaitListHead
{
    void *pFirst;
} embrOsWaitListHead_t;

/** @} */ /* end of embr_os */
