#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

#include <stdint.h>

extern uint32_t SystemCoreClock;
extern void     perf_init(void);
extern uint32_t perf_now(void);
extern void     rtos_trace_switch_in(uint32_t prio);

/* Core scheduling configuration (PRIMASK-based ARM_CM0 port for Wokwi NVIC/BASEPRI compatibility) */
#define configUSE_PREEMPTION                     1
#define configUSE_PORT_OPTIMISED_TASK_SELECTION  0
#define configENABLE_MPU                         0
#define configCHECK_HANDLER_INSTALLATION         0
#define configUSE_TICKLESS_IDLE                  0
#define configCPU_CLOCK_HZ                       (SystemCoreClock)
#define configTICK_RATE_HZ                       ((TickType_t)1000)
#define configMAX_PRIORITIES                     (8)
#define configMINIMAL_STACK_SIZE                 ((uint16_t)128)
#define configMAX_TASK_NAME_LEN                  (12)
#define configUSE_16_BIT_TICKS                   0
#define configIDLE_SHOULD_YIELD                  1
#define configUSE_TASK_NOTIFICATIONS             1
#define configTASK_NOTIFICATION_ARRAY_ENTRIES    1
#define configUSE_MUTEXES                        1
#define configUSE_RECURSIVE_MUTEXES              0
#define configUSE_COUNTING_SEMAPHORES            1
#define configQUEUE_REGISTRY_SIZE                8
#define configUSE_TIME_SLICING                   1

/* Memory allocation: heap_4 (10 KB) + static support ready for LR5 QP/C */
#define configSUPPORT_STATIC_ALLOCATION          1
#define configSUPPORT_DYNAMIC_ALLOCATION         1
#define configTOTAL_HEAP_SIZE                    ((size_t)(10 * 1024))

/* Hooks & diagnostics (LR4 §4.11 & §6) */
#define configUSE_IDLE_HOOK                      0
#define configUSE_TICK_HOOK                      1
#define configCHECK_FOR_STACK_OVERFLOW           2
#define configUSE_MALLOC_FAILED_HOOK             1
#define configUSE_TRACE_FACILITY                 1
#define configGENERATE_RUN_TIME_STATS            1
#define configUSE_STATS_FORMATTING_FUNCTIONS     1

#define portCONFIGURE_TIMER_FOR_RUN_TIME_STATS() perf_init()
#define portGET_RUN_TIME_COUNTER_VALUE()         perf_now()

/* Software timers */
#define configUSE_TIMERS                         0
#define configTIMER_TASK_PRIORITY                (2)
#define configTIMER_QUEUE_LENGTH                 4
#define configTIMER_TASK_STACK_DEPTH             128

/* Optional API functions */
#define INCLUDE_vTaskPrioritySet                 1
#define INCLUDE_uxTaskPriorityGet                1
#define INCLUDE_vTaskDelete                      1
#define INCLUDE_vTaskSuspend                     1
#define INCLUDE_vTaskDelayUntil                  1
#define INCLUDE_vTaskDelay                       1
#define INCLUDE_uxTaskGetStackHighWaterMark      1
#define INCLUDE_xTaskGetCurrentTaskHandle        1
#define INCLUDE_xTaskGetSchedulerState           1

/* Cortex-M3 NVIC priority configuration (STM32F1 uses 4 priority bits) */
#define configPRIO_BITS                          4
#define configLIBRARY_LOWEST_INTERRUPT_PRIORITY         15
#define configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY    5
#define configKERNEL_INTERRUPT_PRIORITY          (configLIBRARY_LOWEST_INTERRUPT_PRIORITY << (8 - configPRIO_BITS))
#define configMAX_SYSCALL_INTERRUPT_PRIORITY     (configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY << (8 - configPRIO_BITS))

/* Assert hook */
extern void rtos_assert_failed(const char *file, int line);
#define configASSERT(x) do { if ((x) == 0) { rtos_assert_failed(__FILE__, __LINE__); } } while (0)

/* ARM_CM0 port exports SVC_Handler, PendSV_Handler, SysTick_Handler directly */

/* Trace hook for task preemption chronology on PROBE0..PROBE2 */
extern void rtos_request_yield_from_isr(void);
#define traceTASK_SWITCHED_IN()       rtos_trace_switch_in((uint32_t)(pxCurrentTCB->uxPriority))
#define traceISR_EXIT_TO_SCHEDULER()  rtos_request_yield_from_isr()

#endif /* FREERTOS_CONFIG_H */
