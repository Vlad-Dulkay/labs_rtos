#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <inttypes.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/stream_buffer.h"
#include "freertos/message_buffer.h"
#include "freertos/event_groups.h"
#include "freertos/timers.h"
#include "freertos/semphr.h"

/* ---------- CONFIG ---------- */
#define STREAM_BUFFER_SIZE      64
#define MESSAGE_BUFFER_SIZE     256

#define PRODUCER_PERIOD_MIN_MS  80
#define PRODUCER_PERIOD_MAX_MS  180
#define PRODUCER_BURST_MIN      1
#define PRODUCER_BURST_MAX      3

#define REPORT_PERIOD_MS        5000
#define OVERFLOW_CLEAR_MS       4000

#define LOGGER_BATCH_DELAY_MS   120

/* flood to force overflow: every FLOOD_EVERY_MS produce FLOOD_COUNT events without blocking */
#define FLOOD_EVERY_MS          3000
#define FLOOD_COUNT             200

#define TASK_STACK_SZ           4096

/* Event group bits */
#define BIT_LOG_ACTIVE   (1 << 0)  /* there is data in stream buffer */
#define BIT_REPORT_READY (1 << 1)  /* a new summary accepted/sent */
#define BIT_LOG_OVERFLOW (1 << 2)  /* overflow occurred */

/* ---------- TYPES ---------- */
typedef struct {
    uint32_t id;
    uint32_t ts_ms;
    uint8_t  type;
} raw_event_t;

typedef struct {
    uint32_t total_events;
    uint32_t batches;
    uint32_t last_batch_size;
    uint32_t uptime_ms;
} summary_t;

/* ---------- GLOBAL HANDLES ---------- */
static StreamBufferHandle_t xStreamBuf = NULL;
static MessageBufferHandle_t xMsgBuf = NULL;
static EventGroupHandle_t xEvents = NULL;

static TimerHandle_t xReportTimer = NULL;
static TimerHandle_t xOverflowClearTimer = NULL;

static TaskHandle_t xEventProducerHandle = NULL;
static TaskHandle_t xStreamLoggerHandle   = NULL;
static TaskHandle_t xMsgReporterHandle    = NULL;
static TaskHandle_t xSupervisorHandle     = NULL;

static SemaphoreHandle_t xPrintMutex = NULL;

/* ---------- SHARED COUNTERS ---------- */
static uint32_t g_total_produced = 0;
static uint32_t g_total_logged = 0;
static uint32_t g_total_batches = 0;

/* ---------- HELPERS ---------- */
#define TIME_MS() ((uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS))

static void safe_printf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    if (xPrintMutex && xSemaphoreTake(xPrintMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        vprintf(fmt, ap);
        xSemaphoreGive(xPrintMutex);
    } else {
        vprintf(fmt, ap);
    }
    va_end(ap);
}

/* Wrapper helpers to set/clear bits and print the full status each time */
static void print_event_bits(const char *who)
{
    if (xEvents == NULL) return;
    EventBits_t bits = xEventGroupGetBits(xEvents);
    safe_printf("[%6lu ms] EVENT_GROUP (%s): LOG_ACTIVE=%u REPORT_READY=%u LOG_OVERFLOW=%u (raw=0x%02x)\n",
                TIME_MS(),
                who,
                (bits & BIT_LOG_ACTIVE) ? 1 : 0,
                (bits & BIT_REPORT_READY) ? 1 : 0,
                (bits & BIT_LOG_OVERFLOW) ? 1 : 0,
                (unsigned)bits);
}

static void eg_set_bits(EventBits_t bits)
{
    if (xEvents == NULL) return;
    xEventGroupSetBits(xEvents, bits);
    /* print what changed */
    if (bits & BIT_LOG_ACTIVE) safe_printf("[%6lu ms] EVENT: set BIT_LOG_ACTIVE\n", TIME_MS());
    if (bits & BIT_REPORT_READY) safe_printf("[%6lu ms] EVENT: set BIT_REPORT_READY\n", TIME_MS());
    if (bits & BIT_LOG_OVERFLOW) safe_printf("[%6lu ms] EVENT: set BIT_LOG_OVERFLOW\n", TIME_MS());
    print_event_bits("after set");
}

static void eg_clear_bits(EventBits_t bits)
{
    if (xEvents == NULL) return;
    xEventGroupClearBits(xEvents, bits);
    /* print what changed */
    if (bits & BIT_LOG_ACTIVE) safe_printf("[%6lu ms] EVENT: cleared BIT_LOG_ACTIVE\n", TIME_MS());
    if (bits & BIT_REPORT_READY) safe_printf("[%6lu ms] EVENT: cleared BIT_REPORT_READY\n", TIME_MS());
    if (bits & BIT_LOG_OVERFLOW) safe_printf("[%6lu ms] EVENT: cleared BIT_LOG_OVERFLOW\n", TIME_MS());
    print_event_bits("after clear");
}

/* ---------- TIMER CALLBACKS ---------- */
static void report_timer_cb(TimerHandle_t t)
{
    (void)t;
    if (xMsgReporterHandle != NULL) {
        /* notify reporter (direct-to-task) */
        xTaskNotifyGive(xMsgReporterHandle);
        safe_printf("[%6lu ms] Timer: requested report -> notified MsgReporterTask\n", TIME_MS());
    }
}

static void overflow_clear_cb(TimerHandle_t t)
{
    (void)t;
    eg_clear_bits(BIT_LOG_OVERFLOW);
    safe_printf("[%6lu ms] Timer: overflow_clear_cb executed\n", TIME_MS());
}

/* ---------- TASKS ---------- */

/* Producer */
static void EventProducerTask(void *pv)
{
    (void)pv;
    uint32_t id = 1;
    uint32_t last_flood = TIME_MS();
    srand((unsigned)TIME_MS());

    for (;;) {
        /* normal small burst */
        int burst = PRODUCER_BURST_MIN + (rand() % (PRODUCER_BURST_MAX - PRODUCER_BURST_MIN + 1));
        for (int i = 0; i < burst; ++i) {
            raw_event_t ev = { .id = id++, .ts_ms = TIME_MS(), .type = (uint8_t)(rand() & 0x7F) };
            size_t wrote = xStreamBufferSend(xStreamBuf, &ev, sizeof(ev), 0); /* non-blocking */
            if (wrote == 0) {
                eg_set_bits(BIT_LOG_OVERFLOW);
                /* start/refresh timer to clear overflow later */
                xTimerStart(xOverflowClearTimer, 0);
                safe_printf("[%6lu ms] Producer: STREAM OVERFLOW on id=%" PRIu32 "\n", TIME_MS(), ev.id);
            } else {
                eg_set_bits(BIT_LOG_ACTIVE);
                g_total_produced++;
                safe_printf("[%6lu ms] Producer: pushed id=%" PRIu32 " (total_produced=%u)\n", TIME_MS(), ev.id, (unsigned)g_total_produced);
            }
        }

        /* Flood occasionally to force overflow */
        if ((TIME_MS() - last_flood) >= FLOOD_EVERY_MS) {
            safe_printf("[%6lu ms] Producer: START FLOOD of %d events to force overflow\n", TIME_MS(), FLOOD_COUNT);
            for (int k = 0; k < FLOOD_COUNT; ++k) {
                raw_event_t ev = { .id = id++, .ts_ms = TIME_MS(), .type = 0xFF };
                size_t wrote = xStreamBufferSend(xStreamBuf, &ev, sizeof(ev), 0);
                if (wrote == 0) {
                    eg_set_bits(BIT_LOG_OVERFLOW);
                    if ((k & 0x1F) == 0) safe_printf("[%6lu ms] Producer: flood overflow observed at id=%" PRIu32 "\n", TIME_MS(), ev.id);
                } else {
                    eg_set_bits(BIT_LOG_ACTIVE);
                    g_total_produced++;
                }
            }
            last_flood = TIME_MS();
            safe_printf("[%6lu ms] Producer: END FLOOD (total_produced=%u)\n", TIME_MS(), (unsigned)g_total_produced);
            /* start overflow clear timer (if overflow happened it will clear it later) */
            xTimerStart(xOverflowClearTimer, 0);
        }

        uint32_t pause = PRODUCER_PERIOD_MIN_MS + (rand() % (PRODUCER_PERIOD_MAX_MS - PRODUCER_PERIOD_MIN_MS + 1));
        vTaskDelay(pdMS_TO_TICKS(pause));
    }
}

/* Logger: read stream buffer in batches, print, update counters, clear LOG_ACTIVE when empty */
static void StreamLoggerTask(void *pv)
{
    (void)pv;
    uint8_t recv_buf[STREAM_BUFFER_SIZE];

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(LOGGER_BATCH_DELAY_MS));

        size_t bytes = xStreamBufferReceive(xStreamBuf, recv_buf, sizeof(recv_buf), pdMS_TO_TICKS(100));
        if (bytes == 0) {
            /* if buffer empty, clear active bit */
            if (xStreamBufferBytesAvailable(xStreamBuf) == 0) {
                eg_clear_bits(BIT_LOG_ACTIVE);
            }
            continue;
        }

        size_t offset = 0;
        uint32_t batch_cnt = 0;
        while (offset + sizeof(raw_event_t) <= bytes) {
            raw_event_t ev;
            memcpy(&ev, &recv_buf[offset], sizeof(ev));
            offset += sizeof(ev);
            safe_printf("[%6lu ms] Logger: RAW id=%" PRIu32 " ts=%lu type=%u\n", TIME_MS(), ev.id, (unsigned long)ev.ts_ms, ev.type);
            batch_cnt++;
            g_total_logged++;
        }
        g_total_batches++;

        safe_printf("[%6lu ms] Logger: processed batch=%u (total_logged=%u)\n", TIME_MS(), (unsigned)batch_cnt, (unsigned)g_total_logged);

        if (xStreamBufferBytesAvailable(xStreamBuf) == 0) {
            eg_clear_bits(BIT_LOG_ACTIVE);
            safe_printf("[%6lu ms] Logger: stream buffer EMPTY -> cleared BIT_LOG_ACTIVE\n", TIME_MS());
        }
    }
}

/* Reporter: notified by timer (direct-to-task). Builds summary and sends to Supervisor via message buffer.
   After successful send sets REPORT_READY bit (and prints).
*/
static void MsgReporterTask(void *pv)
{
    (void)pv;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY); /* wait for timer notify */

        summary_t s;
        s.total_events = g_total_logged;
        s.batches = g_total_batches;
        s.last_batch_size = 0;
        s.uptime_ms = TIME_MS();

        size_t sent = xMessageBufferSend(xMsgBuf, &s, sizeof(s), pdMS_TO_TICKS(200));
        if (sent == sizeof(s)) {
            eg_set_bits(BIT_REPORT_READY);
            safe_printf("[%6lu ms] Reporter: summary sent to MessageBuffer (total=%u batches=%u)\n", TIME_MS(), (unsigned)s.total_events, (unsigned)s.batches);
        } else {
            safe_printf("[%6lu ms] Reporter: failed to send summary (msgbuf full)\n", TIME_MS());
        }
    }
}

/* Supervisor: monitors bits and reads summaries from message buffer; prints and clears REPORT_READY */
static void SupervisorTask(void *pv)
{
    (void)pv;
    summary_t in;
    uint32_t last_print = 0;

    for (;;) {
        /* Periodically print full event group state (every 2s) for visibility */
        if ((TIME_MS() - last_print) >= 2000) {
            print_event_bits("Supervisor periodic");
            last_print = TIME_MS();
        }

        /* If overflow bit set, print immediate alert (we also print in set helper) */
        EventBits_t bits = xEventGroupGetBits(xEvents);
        if (bits & BIT_LOG_OVERFLOW) {
            safe_printf("[%6lu ms] Supervisor: ALERT - LOG_OVERFLOW is set!\n", TIME_MS());
        }

        size_t r = xMessageBufferReceive(xMsgBuf, &in, sizeof(in), pdMS_TO_TICKS(1000));
        if (r == sizeof(in)) {
            safe_printf("[%6lu ms] Supervisor: Received SUMMARY total=%u batches=%u uptime=%ums\n",
                        TIME_MS(), (unsigned)in.total_events, (unsigned)in.batches, (unsigned)in.uptime_ms);
            eg_clear_bits(BIT_REPORT_READY);
            safe_printf("[%6lu ms] Supervisor: processed summary and cleared REPORT_READY\n", TIME_MS());
        }
    }
}

/* ---------- app_main ---------- */
void app_main(void)
{
    xPrintMutex = xSemaphoreCreateMutex();

    xStreamBuf = xStreamBufferCreate(STREAM_BUFFER_SIZE, 1);
    xMsgBuf   = xMessageBufferCreate(MESSAGE_BUFFER_SIZE);
    xEvents   = xEventGroupCreate();

    if (!xStreamBuf || !xMsgBuf || !xEvents) {
        safe_printf("IPC primitives creation FAILED\n");
        return;
    }

    xReportTimer = xTimerCreate("ReportTimer", pdMS_TO_TICKS(REPORT_PERIOD_MS), pdTRUE, NULL, report_timer_cb);
    xOverflowClearTimer = xTimerCreate("OverflowClear", pdMS_TO_TICKS(OVERFLOW_CLEAR_MS), pdFALSE, NULL, overflow_clear_cb);

    if (!xReportTimer || !xOverflowClearTimer) {
        safe_printf("Timer creation FAILED\n");
        return;
    }

    xTimerStart(xReportTimer, 0);

    /* Create tasks in consumer-first order */
    xTaskCreate(StreamLoggerTask, "StreamLogger", TASK_STACK_SZ, NULL, 3, &xStreamLoggerHandle);
    xTaskCreate(MsgReporterTask,  "MsgReporter",  TASK_STACK_SZ, NULL, 2, &xMsgReporterHandle);
    xTaskCreate(SupervisorTask,   "Supervisor",   TASK_STACK_SZ, NULL, 2, &xSupervisorHandle);
    xTaskCreate(EventProducerTask,"Producer",     TASK_STACK_SZ, NULL, 1, &xEventProducerHandle);

    safe_printf("Demo started: StreamBuffer/MessageBuffer/EventGroup (overflow demo + bit prints)\n");
}