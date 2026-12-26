/**
 * @file stm32_gpio_irq.c
 * @brief Pin interrupts through EXTI: line n belongs to pin n of the one port that
 *        SYSCFG selects.
 */

/* ==== Application Includes ================================================ */
#include "../irq/chip.h"
#include "../irq/gpio_irq_check.h"
#include "../irq/irq_slot.h"
#include "stm32_family.h"
#include "stm32_pin.h"

/* ==== Constants =========================================================== */

#define LINES 16U

/* ==== Static Variables ==================================================== */

static embrHalIrqSlot_t s_slots[LINES];

/* ==== Forward Declarations ================================================ */

static IRQn_Type s_irqOfLine(uint32_t line);
static bool      s_isFirstOfIrq(uint32_t line);
static void      s_selectPort(uint32_t line, uint32_t port);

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
    uint32_t       port  = 0U;
    const uint32_t line  = embrHalStm32GpioLine(pObj, &port);
    const uint32_t mask  = 1UL << line;
    const uint32_t edges = (uint32_t)pCfg->edge;
    if (!embrHalIrqSlotSet(
            &s_slots[line], &embrHalChipIrqPort, pCfg->callback, pCfg->pCtx
        ))
    {
        return EMBR_HAL_BUSY;
    }

    __HAL_RCC_SYSCFG_CLK_ENABLE();
    const uint32_t state = embrHalChipLock();
    s_selectPort(line, port);
    MODIFY_REG(
        EMBR_HAL_STM32_EXTI_RISING, mask,
        (edges & (uint32_t)EMBR_HAL_GPIO_EDGE_RISING) != 0U ? mask : 0U
    );
    MODIFY_REG(
        EMBR_HAL_STM32_EXTI_FALLING, mask,
        (edges & (uint32_t)EMBR_HAL_GPIO_EDGE_FALLING) != 0U ? mask : 0U
    );
    EMBR_HAL_STM32_EXTI_PENDING = mask; // What came before doesn't count
    SET_BIT(EMBR_HAL_STM32_EXTI_MASK, mask);
    if (s_isFirstOfIrq(line))
    {
        HAL_NVIC_SetPriority(s_irqOfLine(line), pCfg->irqPrio, 0U);
        HAL_NVIC_EnableIRQ(s_irqOfLine(line));
    }
    embrHalChipUnlock(state);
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
    uint32_t       port  = 0U;
    const uint32_t line  = embrHalStm32GpioLine(pObj, &port);
    const uint32_t state = embrHalChipLock();
    // The line may be that of another port's pin.
    const uint32_t selected =
        (SYSCFG->EXTICR[line / 4U] >> ((line % 4U) * 4U)) & 0xFU;
    const bool bOurs = s_slots[line].callback != NULL && selected == port;
    if (bOurs)
    {
        CLEAR_BIT(EMBR_HAL_STM32_EXTI_MASK, 1UL << line);
        // A change just before leaves the handler with nothing to do and nobody to
        // clear this.
        EMBR_HAL_STM32_EXTI_PENDING = 1UL << line;
    }
    embrHalChipUnlock(state);
    if (bOurs)
    {
        embrHalIrqSlotClear(&s_slots[line], &embrHalChipIrqPort);
    }
}

void
embrHalGpioIrqHandler
(
    void
)
{
    // Only the lines of the interrupt that runs: the others have their own, which
    // may have another priority.
    const int32_t irq = (int32_t)__get_IPSR() - 16;
    for (uint32_t line = 0U; line < LINES; ++line)
    {
        const uint32_t mask = 1UL << line;
        if ((int32_t)s_irqOfLine(line) == irq &&
            (EMBR_HAL_STM32_EXTI_PENDING & EMBR_HAL_STM32_EXTI_MASK & mask) !=
                0U)
        {
            EMBR_HAL_STM32_EXTI_PENDING =
                mask; // First: the next change counts again
            embrHalIrqSlotRun(&s_slots[line], &embrHalChipIrqPort);
        }
    }
}

/* ==== Static Function Implementations ===================================== */

static IRQn_Type
s_irqOfLine
(
    uint32_t line
)
{
    if (line <= 4U)
    {
        return (IRQn_Type)((uint32_t)EXTI0_IRQn + line);
    }
    return line <= 9U ? EXTI9_5_IRQn : EXTI15_10_IRQn;
}

/** @brief True unless another line with a callback has the same interrupt. */
static bool
s_isFirstOfIrq
(
    uint32_t line
)
{
    for (uint32_t other = 0U; other < LINES; ++other)
    {
        if (other != line && s_slots[other].callback != NULL &&
            s_irqOfLine(other) == s_irqOfLine(line))
        {
            return false;
        }
    }
    return true;
}

static void
s_selectPort
(
    uint32_t line,
    uint32_t port
)
{
    const uint32_t shift = (line % 4U) * 4U;
    MODIFY_REG(SYSCFG->EXTICR[line / 4U], 0xFUL << shift, port << shift);
}
