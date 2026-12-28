/**
 * @file cases.h
 * @brief What only holds on Zephyr, beside the contract of every kernel.
 */

#pragma once

/* ==== Application Includes ================================================ */
#include <contract/contract.h>

/* ==== Function Prototypes ================================================= */

/** @brief The cases, and in @p pCount how many. */
const embrOsContractCase_t *embrOsZephyrCases(size_t *pCount);

/** @brief Starts a task that uses more stack than it has, to end in embrOsOnFatal()'s. */
void embrOsZephyrOverflow(void);
