/**
 * @file contract.h
 * @brief What `embr/os/os.h` promises, as cases that run on every kernel: on a computer under
 *        GoogleTest (`src/os/tests/ContractTest.cpp`), and on the boards
 *        (`examples/os_parts`).
 */

#pragma once

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Macros ============================================================== */

/** @brief Ends the case, saying where, unless @p what holds. */
#define CONTRACT_REQUIRE(what)                                                 \
    do                                                                         \
    {                                                                          \
        if (!(what))                                                           \
        {                                                                      \
            embrOsContractFail(__FILE__, __LINE__, #what);                     \
            return;                                                            \
        }                                                                      \
    } while (0)

/** @brief CONTRACT_REQUIRE() that @p call returns @p status. */
#define CONTRACT_STATUS(call, status) CONTRACT_REQUIRE((call) == (status))

/* ==== Type Definitions ==================================================== */

/** @brief One promise. */
typedef struct embrOsContractCase
{
    const char *pName;
    void (*run)(void); // NOLINT(modernize-redundant-void-arg): C
    /** Holds only where one task runs at a time, on one core. */
    bool bOneCore;
} embrOsContractCase_t;

/* ==== Function Prototypes ================================================= */

/** @brief The cases, and in @p pCount how many. */
const embrOsContractCase_t *embrOsContractTimeCases(size_t *pCount);
const embrOsContractCase_t *embrOsContractTaskCases(size_t *pCount);
const embrOsContractCase_t *embrOsContractMutexCases(size_t *pCount);
const embrOsContractCase_t *embrOsContractObjectCases(size_t *pCount);
const embrOsContractCase_t *embrOsContractLaterCases(size_t *pCount);

/* ==== Function Prototypes: The Runner Provides ============================ */

/** @brief Notes that the case has failed. From any task. */
void embrOsContractFail(const char *pFile, int line, const char *pWhat);

/** @brief A clock that isn't the kernel's, in microseconds. */
uint64_t embrOsContractNowUs(void);

/**
 * @brief Returns once @p count tasks wait for the kernel, the caller not among them. Where
 *        that can't be known, after a time in which any task that can run has.
 */
void embrOsContractUntilWaiting(uint32_t count);

/** @brief Runs @p fn in an interrupt, and returns when that is over. */
void embrOsContractInterrupt(void (*fn)(void *pCtx), void *pCtx);

#ifdef __cplusplus
}
#endif
