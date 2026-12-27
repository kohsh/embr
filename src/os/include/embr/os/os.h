/**
 * @file os.h
 * @brief All of the OS interface. A file may also include only the parts it uses.
 *
 * Today's handle-based calls are in `legacy.h`, until they go in `os` 3.0.
 *
 * @defgroup embr_os OS Interface (C11)
 * @brief One interface to every kernel: `embr::os`, with a backend that `EMBR_OS_BACKEND`
 *        selects (`freertos`, `espidf`, or `host` for a computer).
 *
 * Each call says where it may be used: from a task, an interrupt, or anywhere. A call that
 * would have to wait where it can't returns #EMBR_OS_CONTEXT.
 */
#pragma once

#ifdef EMBR_OS_LEGACY_H
#error "embr/os/os.h and embr/os/legacy.h don't mix in one file"
#endif
/** @brief This file is included, and `legacy.h` can't be. @since os 2.0.0 */
#define EMBR_OS_OS_H

/* ==== Library Includes ==================================================== */
#include <embr/os/event.h>     // IWYU pragma: export
#include <embr/os/info.h>      // IWYU pragma: export
#include <embr/os/kernel.h>    // IWYU pragma: export
#include <embr/os/mutex.h>     // IWYU pragma: export
#include <embr/os/pool.h>      // IWYU pragma: export
#include <embr/os/queue.h>     // IWYU pragma: export
#include <embr/os/semaphore.h> // IWYU pragma: export
#include <embr/os/status.h>    // IWYU pragma: export
#include <embr/os/stream.h>    // IWYU pragma: export
#include <embr/os/task.h>      // IWYU pragma: export
#include <embr/os/time.h>      // IWYU pragma: export
#include <embr/os/timer.h>     // IWYU pragma: export
#include <embr/os/work.h>      // IWYU pragma: export
