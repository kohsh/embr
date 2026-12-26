/**
 * @file gpio_irq.c
 * @brief Pin interrupts on ESP-IDF's per-pin handlers (`gpio_install_isr_service()`),
 *        shared with whoever else uses them.
 */

/* ==== Application Includes ================================================ */
#include "../irq/chip.h"
#include "../irq/gpio_irq_check.h"
#include "../irq/irq_slot.h"
#include "intr_level.h"
#include "pin_route.h"

/* ==== Library Includes ==================================================== */
#include <embr/hal/atomic.h>

/* ==== System Includes ===================================================== */
#include <driver/gpio.h>
#include <esp_intr_alloc.h>

/* ==== Static Variables ==================================================== */

static embrHalIrqSlot_t s_slots[GPIO_NUM_MAX];
static volatile bool    s_bService = false;

/* ==== Forward Declarations ================================================ */

static gpio_int_type_t s_type(embrHalGpioEdge_t edge);
static bool            s_startService(uint32_t irqPrio);
static void            s_onPin(void *pArg);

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
    const gpio_num_t  pin   = embrHalEspIdfGpioPin(pObj);
    embrHalIrqSlot_t *pSlot = &s_slots[pin];
    if (!embrHalIrqSlotSet(
            pSlot, &embrHalChipIrqPort, pCfg->callback, pCfg->pCtx
        ))
    {
        return EMBR_HAL_BUSY;
    }

    if (!s_startService(pCfg->irqPrio) ||
        gpio_set_intr_type(pin, s_type(pCfg->edge)) != ESP_OK ||
        gpio_isr_handler_add(pin, s_onPin, pSlot) != ESP_OK)
    {
        embrHalIrqSlotClear(pSlot, &embrHalChipIrqPort);
        return EMBR_HAL_ERROR;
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
    const gpio_num_t pin = embrHalEspIdfGpioPin(pObj);
    if (s_slots[pin].callback == NULL)
    {
        return;
    }
    (void)gpio_isr_handler_remove(pin);
    embrHalIrqSlotClear(&s_slots[pin], &embrHalChipIrqPort);
}

void
embrHalGpioIrqHandler
(
    void
)
{
    // ESP-IDF's own handler calls s_onPin().
}

/* ==== Static Function Implementations ===================================== */

static gpio_int_type_t
s_type
(
    embrHalGpioEdge_t edge
)
{
    switch (edge)
    {
        case EMBR_HAL_GPIO_EDGE_RISING: return GPIO_INTR_POSEDGE;
        case EMBR_HAL_GPIO_EDGE_FALLING: return GPIO_INTR_NEGEDGE;
        case EMBR_HAL_GPIO_EDGE_BOTH:
        default: return GPIO_INTR_ANYEDGE;
    }
}

/** @brief Starts ESP-IDF's per-pin handlers, unless another pin or the program has. */
static bool
s_startService
(
    uint32_t irqPrio
)
{
    if (embrHalAtomicLoadBoolAcq(&s_bService))
    {
        return true;
    }
    const int       flags  = ESP_INTR_FLAG_LEVEL1
                             << (embrHalEspIdfIntrLevel(irqPrio) - 1);
    const esp_err_t result = gpio_install_isr_service(flags);
    // ESP_ERR_INVALID_STATE: it is there already.
    const bool bThere = result == ESP_OK || result == ESP_ERR_INVALID_STATE;
    embrHalAtomicStoreBoolRel(&s_bService, bThere);
    return bThere;
}

static void
s_onPin
(
    void *pArg
)
{
    embrHalIrqSlotRun((embrHalIrqSlot_t *)pArg, &embrHalChipIrqPort);
}
