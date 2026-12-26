/**
 * @file gpio_irq.c
 * @brief Pin interrupts through IO_IRQ_BANK0, which each core has for itself.
 *        Shared with the SDK's other users of it (`irq_add_shared_handler()`).
 */

/* ==== Application Includes ================================================ */
#include "../irq/chip.h"
#include "../irq/gpio_irq_check.h"
#include "../irq/irq_slot.h"
#include "pin_route.h"

/* ==== Library Includes ==================================================== */
#include <hardware/gpio.h>
#include <hardware/irq.h>
#include <hardware/structs/io_bank0.h>

/* ==== Constants =========================================================== */

#define CORES 2U

/* ==== Static Variables ==================================================== */

static embrHalIrqSlot_t s_slots[NUM_BANK0_GPIOS];
static bool             s_bHandler = false;
static bool             s_bCoreOn[CORES];

/* ==== Forward Declarations ================================================ */

static io_bank0_irq_ctrl_hw_t *s_control(uint32_t core);
static uint32_t                s_events(embrHalGpioEdge_t edge);
static void                    s_onBank(void);

/* ==== Function Implementations ============================================ */

embrHalStatus_t
embrHalGpioIrqEnable
(
    embrHalGpioObj_t             *pObj,
    const embrHalGpioIrqConfig_t *pCfg
)
{
    if (!embrHalGpioIrqConfigIsValid(pObj, pCfg))
    {
        return EMBR_HAL_INVALID;
    }
    const uint32_t pin = embrHalRp2350GpioPin(pObj);
    if (!embrHalIrqSlotSet(
            &s_slots[pin], &embrHalChipIrqPort, pCfg->callback, pCfg->pCtx
        ))
    {
        return EMBR_HAL_BUSY;
    }

    const uint32_t state  = embrHalChipLock();
    const uint32_t core   = embrHalChipCore();
    const bool     bFirst = !s_bCoreOn[core];
    if (!s_bHandler)
    {
        // With the lock held: the other core must not enable the interrupt before.
        irq_add_shared_handler(
            IO_IRQ_BANK0, s_onBank,
            PICO_SHARED_IRQ_HANDLER_DEFAULT_ORDER_PRIORITY
        );
    }
    s_bHandler      = true;
    s_bCoreOn[core] = true;
    embrHalChipUnlock(state);

    // What came before doesn't count: this clears it, then enables on this core.
    gpio_set_irq_enabled(pin, s_events(pCfg->edge), true);
    if (bFirst)
    {
        irq_set_priority(IO_IRQ_BANK0, (uint8_t)(pCfg->irqPrio << 4U));
        irq_set_enabled(IO_IRQ_BANK0, true);
    }
    return EMBR_HAL_OK;
}

void
embrHalGpioIrqDisable
(
    embrHalGpioObj_t *pObj
)
{
    if (pObj == NULL || pObj->iface.pCtx == NULL)
    {
        return;
    }
    const uint32_t pin = embrHalRp2350GpioPin(pObj);
    if (s_slots[pin].callback == NULL)
    {
        return;
    }
    for (uint32_t core = 0U; core < CORES; ++core) // Whichever enabled it
    {
        hw_clear_bits(
            &s_control(core)->inte[pin / 8U], s_events(EMBR_HAL_GPIO_EDGE_BOTH)
                                                  << (4U * (pin % 8U))
        );
    }
    embrHalIrqSlotClear(&s_slots[pin], &embrHalChipIrqPort);
}

void
embrHalGpioIrqHandler
(
    void
)
{
    // The SDK's vector table calls s_onBank() itself.
}

/* ==== Static Function Implementations ===================================== */

static io_bank0_irq_ctrl_hw_t *
s_control
(
    uint32_t core
)
{
    return core == 0U ? &io_bank0_hw->proc0_irq_ctrl
                      : &io_bank0_hw->proc1_irq_ctrl;
}

static uint32_t
s_events
(
    embrHalGpioEdge_t edge
)
{
    uint32_t events = 0U;
    if (((uint32_t)edge & (uint32_t)EMBR_HAL_GPIO_EDGE_RISING) != 0U)
    {
        events |= GPIO_IRQ_EDGE_RISE;
    }
    if (((uint32_t)edge & (uint32_t)EMBR_HAL_GPIO_EDGE_FALLING) != 0U)
    {
        events |= GPIO_IRQ_EDGE_FALL;
    }
    return events;
}

static void
s_onBank
(
    void
)
{
    const io_bank0_irq_ctrl_hw_t *pControl = s_control(embrHalChipCore());
    for (uint32_t pin = 0U; pin < NUM_BANK0_GPIOS; ++pin)
    {
        const uint32_t events =
            (pControl->ints[pin / 8U] >> (4U * (pin % 8U))) & 0xFU;
        // A pin without a slot is some other handler's.
        if (events != 0U && s_slots[pin].callback != NULL)
        {
            gpio_acknowledge_irq(
                pin, events
            ); // First: the next change counts again
            embrHalIrqSlotRun(&s_slots[pin], &embrHalChipIrqPort);
        }
    }
}
