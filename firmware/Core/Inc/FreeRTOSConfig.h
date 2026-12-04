#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

#include "stm32c0xx.h"

#define configUSE_PREEMPTION                    1
#define configUSE_TIME_SLICING                  1
#define configCPU_CLOCK_HZ                      (SystemCoreClock)
#ifndef RACK_TICK_HZ
#define RACK_TICK_HZ                            1000U
#endif
#define configTICK_RATE_HZ                      RACK_TICK_HZ
#define configMAX_PRIORITIES                    5
#define configMINIMAL_STACK_SIZE                128U
#define configMAX_TASK_NAME_LEN                 12
#define configTICK_TYPE_WIDTH_IN_BITS           TICK_TYPE_WIDTH_32_BITS
#define configUSE_PORT_OPTIMISED_TASK_SELECTION 0
#define configENABLE_MPU                        0

#define configSUPPORT_DYNAMIC_ALLOCATION        1
#define configSUPPORT_STATIC_ALLOCATION         0
#ifndef RACK_HEAP_BYTES
#define RACK_HEAP_BYTES                         6400U
#endif
#define configTOTAL_HEAP_SIZE                   RACK_HEAP_BYTES
#define configUSE_NEWLIB_REENTRANT              0

#define configUSE_MUTEXES                      1
#define configUSE_RECURSIVE_MUTEXES            0
#define configUSE_COUNTING_SEMAPHORES          1
#define configUSE_TASK_NOTIFICATIONS           1
#define configQUEUE_REGISTRY_SIZE              0

#define configUSE_TIMERS                       0
#define configUSE_IDLE_HOOK                    0
#define configUSE_TICK_HOOK                    1
#define configUSE_TRACE_FACILITY               1
#define configGENERATE_RUN_TIME_STATS          1
#define configUSE_STATS_FORMATTING_FUNCTIONS   0
#define portCONFIGURE_TIMER_FOR_RUN_TIME_STATS() ((void)0)
#define portGET_RUN_TIME_COUNTER_VALUE()       perf_now_us()
#define configUSE_TICKLESS_IDLE                0

#ifndef RACK_STACK_CHECK
#define RACK_STACK_CHECK                       2
#endif
#define configCHECK_FOR_STACK_OVERFLOW         RACK_STACK_CHECK
#define configUSE_MALLOC_FAILED_HOOK           1

#define INCLUDE_vTaskDelay                     1
#define INCLUDE_vTaskDelayUntil                1
#define INCLUDE_vTaskSuspend                   1
#define INCLUDE_vTaskDelete                    0
#define INCLUDE_uxTaskGetStackHighWaterMark    1
#define INCLUDE_xTaskGetSchedulerState         1
#define INCLUDE_xTaskGetIdleTaskHandle         1

#ifndef __ASSEMBLER__
uint32_t perf_now_us(void);
void rtos_trace_task(const void *task);
void rtos_trace_tick(unsigned int entering);
#endif

/* PA8 marks the scheduled UART writer, PB0 marks the tick handler body. */
#define traceTASK_SWITCHED_IN()                 rtos_trace_task(pxCurrentTCB)
#define traceISR_ENTER()                        rtos_trace_tick(1U)
#define traceISR_EXIT()                         rtos_trace_tick(0U)
#define traceISR_EXIT_TO_SCHEDULER()             rtos_trace_tick(0U)

#define configASSERT(x)                        \
    do {                                       \
        if ((x) == 0) {                        \
            __disable_irq();                   \
            for (;;) { }                       \
        }                                      \
    } while (0)

#endif
