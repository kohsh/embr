/**
 * @file info.h
 * @brief What the tasks do, and how much memory is left: of the kernel's heap, and of each stack.
 * @addtogroup embr_os
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/os/status.h>
#include <embr/os/task.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/** @brief An embrOsTaskInfo_t::cpuPermille that the kernel doesn't measure. @since os 2.1.0 */
#define EMBR_OS_CPU_UNKNOWN (UINT16_MAX)
/** @brief An embrOsTaskInfo_t::stackLeftBytes that the kernel can't tell. @since os 2.1.0 */
#define EMBR_OS_STACK_UNKNOWN (UINT32_MAX)
/** @brief An embrOsIdleInfo_t::asleepUs that the kernel can't tell. @since os 2.1.0 */
#define EMBR_OS_ASLEEP_UNKNOWN (UINT64_MAX)
/** @brief The longest name in an embrOsTaskInfo_t, with its end. @since os 2.1.0 */
#define EMBR_OS_TASK_NAME_SIZE (16U)

/* ==== Types =============================================================== */

/** @brief The kernel's heap, which embr::os itself doesn't use. @since os 2.0.0 */
typedef struct embrOsHeap
{
    uint32_t freeBytes;
    uint32_t leastFreeBytes;   /**< The least there has ever been. */
    uint32_t largestFreeBlock; /**< Less than #freeBytes in a heap in pieces. */
} embrOsHeapInfo_t;

/** @brief What a task does. @since os 2.1.0 */
typedef enum embrOsTaskState
{
    EMBR_OS_TASK_RUNNING = 0,
    EMBR_OS_TASK_READY, /**< It would run if nothing of a higher priority did. */
    EMBR_OS_TASK_WAITING, /**< For time, or for something to happen. */
    EMBR_OS_TASK_ENDED, /**< And not joined yet; or the kernel's own call has stopped it. */
} embrOsTaskState_t;

/** @brief One task, as embrOsTaskList() finds it. @since os 2.1.0 */
typedef struct embrOsTaskInfo
{
    embrOsTaskRef_t   task;
    char              name[EMBR_OS_TASK_NAME_SIZE];
    embrOsTaskState_t state;
    uint8_t priority; /**< It runs at now, which a mutex may have lifted. */
    /** Of one core's time, in thousandths, since the last call with this array; the first time
     *  since the start. #EMBR_OS_CPU_UNKNOWN if the kernel doesn't measure it. */
    uint16_t cpuPermille;
    uint32_t stackLeftBytes; /**< The least ever, or #EMBR_OS_STACK_UNKNOWN. */
    uint64_t ran;            /**< Embr's own, for the next call. */
    uint64_t asked;          /**< Embr's own, for the next call. */
} embrOsTaskInfo_t;

/** @brief What the cores do while no task has anything to do. @since os 2.1.0 */
typedef struct embrOsIdle
{
    /** How often an interrupt has ended such a wait, all cores together; on ESP-IDF, how often a
     *  core has begun one. Starts over at 2^32. */
    uint32_t wakeUps;
    /** How long they stood still, all cores together, without the interrupts that woke them; or
     *  #EMBR_OS_ASLEEP_UNKNOWN. Two idle cores get to two seconds in one. */
    uint64_t asleepUs;
} embrOsIdleInfo_t;

/** @brief What embrOsTaskList() needs for each task while it works. @since os 2.1.0 */
typedef struct embrOsTaskWork
{
    EMBR_OS_ALIGNED uint8_t storage[64];
} embrOsTaskWork_t;

/* ==== Public Function Declarations ======================================== */

/** @brief Asks for the heap's figures. From a task.
 *  @return #EMBR_OS_UNSUPPORTED, and all 0, if the kernel has no heap. @since os 2.0.0 */
embrOsStatus_t embrOsHeapInfo(embrOsHeapInfo_t *pInfo);

/** @brief The least that @p task has ever had left of its stack, in bytes. From a task.
 *  @return #EMBR_OS_UNSUPPORTED, and 0, on a kernel that can't tell. @since os 2.0.0 */
embrOsStatus_t embrOsTaskStackLeft(embrOsTaskRef_t task, uint32_t *pBytes);

/**
 * @brief How often and how long the idle task has stopped the core, since the start; on ESP-IDF
 *        since the first call. For a rate, take the difference between two calls. From a task.
 *
 * The clocks run meanwhile: a sleep of embrOsHalPowerStart()'s isn't in it. Nor is anything if
 * the program has an idle hook of its own.
 *
 * @return #EMBR_OS_UNSUPPORTED, and 0, on a kernel that is built without CPU statistics.
 * @since os 2.1.0
 */
embrOsStatus_t embrOsIdleInfo(embrOsIdleInfo_t *pInfo);

/**
 * @brief Lists all tasks, the kernel's own, too. From a task.
 *
 * For a look at a program while it is made: no other task runs meanwhile, for some ten
 * microseconds each.
 *
 * @code
 * static embrOsTaskInfo_t s_tasks[8];
 * static embrOsTaskWork_t s_work[8];
 * static size_t           s_count = 0U;
 * ...
 * if (embrOsTaskList(s_tasks, s_work, 8U, &s_count) == EMBR_OS_OK) { ... }
 * @endcode
 *
 * @param pTasks   What it finds, in no order. Keep it for the next call, which says how much
 *                 of the time each task has had since this one.
 * @param pWork    As many; only used during the call.
 * @param capacity How many there is room for.
 * @param pCount   In: what the last call has put there, 0 for the first. Out: how many tasks.
 * @return #EMBR_OS_NO_MEMORY, and 0 tasks, if there are more than @p capacity;
 *         #EMBR_OS_UNSUPPORTED, and 0 tasks, on a kernel that is built without the list.
 * @since os 2.1.0
 */
embrOsStatus_t embrOsTaskList(
    embrOsTaskInfo_t *pTasks,
    embrOsTaskWork_t *pWork,
    size_t            capacity,
    size_t           *pCount
);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_os */
