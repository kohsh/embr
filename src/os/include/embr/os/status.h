/**
 * @file status.h
 * @brief How a call to the OS went.
 * @addtogroup embr_os
 * @{
 */
#pragma once

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Macros ============================================================== */

/** @brief On calls whose status mustn't be ignored: a lock may not be held. @since os 2.0.0 */
#if defined(__GNUC__) || defined(__clang__)
#define EMBR_OS_MUST_CHECK __attribute__((warn_unused_result))
#elif defined(_MSC_VER)
#define EMBR_OS_MUST_CHECK _Check_return_
#else
#define EMBR_OS_MUST_CHECK
#endif

/* ==== Types =============================================================== */

/** @brief How a call went. @since os 2.0.0 */
typedef enum embrOsStatus
{
    EMBR_OS_OK = 0,
    EMBR_OS_TIMEOUT, /**< It didn't happen in time. */
    EMBR_OS_FULL,    /**< No room, and it wasn't to wait. */
    EMBR_OS_EMPTY,   /**< Nothing there, and it wasn't to wait. */
    EMBR_OS_INVALID, /**< An argument that can't be right, or an object never set up. */
    EMBR_OS_CONTEXT, /**< Not from here: from an interrupt, or before the kernel runs. */
    EMBR_OS_NO_MEMORY,   /**< The memory given is too small. */
    EMBR_OS_UNSUPPORTED, /**< This kernel hasn't got it, or was built without. */
    EMBR_OS_DELETED, /**< The object went away, or the task was asked to stop. */
} embrOsStatus_t;

/* ==== Public Function Declarations ======================================== */

/** @brief "ok", "timeout" and so on, for a log. Never NULL. From anywhere. @since os 2.0.0 */
const char *embrOsStatusName(embrOsStatus_t status);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_os */
