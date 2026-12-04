#include "rtos_app.h"
#include "platform.h"
#include "rtos_uart.h"

#include "FreeRTOS.h"
#include "task.h"

#include "rtos_rx.h"
#include "rtos_imu.h"

#include <stdio.h>

static TaskHandle_t s_monitor_task;
static TaskHandle_t s_imu_task;
static TaskHandle_t s_rx_task;
static TaskHandle_t s_tx_task;
static USART_TypeDef *s_fatal_uart;

#ifdef RACK_EXPERIMENT
_Noreturn void RTOS_RunExperiment(UART_HandleTypeDef *uart);
#endif

void rtos_trace_task(const void *task)
{
    GPIOA->BSRR = task == s_tx_task ? GPIO_PIN_8 : (uint32_t)GPIO_PIN_8 << 16U;
}

void rtos_trace_tick(unsigned int entering)
{
    GPIOB->BSRR = entering ? GPIO_PIN_0 : (uint32_t)GPIO_PIN_0 << 16U;
}

static void rtos_fatal_write(const char *message)
{
    if (s_fatal_uart == NULL) {
        return;
    }
    while (*message != '\0') {
        uint32_t budget = 100000U;

        while ((s_fatal_uart->ISR & USART_ISR_TXE_TXFNF) == 0U && budget > 0U) {
            budget--;
        }
        if (budget == 0U) {
            return;
        }
        s_fatal_uart->TDR = (uint8_t)*message++;
    }
}

static void MonitorTask(void *argument)
{
    TickType_t period = pdMS_TO_TICKS(5U);
    TickType_t scheduled = xTaskGetTickCount();

    (void)argument;

    if (period == 0U) {
        period = 1U;
    }

    for (;;) {
        TickType_t late =
            xTaskGetTickCount() - scheduled;

        scheduled += (late / period) * period;

        Platform_Step();

        vTaskDelayUntil(&scheduled, period);
    }
}

void RTOS_Start(UART_HandleTypeDef *huart)
{
    GPIO_InitTypeDef marker = {
        .Mode = GPIO_MODE_OUTPUT_PP,
        .Pull = GPIO_NOPULL,
        .Speed = GPIO_SPEED_FREQ_LOW,
    };

    s_fatal_uart = huart->Instance;
    __HAL_RCC_GPIOB_CLK_ENABLE();
    marker.Pin = GPIO_PIN_8;
    HAL_GPIO_Init(GPIOA, &marker);
    marker.Pin = GPIO_PIN_0;
    HAL_GPIO_Init(GPIOB, &marker);

#ifdef RACK_EXPERIMENT
    RTOS_RunExperiment(huart);
#endif

    if (!RTOS_UART_Init(huart)) {
        Error_Handler();
    }

    if (!RTOS_RX_Init(huart)) {
        Error_Handler();
    }

    if (!RTOS_IMU_Init()) {
        Error_Handler();
    }

    if (xTaskCreate(
            RTOS_UART_Task,
            "UartTx",
            192U,
            NULL,
            1U,
            &s_tx_task) != pdPASS) {
        Error_Handler();
    }

    if (xTaskCreate(
        RTOS_RX_Task,
        "UartRx",
        160U,
        NULL,
        2U,
        &s_rx_task) != pdPASS) {
    Error_Handler();
    }

    if (xTaskCreate(
        RTOS_IMU_Task,
        "Imu",
        160U,
        NULL,
        3U,
        &s_imu_task) != pdPASS) {
    Error_Handler();
    }

    if (xTaskCreate(
        MonitorTask,
        "Monitor",
        384U,
        NULL,
        4U,
        &s_monitor_task) != pdPASS) {
    Error_Handler();
    }

    vTaskStartScheduler();

    Error_Handler();
}

static void rtos_print_stack(
    const char *name,
    TaskHandle_t task)
{
    printf("[RTOS_STACK] name=%s free_min_bytes=%lu\r\n",
           name,
           (unsigned long)(
               uxTaskGetStackHighWaterMark(task) *
               sizeof(StackType_t)
           ));
}

void RTOS_PrintMemory(void)
{
    printf("[RTOS_HEAP] total=%lu free=%lu min_free=%lu\r\n",
           (unsigned long)configTOTAL_HEAP_SIZE,
           (unsigned long)xPortGetFreeHeapSize(),
           (unsigned long)xPortGetMinimumEverFreeHeapSize());

    rtos_print_stack("Monitor", s_monitor_task);
    rtos_print_stack("Imu", s_imu_task);
    rtos_print_stack("UartRx", s_rx_task);
    rtos_print_stack("UartTx", s_tx_task);
    rtos_print_stack("Idle", xTaskGetIdleTaskHandle());
}

void RTOS_PrintTasks(void)
{
    static TaskStatus_t tasks[5];
    uint32_t elapsed_us = 0U;
    UBaseType_t count = uxTaskGetSystemState(tasks, 5U, &elapsed_us);

    printf("[TASKS] elapsed_us=%lu tick_hz=%lu count=%lu\r\n",
           (unsigned long)elapsed_us, (unsigned long)configTICK_RATE_HZ,
           (unsigned long)count);
    for (UBaseType_t i = 0U; i < count; ++i) {
        printf("[RTOS_TASK] name=%s priority=%lu run_us=%lu free_min_words=%lu\r\n",
               tasks[i].pcTaskName, (unsigned long)tasks[i].uxBasePriority,
               (unsigned long)tasks[i].ulRunTimeCounter,
               (unsigned long)tasks[i].usStackHighWaterMark);
    }
}

void vApplicationMallocFailedHook(void)
{
    taskDISABLE_INTERRUPTS();
    rtos_fatal_write("\r\n[FATAL] RTOS_HEAP\r\n");

    for (;;) {
    }
}

void vApplicationStackOverflowHook(
    TaskHandle_t task,
    char *task_name)
{
    (void)task;
    taskDISABLE_INTERRUPTS();
    rtos_fatal_write("\r\n[FATAL] RTOS_STACK task=");
    rtos_fatal_write(task_name);
    rtos_fatal_write("\r\n");

    for (;;) {
    }
}
