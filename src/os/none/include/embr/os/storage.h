/**
 * @file storage.h
 * @brief How much memory each OS object takes on a chip without an OS. The backend's sources check it.
 * @addtogroup embr_os
 * @{
 */
#pragma once

/* ==== Constants =========================================================== */

/** @brief Bytes in an embrOsTaskObj_t. @since os 2.0.0 */
#define EMBR_OS_TASK_STORAGE_SIZE (16U)
/** @brief Bytes in an embrOsMutexObj_t. @since os 2.0.0 */
#define EMBR_OS_MUTEX_STORAGE_SIZE (8U)
/** @brief Bytes in an embrOsSpinLock_t. @since os 2.0.0 */
#define EMBR_OS_SPINLOCK_STORAGE_SIZE (8U)

/** @} */ /* end of embr_os */
