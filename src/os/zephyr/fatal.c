/**
 * @file fatal.c
 * @brief embrOsOnFatal() on Zephyr, with CONFIG_EMBR_OS_FATAL.
 */

/* ==== Library Includes ==================================================== */
#include <embr/os/kernel.h>

/* ==== System Includes ===================================================== */
#include <zephyr/fatal.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log_ctrl.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Static Variables ==================================================== */

static embrOsFatalFn_t s_onFatal  = NULL;
static void           *s_pOnFatal = NULL;

/* ==== Forward Declarations ================================================ */

static const char *s_reason(unsigned int reason);

/* ==== Function Implementations ============================================ */

void
embrOsOnFatal
(
    embrOsFatalFn_t handler,
    void           *pCtx
)
{
    s_onFatal  = handler;
    s_pOnFatal = pCtx;
}

// NOLINTBEGIN(readability-identifier-naming)

void
k_sys_fatal_error_handler
(
    unsigned int           reason,
    const struct arch_esf *esf
)
{
    (void)esf;
    LOG_PANIC(); // What is still in the log comes out first
    if (s_onFatal != NULL)
    {
        // A fault is an interrupt itself, so there is no telling whether it was in another.
        const char *pTask = k_thread_name_get(k_current_get());
        s_onFatal(s_pOnFatal, s_reason(reason), pTask != NULL ? pTask : "");
    }
    k_fatal_halt(reason);
}

// NOLINTEND(readability-identifier-naming)

/* ==== Static Function Implementations ===================================== */

static const char *
s_reason
(
    unsigned int reason
)
{
    switch (reason)
    {
        case K_ERR_STACK_CHK_FAIL: return "stack overflow";
        case K_ERR_SPURIOUS_IRQ: return "interrupt without a handler";
        case K_ERR_KERNEL_OOPS: return "kernel oops";
        case K_ERR_KERNEL_PANIC: return "kernel panic";
        case K_ERR_CPU_EXCEPTION:
        default: return "exception";
    }
}
