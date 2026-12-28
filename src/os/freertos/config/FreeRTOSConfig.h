/**
 * @file FreeRTOSConfig.h
 * @brief FreeRTOS kernel configuration for Embr's own firmware builds on the
 *        STM32F411CE (Cortex-M4F). A product passes its own directory in
 *        EMBR_FREERTOS_CONFIG_DIR.
 */
#pragma once

#if defined(__ICCARM__) || defined(__CC_ARM) || defined(__GNUC__)
#include <stdint.h>
#if !defined(PICO_RP2350)
extern uint32_t SystemCoreClock;
#endif
#endif

/* ==== Core Scheduler Settings ============================================ */
#define configUSE_PREEMPTION                    1
#if defined(PICO_RP2350)
#define configUSE_PORT_OPTIMISED_TASK_SELECTION 0
#define configCPU_CLOCK_HZ                      ( 150000000UL )
#define configMINIMAL_STACK_SIZE                ( ( uint16_t ) 256 )
#else
#define configUSE_PORT_OPTIMISED_TASK_SELECTION 1
#define configCPU_CLOCK_HZ                      ( SystemCoreClock )
#define configMINIMAL_STACK_SIZE                ( ( uint16_t ) 128 )
#endif
/* Only sleeps after embrOsHalPowerStart() (embr/os_hal/power.h). */
#ifndef configUSE_TICKLESS_IDLE
#if defined(EMBR_OS_CORES) && EMBR_OS_CORES > 1
#define configUSE_TICKLESS_IDLE                 0 /* Not on several cores. */
#else
#define configUSE_TICKLESS_IDLE                 2
#endif
#endif
#define configEXPECTED_IDLE_TIME_BEFORE_SLEEP   2
#ifndef __ASSEMBLER__
extern void embrOsFreertosSuppressTicks( unsigned long idleTicks );
#endif
#define portSUPPRESS_TICKS_AND_SLEEP( idleTicks )  embrOsFreertosSuppressTicks( idleTicks )
/* EMBR_OS_TICK_HZ (CMake): the contract example also runs at 100 Hz. */
#ifndef EMBR_OS_TICK_HZ
#define EMBR_OS_TICK_HZ 1000
#endif
#define configTICK_RATE_HZ                      ( ( TickType_t ) EMBR_OS_TICK_HZ )
#define configMAX_PRIORITIES                    ( 7 )
#define configMAX_TASK_NAME_LEN                 ( 16 )
#define configTICK_TYPE_WIDTH_IN_BITS           TICK_TYPE_WIDTH_32_BITS
#define configIDLE_SHOULD_YIELD                 1
#define configUSE_TASK_NOTIFICATIONS            1
#define configTASK_NOTIFICATION_ARRAY_ENTRIES   3
#define configUSE_MUTEXES                       1
#define configUSE_RECURSIVE_MUTEXES             1
#define configUSE_COUNTING_SEMAPHORES           1
#define configQUEUE_REGISTRY_SIZE               8
#define configUSE_QUEUE_SETS                    0
#define configUSE_TIME_SLICING                  1
#define configUSE_NEWLIB_REENTRANT              0
#define configENABLE_BACKWARD_COMPATIBILITY     0
#define configNUM_THREAD_LOCAL_STORAGE_POINTERS 0

/* ==== Memory Allocation ================================================== */
#define configSUPPORT_STATIC_ALLOCATION         1
/* EMBR_FREERTOS_HEAP=OFF (CMake): nothing in <embr/os/os.h> needs a heap. */
#ifdef EMBR_FREERTOS_NO_HEAP
#define configSUPPORT_DYNAMIC_ALLOCATION        0
#else
#define configSUPPORT_DYNAMIC_ALLOCATION        1
#endif
#define configKERNEL_PROVIDED_STATIC_MEMORY     1
#define configTOTAL_HEAP_SIZE                   ( ( size_t ) ( 24 * 1024 ) )
#define configAPPLICATION_ALLOCATED_HEAP        0

/* ==== Hook Functions & Safety Checks ===================================== */
/* embr::os_freertos stops the core there, unless the program has a hook of its own. */
#define configUSE_IDLE_HOOK                     1
#define configUSE_TICK_HOOK                     0
#define configCHECK_FOR_STACK_OVERFLOW          2
#define configUSE_MALLOC_FAILED_HOOK            1
#define configUSE_DAEMON_TASK_STARTUP_HOOK      0

/* ==== Software Timers ==================================================== */
#define configUSE_TIMERS                        1
#define configTIMER_TASK_PRIORITY               ( configMAX_PRIORITIES - 1 )
#define configTIMER_QUEUE_LENGTH                10
#define configTIMER_TASK_STACK_DEPTH            ( 256 )

/* ==== Diagnostics / Trace ================================================ */
/* EMBR_OS_CPU_STATS (CMake): embrOsTaskList() then knows each task's share of the time. */
#ifdef EMBR_OS_CPU_STATS
#define configGENERATE_RUN_TIME_STATS           1
#define configRUN_TIME_COUNTER_TYPE             uint64_t
#define portCONFIGURE_TIMER_FOR_RUN_TIME_STATS()
#define portGET_RUN_TIME_COUNTER_VALUE()        embrOsFreertosRunTime()
#ifndef __ASSEMBLER__
extern uint64_t embrOsFreertosRunTime( void );
#endif
#else
#define configGENERATE_RUN_TIME_STATS           0
#endif
#define configUSE_TRACE_FACILITY                1
#define configUSE_STATS_FORMATTING_FUNCTIONS    0

/* ==== Optional API Functions ============================================= */
#define INCLUDE_vTaskPrioritySet                1
#define INCLUDE_uxTaskPriorityGet               1
#define INCLUDE_vTaskDelete                     1
#define INCLUDE_vTaskSuspend                    1
#define INCLUDE_xResumeFromISR                  1
#define INCLUDE_vTaskDelayUntil                 1
#define INCLUDE_vTaskDelay                      1
#define INCLUDE_xTaskGetSchedulerState          1
#define INCLUDE_xTaskGetCurrentTaskHandle       1
#define INCLUDE_uxTaskGetStackHighWaterMark     1
#define INCLUDE_xTaskGetIdleTaskHandle          0
#define INCLUDE_eTaskGetState                   1
#define INCLUDE_xSemaphoreGetMutexHolder        1
#define INCLUDE_xEventGroupSetBitFromISR        1
#define INCLUDE_xTimerPendFunctionCall          1
#define INCLUDE_xTaskAbortDelay                 0
#define INCLUDE_xTaskGetHandle                  0
#define INCLUDE_xTaskResumeFromISR              1

#if defined(PICO_RP2350)
/* ==== RP2350 SMP & Architecture Settings ================================= */
/* EMBR_OS_CORES (CMake): 2 for tasks on both cores. */
#ifndef EMBR_OS_CORES
#define EMBR_OS_CORES 1
#endif
#define configNUMBER_OF_CORES                   EMBR_OS_CORES
#if EMBR_OS_CORES > 1
#define configUSE_CORE_AFFINITY                 1
#define configUSE_PASSIVE_IDLE_HOOK             1
#define configRUN_MULTIPLE_PRIORITIES           1
#define configSMP_SPINLOCK_0                    PICO_SPINLOCK_ID_OS1
#define configSMP_SPINLOCK_1                    PICO_SPINLOCK_ID_OS2
#else
#define configUSE_CORE_AFFINITY                 0
#define configUSE_PASSIVE_IDLE_HOOK             0
#endif
#define configTICK_CORE                         0
#if !defined(__riscv)
#define configENABLE_MPU                        0
#define configENABLE_TRUSTZONE                  0
#define configRUN_FREERTOS_SECURE_ONLY          1
#define configENABLE_FPU                        1
#define configMAX_SYSCALL_INTERRUPT_PRIORITY    16
#endif
#else
/* ==== Cortex-M4F NVIC Interrupt Priorities =============================== */
/* STM32F4 implements 4 priority bits (0 = highest, 15 = lowest). */
#ifdef __NVIC_PRIO_BITS
  #define configPRIO_BITS                       __NVIC_PRIO_BITS
#else
  #define configPRIO_BITS                       4
#endif

/* Lowest interrupt priority (used by PendSV and SysTick). */
#define configLIBRARY_LOWEST_INTERRUPT_PRIORITY         15

/*
 * Highest interrupt priority from which FreeRTOS "...FromISR()" APIs may be called.
 * Any peripheral ISR invoking FreeRTOS APIs MUST be configured with NVIC preempt
 * priority >= configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY (i.e., numerically 5..15).
 */
#define configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY    5

#define configKERNEL_INTERRUPT_PRIORITY \
    ( configLIBRARY_LOWEST_INTERRUPT_PRIORITY << ( 8 - configPRIO_BITS ) )

#define configMAX_SYSCALL_INTERRUPT_PRIORITY \
    ( configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY << ( 8 - configPRIO_BITS ) )
#endif

/* ==== Assertions ========================================================= */
#if defined(PICO_RP2350)
#define configASSERT( x ) \
    if ( ( x ) == 0 )     \
    {                     \
        portDISABLE_INTERRUPTS(); \
        for ( ;; ) {}     \
    }
#else
#define configASSERT( x ) \
    if ( ( x ) == 0 )     \
    {                     \
        taskDISABLE_INTERRUPTS(); \
        for ( ;; ) {}     \
    }
#endif

#if !defined(PICO_RP2350)
/* ==== Map FreeRTOS Port Handlers to CMSIS Vector Names =================== */
#define vPortSVCHandler     SVC_Handler
#define xPortPendSVHandler  PendSV_Handler
#define xPortSysTickHandler SysTick_Handler
#endif

/* ==== Trace Hooks ========================================================= */
/* EMBR_OS_TRACE_HEADER (CMake): a recorder's definitions of FreeRTOS's trace macros. */
#if !defined(__ASSEMBLER__) && __has_include(<embr_os_trace_header.h>)
#include <embr_os_trace_header.h>
#endif
