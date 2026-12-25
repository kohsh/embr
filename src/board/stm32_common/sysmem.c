/**
 * @file sysmem.c
 * @brief newlib's `_sbrk()`: the heap grows from the end of the program's data
 *        (`_end`) up to the space the linker script reserves for the main
 *        stack (`_Min_Stack_Size` below `_estack`).
 */

/* ==== Standard Library Includes =========================================== */
#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ==== Linker Symbols ====================================================== */

extern uint8_t _end;
extern uint8_t _estack;
extern uint8_t _Min_Stack_Size; /* Its address is the size. */

/* ==== Public Function Declarations ======================================== */

void *_sbrk(ptrdiff_t increment);

/* ==== Public Function Implementations ===================================== */

void *
_sbrk
(
    ptrdiff_t increment
)
{
    static uintptr_t s_top = 0U;

    const uintptr_t bottom = (uintptr_t)&_end;
    const uintptr_t limit  = (uintptr_t)&_estack - (uintptr_t)&_Min_Stack_Size;
    if (s_top == 0U)
    {
        s_top = bottom;
    }

    const uintptr_t old  = s_top;
    const bool      bFit = (increment >= 0)
                               ? ((uintptr_t)increment <= (limit - old))
                               : ((0U - (uintptr_t)increment) <= (old - bottom));
    if ((old > limit) || !bFit)
    {
        errno = ENOMEM;
        return (void *)-1;
    }
    s_top = old + (uintptr_t)increment;
    return (void *)old;
}
