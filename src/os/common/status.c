/**
 * @file status.c
 * @brief The statuses' names, the same on every kernel.
 */

/* ==== Library Includes ==================================================== */
#include <embr/os/status.h>

/* ==== Function Implementations ============================================ */

const char *
embrOsStatusName
(
    embrOsStatus_t status
)
{
    switch (status)
    {
        case EMBR_OS_OK: return "ok";
        case EMBR_OS_TIMEOUT: return "timeout";
        case EMBR_OS_FULL: return "full";
        case EMBR_OS_EMPTY: return "empty";
        case EMBR_OS_INVALID: return "invalid";
        case EMBR_OS_CONTEXT: return "wrong context";
        case EMBR_OS_NO_MEMORY: return "no memory";
        case EMBR_OS_UNSUPPORTED: return "unsupported";
        case EMBR_OS_DELETED: return "deleted";
        default: return "unknown";
    }
}
