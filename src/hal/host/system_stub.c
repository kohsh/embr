/**
 * @file system_stub.c
 * @brief The tick on the host: real time. A test that needs its own time defines
 *        these functions itself.
 */

/* ==== Application Includes ================================================ */
#include <embr/hal/system.h>

/* ==== Standard Library Includes =========================================== */
#include <time.h>

/* ==== Public Function Implementations ===================================== */

uint32_t
embrHalSystemGetTickMs
(
    void
)
{
    struct timespec now = {0};
    (void)timespec_get(&now, TIME_UTC);
    return (uint32_t)(((uint64_t)now.tv_sec * 1000U) +
                      ((uint64_t)now.tv_nsec / 1000000U));
}

void
embrHalSystemDelayMs
(
    uint32_t ms
)
{
    const uint32_t start = embrHalSystemGetTickMs();
    while ((embrHalSystemGetTickMs() - start) < ms)
    {
    }
}
