#include "main.h"
#include "perf.h"
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "semphr.h"

#include <stdio.h>
#include <string.h>

static UART_HandleTypeDef *s_uart;

static void emit(const char *line)
{
    (void)HAL_UART_Transmit(s_uart, (const uint8_t *)line, (uint16_t)strlen(line), 100U);
}

#if RACK_EXPERIMENT == 1

static TaskHandle_t s_high, s_middle, s_low;
static SemaphoreHandle_t s_mutex, s_binary, s_resource;
static QueueHandle_t s_queue;
static volatile uint32_t s_notified_us;
static volatile uint32_t s_irq_us;
static volatile unsigned int s_irq_phase;

static void busy(unsigned int elapsed_ms)
{
    uint32_t start = HAL_GetTick();
    while (HAL_GetTick() - start < elapsed_ms) {
        __NOP();
    }
}

void EXTI0_1_IRQHandler(void)
{
    BaseType_t higher = pdFALSE;

    s_irq_us = perf_now_us();
    __HAL_GPIO_EXTI_CLEAR_RISING_IT(GPIO_PIN_1);
    vTaskNotifyGiveFromISR(s_high, &higher);
    portYIELD_FROM_ISR(higher);
}

static void low(void *arg)
{
    (void)arg;
    for (;;) {
        (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        if (s_irq_phase) {
            NVIC_SetPendingIRQ(EXTI0_1_IRQn);
        } else {
            configASSERT(xSemaphoreTake(s_resource, portMAX_DELAY) == pdPASS);
            s_notified_us = perf_now_us();
            xTaskNotifyGive(s_high);
            busy(4U);
            xSemaphoreGive(s_resource);
        }
    }
}

static void middle(void *arg)
{
    (void)arg;
    for (;;) {
        (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        busy(15U);
    }
}

static void high(void *arg)
{
    char line[116];
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(250U));
    emit("[DIAG] begin kernel\r\n");
    for (unsigned int inheritance = 0; inheritance < 2; inheritance++) {
        s_resource = inheritance ? s_mutex : s_binary;
        for (unsigned int i = 0; i < 30; i++) {
            uint32_t start, resumed, wait, wake;

            xTaskNotifyGive(s_low);
            (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
            resumed = perf_now_us();
            wake = resumed - s_notified_us;
            xTaskNotifyGive(s_middle);
            start = perf_now_us();
            configASSERT(xSemaphoreTake(s_resource, pdMS_TO_TICKS(100U)) == pdPASS);
            wait = perf_now_us() - start;
            xSemaphoreGive(s_resource);
            snprintf(line, sizeof(line), "[DIAG_INVERT] mutex=%u trial=%u wait_us=%lu wake_us=%lu\r\n",
                     inheritance, i + 1U, (unsigned long)wait, (unsigned long)wake);
            emit(line);
            vTaskDelay(pdMS_TO_TICKS(25U));
        }
    }

    s_irq_phase = 1U;
    NVIC_SetPriority(EXTI0_1_IRQn, 2U);
    NVIC_ClearPendingIRQ(EXTI0_1_IRQn);
    NVIC_EnableIRQ(EXTI0_1_IRQn);
    for (unsigned int i = 0; i < 30; i++) {
        xTaskNotifyGive(s_low);
        (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        uint32_t latency = perf_now_us() - s_irq_us;
        snprintf(line, sizeof(line), "[DIAG_IRQ] trial=%u latency_us=%lu\r\n",
                 i + 1U, (unsigned long)latency);
        emit(line);
        vTaskDelay(pdMS_TO_TICKS(10U));
    }
    NVIC_DisableIRQ(EXTI0_1_IRQn);

    uint32_t idle = ulTaskGetRunTimeCounter(xTaskGetIdleTaskHandle());
    uint32_t med = ulTaskGetRunTimeCounter(s_middle);
    uint32_t own = ulTaskGetRunTimeCounter(s_high);
    uint32_t start = perf_now_us();
    xTaskNotifyGive(s_middle);
    busy(150U);
    uint32_t duration = perf_now_us() - start;
    snprintf(line, sizeof(line), "[DIAG_STARVE] window_us=%lu high_us=%lu middle_us=%lu idle_us=%lu\r\n",
             (unsigned long)duration, (unsigned long)(ulTaskGetRunTimeCounter(s_high) - own),
             (unsigned long)(ulTaskGetRunTimeCounter(s_middle) - med),
             (unsigned long)(ulTaskGetRunTimeCounter(xTaskGetIdleTaskHandle()) - idle));
    emit(line);

    unsigned int lost = 0;
    for (uint32_t i = 0; i < 40U; i++) {
        if (xQueueSend(s_queue, &i, 0U) != pdPASS) lost++;
    }
    snprintf(line, sizeof(line), "[DIAG_QUEUE] attempts=40 held=%lu dropped=%u wait_ticks=0\r\n",
             (unsigned long)uxQueueMessagesWaiting(s_queue), lost);
    emit(line);
    emit("[DIAG] done kernel\r\n");
    vTaskSuspend(NULL);
}

_Noreturn void RTOS_RunExperiment(UART_HandleTypeDef *uart)
{
    s_uart = uart;
    s_mutex = xSemaphoreCreateMutex();
    s_binary = xSemaphoreCreateBinary();
    s_queue = xQueueCreate(4U, sizeof(uint32_t));
    configASSERT(s_mutex != NULL && s_binary != NULL && s_queue != NULL);
    xSemaphoreGive(s_binary);
    configASSERT(xTaskCreate(high, "DiagHigh", 256U, NULL, 4U, &s_high) == pdPASS);
    configASSERT(xTaskCreate(middle, "DiagMiddle", 128U, NULL, 3U, &s_middle) == pdPASS);
    configASSERT(xTaskCreate(low, "DiagLow", 128U, NULL, 2U, &s_low) == pdPASS);
    vTaskStartScheduler();
    Error_Handler();
    for (;;) {
    }
}

#elif RACK_EXPERIMENT == 2

#ifndef RACK_TRIAL_STACK_WORDS
#define RACK_TRIAL_STACK_WORDS 176U
#endif

static volatile unsigned int s_checksum;

/* The same task and workload are linked for all three stack builds. */
static __attribute__((noinline)) void stack_trial(void)
{
    volatile uint8_t payload[232];

    for (unsigned int i = 0; i < sizeof(payload); i++) payload[i] = (uint8_t)i;
    vTaskDelay(pdMS_TO_TICKS(25U));
    for (unsigned int i = 0; i < sizeof(payload); i++) s_checksum += payload[i];
}

static void worker(void *arg)
{
    char line[72];
    (void)arg;
    emit("[DIAG] stack trial entered\r\n");
    stack_trial();
    snprintf(line, sizeof(line), "[DIAG_STACK] words=%u free_words=%lu sum=%u\r\n",
             (unsigned int)RACK_TRIAL_STACK_WORDS,
             (unsigned long)uxTaskGetStackHighWaterMark(NULL), s_checksum);
    emit(line);
    vTaskSuspend(NULL);
}

_Noreturn void RTOS_RunExperiment(UART_HandleTypeDef *uart)
{
    s_uart = uart;
    configASSERT(xTaskCreate(worker, "DiagStack", RACK_TRIAL_STACK_WORDS,
                             NULL, 4U, NULL) == pdPASS);
    vTaskStartScheduler();
    Error_Handler();
    for (;;) {
    }
}
#endif
