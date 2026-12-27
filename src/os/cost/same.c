/**
 * @file same.c
 * @brief One small program, for `embr.py --run os-cost`: same.cpp is the same in C++, and has
 *        to come out as big.
 */

/* ==== Library Includes ==================================================== */
#include <embr/os/os.h>

/* ==== Static Variables ==================================================== */

typedef struct reading
{
    uint32_t number;
    uint32_t value;
} reading_t;

EMBR_OS_QUEUE_TYPE(
    readings,
    reading_t,
    4U
)

static readings_t        s_readings;
static embrOsMutexObj_t  s_mutex;
static embrOsSemaphore_t s_done;
static embrOsEvent_t     s_lamp;
static uint32_t          s_sum;

/* ==== Forward Declarations ================================================ */

void     costSetup(void);
bool     costSend(uint32_t value);
void     costReceive(void);
uint32_t costWait(void);

/* ==== Function Implementations ============================================ */

void
costSetup
(
    void
)
{
    (void)readingsInit(&s_readings);
    (void)embrOsMutexInit(&s_mutex, EMBR_OS_MUTEX_PLAIN);
    (void)embrOsSemaphoreInit(&s_done, 0U, 1U);
    (void)embrOsEventInit(&s_lamp);
}

bool
costSend
(
    uint32_t value
)
{
    const reading_t reading = {.number = value, .value = value};
    return readingsSend(&s_readings, &reading, 10U) == EMBR_OS_OK;
}

void
costReceive
(
    void
)
{
    reading_t reading;
    if (readingsReceive(&s_readings, &reading, EMBR_OS_WAIT_FOREVER) !=
        EMBR_OS_OK)
    {
        return;
    }
    if (embrOsMutexLock(&s_mutex, EMBR_OS_WAIT_FOREVER) != EMBR_OS_OK)
    {
        __builtin_trap();
    }
    s_sum += reading.value;
    (void)embrOsSemaphoreGive(&s_done);
    (void)embrOsMutexUnlock(&s_mutex);
}

uint32_t
costWait
(
    void
)
{
    uint32_t             seen   = 0U;
    const embrOsStatus_t status = embrOsEventWait(
        &s_lamp, 3U, EMBR_OS_EVENT_ANY | EMBR_OS_EVENT_CLEAR, &seen, 5U
    );
    return status == EMBR_OS_OK ? seen : 0U;
}
