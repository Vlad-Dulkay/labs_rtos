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

/* priorities */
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

/* Circular buffer protected by mutex */
static event_t g_buffer[BUFFER_SIZE];
static size_t g_buf_head = 0;
static size_t g_buf_tail = 0;
static size_t g_buf_count = 0;
static SemaphoreHandle_t xBufMutex = NULL;

/* Timers */
static TimerHandle_t xStatsTimer = NULL;
static TimerHandle_t xIdleTimer  = NULL;
/* idle flag used by idle timer callback -> LoggerTask; volatile because shared between tasks */
static volatile BaseType_t g_idle_flag = pdFALSE;

/* Stats */
static uint32_t g_total_events = 0;
static uint32_t g_total_batches = 0;

/* Producer control (made volatile because accessed from multiple tasks) */
static volatile uint32_t g_produced_total = 0;
static volatile BaseType_t g_producer_active = pdTRUE;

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

/* Pop up to max_items into out array. Returns number popped. */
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

/* Periodic stats timer callback:
   - sets a bit by notifying StatsTask via eSetBits (we use bits value (1<<1))
   - StatsTask reads notification bits in xTaskNotifyWait
*/
static void stats_timer_cb(TimerHandle_t xTimer)
{
    (void)xTimer;
    if (xStatsTaskHandle != NULL) {
        /* set bit 1 -> request periodic print */
        xTaskNotify(xStatsTaskHandle, (1u << 1), eSetBits);
    }
}

/* Idle one-shot timer callback:
   - marks idle flag
   - wakes LoggerTask via xTaskNotifyGive so LoggerTask can check buffer and print IDLE state
*/
static void idle_timer_cb(TimerHandle_t xTimer)
{
    (void)xTimer;
    g_idle_flag = pdTRUE;
    if (xLoggerTaskHandle != NULL) {
        /* wake LoggerTask: using xTaskNotifyGive so ulTaskNotifyTake sees it as one count */
        xTaskNotifyGive(xLoggerTaskHandle);
    }
}

/* --- TASKS --- */

/* ProducerTask:
   - generates bursts of events (2-3)
   - for each event: pushes to circular buffer and calls xTaskNotifyGive(xLoggerTaskHandle)
   - resets one-shot idle timer on event (postpone idle)
   - stops producing briefly when g_produced_total hits thresholds (demo control),
     LoggerTask will re-enable production after idle handled
*/
static void ProducerTask(void *pvParameters)
{
    (void)pvParameters;
    uint32_t ev_id = 1;
    srand((unsigned int)xTaskGetTickCount());

    for (;;) {
        /* If producer is disabled (e.g. waiting for idle to happen), sleep small interval */
        if (g_producer_active == pdFALSE) {
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }

        /* Burst: generate 2..3 events to allow notifications to accumulate */
        int burst = 2 + (rand() % 2);

        for (int i = 0; i < burst; i++) {
            /* Demo control: stop producing when produced_total reaches threshold (example) */
            if (g_produced_total == 5 || g_produced_total == 6) {
                /* disable producer to allow idle timer to fire once */
                g_producer_active = pdFALSE;
                break;
            }

            event_t e;
            e.id = ev_id++;
            e.tick = xTaskGetTickCount();
            snprintf(e.text, sizeof(e.text), "Event #%u", (unsigned)e.id);

            if (buffer_push(&e)) {
                /* Notify LoggerTask: counting notify (xTaskNotifyGive) */
                if (xLoggerTaskHandle != NULL) {
                    xTaskNotifyGive(xLoggerTaskHandle);
                }
                /* reset idle one-shot timer each time event produced */
                if (xIdleTimer != NULL) {
                    xTimerReset(xIdleTimer, 0);
                }
                g_idle_flag = pdFALSE;

                /* update demo counter and print */
                g_produced_total++;
                printf("[%6lu ms] Producer: produced event %u (burst)\n", TIME_MS(), (unsigned)e.id);
            } else {
                printf("[%6lu ms] Producer: buffer FULL, drop event %u\n", TIME_MS(), (unsigned)e.id);
            }
        }

        /* Pause between bursts */
        vTaskDelay(pdMS_TO_TICKS(300 + (rand() % 400)));
    }
}

/* LoggerTask:
   - delays a little to allow Producer to accumulate notifications (so ulTaskNotifyTake can return >1)
   - waits on ulTaskNotifyTake(pdTRUE, portMAX_DELAY) and obtains a count of notifications (counting semaphore behavior)
   - if idle_flag set and buffer empty => prints IDLE and re-enables producer (demo logic)
   - else pops 'count' events from buffer, prints them, updates stats
   - notifies StatsTask by sending a value (count) using xTaskNotify(..., eSetValueWithOverwrite)
*/
static void LoggerTask(void *pvParameters)
{
    (void)pvParameters;
    event_t tmp[MAX_EVENTS_PER_BATCH];

    for (;;) {
        /* Allow some time for multiple notifications to accumulate */
        vTaskDelay(pdMS_TO_TICKS(200));

        /* ulTaskNotifyTake returns the number of notifications accumulated (count) */
        uint32_t ulCount = ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

        /* If idle timer flagged and buffer empty -> Idle handling */
        if (g_idle_flag == pdTRUE) {
            if (xSemaphoreTake(xBufMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
                bool empty = (g_buf_count == 0);
                xSemaphoreGive(xBufMutex);
                if (empty) {
                    /* Idle detected: print message and re-enable producer and reset produced counter */
                    printf("[%6lu ms] Logger: IDLE state (no events for %u ms)\n", TIME_MS(), IDLE_TIMEOUT_MS);
                    g_idle_flag = pdFALSE;
                    g_produced_total = 0;
                    g_producer_active = pdTRUE;
                    continue;
                }
            }
        }

        /* Process up to ulCount events (cap by MAX_EVENTS_PER_BATCH) */
        uint32_t to_process = ulCount;
        if (to_process > MAX_EVENTS_PER_BATCH) to_process = MAX_EVENTS_PER_BATCH;

        size_t popped = buffer_pop_many(tmp, to_process);

        if (popped == 0) {
            /* Woke up but no items in buffer */
            printf("[%6lu ms] Logger: woke for %u notifications but buffer empty\n", TIME_MS(), (unsigned)ulCount);
            continue;
        }

        /* Print batch */
        printf("[%6lu ms] Logger: processing batch: %u events\n", TIME_MS(), (unsigned)popped);
        for (size_t i = 0; i < popped; i++) {
            printf("    [%6lu ms] LOG: id=%" PRIu32 " produced_at=%lu ms text=%s\n",
                   TIME_MS(),
                   tmp[i].id,
                   (unsigned long)(tmp[i].tick * portTICK_PERIOD_MS),
                   tmp[i].text);
        }

        /* Update statistics */
        g_total_events += popped;
        g_total_batches += 1;

        /* Notify StatsTask with a value (we encode popped in upper 16 bits and bit0 as flag) */
        if (xStatsTaskHandle != NULL) {
            uint32_t send_val = ((uint32_t)popped << 16) | (1u << 0);
            xTaskNotify(xStatsTaskHandle, send_val, eSetValueWithOverwrite);
        }
    }
}

/* StatsTask:
   - waits for notifications via xTaskNotifyWait
   - detects value notifications (bit0 set) -> reads count from upper bits
   - detects periodic report request (bit1 set) -> logs total statistics
*/
static void StatsTask(void *pvParameters)
{
    (void)pvParameters;
    for (;;) {
        uint32_t ulNotificationValue = 0;
        BaseType_t notified = xTaskNotifyWait(0x00, 0xFFFFFFFF, &ulNotificationValue, portMAX_DELAY);
        if (notified == pdTRUE) {
            /* If bit0 set => value present (encoded in upper 16 bits) */
            if (ulNotificationValue & (1u << 0)) {
                uint32_t count = (ulNotificationValue >> 16) & 0xFFFFu;
                printf("[%6lu ms] Stats: received report from Logger: %u events\n", TIME_MS(), (unsigned)count);
            }
            /* If bit1 set => periodic print request */
            if (ulNotificationValue & (1u << 1)) {
                printf("[%6lu ms] Stats: PERIODIC REPORT: total_events=%u total_batches=%u\n",
                       TIME_MS(), (unsigned)g_total_events, (unsigned)g_total_batches);
            }
        }
    }
}

/* --- app_main --- */
void app_main(void)
{
    /* Create buffer mutex first */
    xBufMutex = xSemaphoreCreateMutex();
    configASSERT(xBufMutex != NULL);

    /* Create timers (periodic stats timer and one-shot idle timer) */
    xStatsTimer = xTimerCreate("StatsTimer", pdMS_TO_TICKS(STATS_PERIOD_MS), pdTRUE, NULL, stats_timer_cb);
    xIdleTimer  = xTimerCreate("IdleTimer", pdMS_TO_TICKS(IDLE_TIMEOUT_MS), pdFALSE, NULL, idle_timer_cb);
    configASSERT(xStatsTimer != NULL && xIdleTimer != NULL);

    /* Start periodic timer; start idle one-shot as well so idle detection triggers if no events initially */
    xTimerStart(xStatsTimer, 0);
    xTimerStart(xIdleTimer, 0);

    /* Create tasks: create Logger and Stats tasks before Producer so notifications target valid handles */
    BaseType_t r;
    r = xTaskCreate(LoggerTask,   "LoggerTask",   4096, NULL, LOGGER_TASK_PRIO, &xLoggerTaskHandle);
    configASSERT(r == pdPASS);
    r = xTaskCreate(StatsTask,    "StatsTask",    4096, NULL, STATS_TASK_PRIO,  &xStatsTaskHandle);
    configASSERT(r == pdPASS);
    r = xTaskCreate(ProducerTask, "ProducerTask", 4096, NULL, PRODUCER_TASK_PRIO, &xProducerTaskHandle);
    configASSERT(r == pdPASS);

    /* Seed RNG for producer bursts */
    srand((unsigned int)TIME_MS());
    printf("Demo started: Producer, Logger, Stats. Timers: periodic %ums, idle %ums\n",
           STATS_PERIOD_MS, IDLE_TIMEOUT_MS);
}
