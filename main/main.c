#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <inttypes.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "freertos/timers.h"

/* --- CONFIG --- */
#define BUFFER_SIZE          32
#define MAX_EVENTS_PER_BATCH 16

#define PRODUCER_DELAY_MIN_MS 200
#define PRODUCER_DELAY_MAX_MS 800

#define IDLE_TIMEOUT_MS      5000
#define STATS_PERIOD_MS      1000

#define PRODUCER_TASK_PRIO   1
#define LOGGER_TASK_PRIO     2
#define STATS_TASK_PRIO      3

/* --- TYPES --- */
typedef struct {
    uint32_t id;
    TickType_t tick;
    char text[40];
} event_t;

/* --- GLOBAL HANDLES --- */
static TaskHandle_t xLoggerTaskHandle = NULL;
static TaskHandle_t xStatsTaskHandle  = NULL;
static TaskHandle_t xProducerTaskHandle = NULL;

/* Circular buffer */
static event_t g_buffer[BUFFER_SIZE];
static size_t g_buf_head = 0;
static size_t g_buf_tail = 0;
static size_t g_buf_count = 0;
static SemaphoreHandle_t xBufMutex = NULL;

/* Timers */
static TimerHandle_t xStatsTimer = NULL;
static TimerHandle_t xIdleTimer  = NULL;
static volatile BaseType_t g_idle_flag = pdFALSE;

/* Stats */
static uint32_t g_total_events = 0;
static uint32_t g_total_batches = 0;

#define TIME_MS() ((uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS))

/* --- PROTOTYPES --- */
static void ProducerTask(void *pvParameters);
static void LoggerTask(void *pvParameters);
static void StatsTask(void *pvParameters);
static void stats_timer_cb(TimerHandle_t xTimer);
static void idle_timer_cb(TimerHandle_t xTimer);

/* --- BUFFER HELPERS --- */
static bool buffer_push(const event_t *ev)
{
    bool ok = false;
    if (xSemaphoreTake(xBufMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
        if (g_buf_count < BUFFER_SIZE) {
            g_buffer[g_buf_head] = *ev;
            g_buf_head = (g_buf_head + 1) % BUFFER_SIZE;
            g_buf_count++;
            ok = true;
        }
        xSemaphoreGive(xBufMutex);
    }
    return ok;
}

static size_t buffer_pop_many(event_t *out, size_t max_items)
{
    size_t popped = 0;
    if (xSemaphoreTake(xBufMutex, pdMS_TO_TICKS(200)) == pdTRUE) {
        while (popped < max_items && g_buf_count > 0) {
            out[popped++] = g_buffer[g_buf_tail];
            g_buf_tail = (g_buf_tail + 1) % BUFFER_SIZE;
            g_buf_count--;
        }
        xSemaphoreGive(xBufMutex);
    }
    return popped;
}

/* --- TIMERS --- */
static void stats_timer_cb(TimerHandle_t xTimer)
{
    (void)xTimer;
    if (xStatsTaskHandle != NULL) {
        xTaskNotify(xStatsTaskHandle, (1u << 1), eSetBits);
    }
}

static void idle_timer_cb(TimerHandle_t xTimer)
{
    (void)xTimer;
    g_idle_flag = pdTRUE;
    if (xLoggerTaskHandle != NULL) {
        xTaskNotifyGive(xLoggerTaskHandle);
    }
}

static uint32_t g_produced_total = 0;   
static bool g_producer_active = true;    

static void ProducerTask(void *pvParameters)
{
    (void)pvParameters;
    uint32_t ev_id = 1;
    srand((unsigned int)xTaskGetTickCount());

    for (;;) {
        if (!g_producer_active) {
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }

        /* burst 2-3 events */
        int burst = 2 + (rand() % 2);
        for (int i = 0; i < burst; i++) {
            if (g_produced_total == 5 || g_produced_total == 6) {
                g_producer_active = false;
                break;
            }

            event_t e;
            e.id = ev_id++;
            e.tick = xTaskGetTickCount();
            snprintf(e.text, sizeof(e.text), "Event #%u", (unsigned)e.id);

            if (buffer_push(&e)) {
                xTaskNotifyGive(xLoggerTaskHandle);

                xTimerReset(xIdleTimer, 0);
                g_idle_flag = pdFALSE;

                g_produced_total++;
                printf("[%6lu ms] Producer: produced event %u (burst)\n", TIME_MS(), (unsigned)e.id);
            } else {
                printf("[%6lu ms] Producer: buffer FULL, drop event %u\n", TIME_MS(), (unsigned)e.id);
            }
        }

        vTaskDelay(pdMS_TO_TICKS(300 + rand() % 400));
    }
}

static void LoggerTask(void *pvParameters)
{
    (void)pvParameters;
    event_t tmp[MAX_EVENTS_PER_BATCH];

    for (;;) {
        /* Дати час накопичити кілька notification */
        vTaskDelay(pdMS_TO_TICKS(200));

        uint32_t ulCount = ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

        /* Idle check */
        if (g_idle_flag == pdTRUE) {
            if (xSemaphoreTake(xBufMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
                bool empty = (g_buf_count == 0);
                xSemaphoreGive(xBufMutex);
                if (empty) {
                    printf("[%6lu ms] Logger: IDLE state (no events for %u ms)\n", TIME_MS(), IDLE_TIMEOUT_MS);
                    g_idle_flag = pdFALSE;
                    g_produced_total = 0;   
                    g_producer_active = true; 
                    continue;
                }
            }
        }

        /* batch processing */
        uint32_t to_process = ulCount;
        if (to_process > MAX_EVENTS_PER_BATCH) to_process = MAX_EVENTS_PER_BATCH;

        size_t popped = buffer_pop_many(tmp, to_process);
        if (popped == 0) {
            printf("[%6lu ms] Logger: woke for %u notifications but buffer empty\n", TIME_MS(), (unsigned)ulCount);
            continue;
        }

        printf("[%6lu ms] Logger: processing batch: %u events\n", TIME_MS(), (unsigned)popped);
        for (size_t i = 0; i < popped; i++) {
            printf("    [%6lu ms] LOG: id=%" PRIu32 " produced_at=%lu ms text=%s\n",
                   TIME_MS(),
                   tmp[i].id,
                   (unsigned long)(tmp[i].tick * portTICK_PERIOD_MS),
                   tmp[i].text);
        }

        /* update stats */
        g_total_events += popped;
        g_total_batches += 1;

        /* notify StatsTask */
        uint32_t send_val = ((uint32_t)popped << 16) | (1u << 0);
        xTaskNotify(xStatsTaskHandle, send_val, eSetValueWithOverwrite);
    }
}

static void StatsTask(void *pvParameters)
{
    (void)pvParameters;
    for (;;) {
        uint32_t ulNotificationValue = 0;
        BaseType_t notified = xTaskNotifyWait(0x00, 0xFFFFFFFF, &ulNotificationValue, portMAX_DELAY);
        if (notified == pdTRUE) {
            if (ulNotificationValue & (1u << 0)) {
                uint32_t count = (ulNotificationValue >> 16) & 0xFFFFu;
                printf("[%6lu ms] Stats: received report from Logger: %u events\n", TIME_MS(), (unsigned)count);
            }
            if (ulNotificationValue & (1u << 1)) {
                printf("[%6lu ms] Stats: PERIODIC REPORT: total_events=%u total_batches=%u\n",
                       TIME_MS(), (unsigned)g_total_events, (unsigned)g_total_batches);
            }
        }
    }
}

void app_main(void)
{
    xBufMutex = xSemaphoreCreateMutex();
    if (!xBufMutex) return;

    /* Create timers */
    xStatsTimer = xTimerCreate("StatsTimer", pdMS_TO_TICKS(STATS_PERIOD_MS), pdTRUE, NULL, stats_timer_cb);
    xIdleTimer  = xTimerCreate("IdleTimer", pdMS_TO_TICKS(IDLE_TIMEOUT_MS), pdFALSE, NULL, idle_timer_cb);

    if (!xStatsTimer || !xIdleTimer) return;

    xTimerStart(xStatsTimer, 0);
    xTimerStart(xIdleTimer, 0); // starts counting idle timeout

    /* Create tasks: Logger and Stats first, Producer last */
    xTaskCreate(LoggerTask,   "LoggerTask",   4096, NULL, LOGGER_TASK_PRIO, &xLoggerTaskHandle);
    xTaskCreate(StatsTask,    "StatsTask",    4096, NULL, STATS_TASK_PRIO,  &xStatsTaskHandle);
    xTaskCreate(ProducerTask, "ProducerTask", 4096, NULL, PRODUCER_TASK_PRIO, &xProducerTaskHandle);

    srand((unsigned int)TIME_MS());
    printf("Demo started: Producer, Logger, Stats. Timers: periodic %ums, idle %ums\n",
           STATS_PERIOD_MS, IDLE_TIMEOUT_MS);
}
