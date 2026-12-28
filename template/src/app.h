/**
 * @file app.h
 * @brief The program itself, the same on every board and on a computer.
 */

#pragma once

#include <stdint.h>

/** @brief Starts the tasks. They run once the kernel does. */
void appStart(void);

/** @brief Waits, in a task, until @p count reports have been printed. */
void appWaitForReports(uint32_t count);
