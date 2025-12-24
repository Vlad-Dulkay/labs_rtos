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
/* Size of stream buffer (bytes). Small on purpose to demonstrate overflow. */
#define STREAM_BUFFER_SIZE      64
#define MESSAGE_BUFFER_SIZE     256

/* Producer timing parameters (randomized burst pause) */
#define PRODUCER_PERIOD_MIN_MS  80
#define PRODUCER_PERIOD_MAX_MS  180
#define PRODUCER_BURST_MIN      1
#define PRODUCER_BURST_MAX      3

/* Reporter / Overflow timers */
#define REPORT_PERIOD_MS        5000
#define OVERFLOW_CLEAR_MS       4000

/* Logger accumulation delay (allow stream bytes to accumulate) */
#define LOGGER_BATCH_DELAY_MS   120

/* Flood: force overflow occasionally by writing many items without blocking */
#define FLOOD_EVERY_MS          3000
#define FLOOD_COUNT             200

#define TASK_STACK_SZ           4096

/* Event group bit definitions:
   - BIT_LOG_ACTIVE  : stream buffer has data (logger should run)
   - BIT_REPORT_READY: reporter produced a summary available in message buffer
   - BIT_LOG_OVERFLOW : producer detected stream-buffer overflow
*/
#define BIT_LOG_ACTIVE   (1 << 0)
#define BIT_REPORT_READY (1 << 1)
#define BIT_LOG_OVERFLOW (1 << 2)

/* ---------- TYPES ---------- */
/* Raw event (packed) that Producer writes to the stream buffer */
typedef struct {
    uint32_t id;
    uint32_t ts_ms;
    uint8_t  type;
} raw_event_t;

/* Summary structure sent via message buffer to Supervisor */
typedef struct {
    uint32_t total_events;
    uint32_t batches;
    uint32_t last_batch_size;
    uint32_t uptime_ms;
} summary_t;

/* ---------- GLOBAL HANDLES ---------- */
/* IPC primitives */
static StreamBufferHandle_t xStreamBuf = NULL;
static MessageBufferHandle_t xMsgBuf = NULL;
static EventGroupHandle_t xEvents = NULL;

/* Software timers */
static TimerHandle_t xReportTimer = NULL;
static TimerHandle_t xOverflowClearTimer = NULL;

/* Task handles (for direct-to-task notifications if needed) */
static TaskHandle_t xEventProducerHandle = NULL;
static TaskHandle_t xStreamLoggerHandle   = NULL;
static TaskHandle_t xMsgReporterHandle    = NULL;
static TaskHandle_t xSupervisorHandle     = NULL;

/* small mutex to serialize printing (cleaner logs) */
static SemaphoreHandle_t xPrintMutex = NULL;

/* ---------- SHARED COUNTERS (simple state for demo) ---------- */
static uint32_t g_total_produced = 0;
static uint32_t g_total_logged = 0;
static uint32_t g_total_batches = 0;

/* ---------- HELPERS ---------- */
#define TIME_MS() ((uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS))

/* Thread-safe printf wrapper (attempts to take mutex, falling back if unavailable) */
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

/* ---------- Event-group helpers ----------
   These wrappers set/clear bits and also print the entire event-group state,
   so the demo shows when each bit changes.
*/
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
    if (bits & BIT_LOG_ACTIVE) safe_printf("[%6lu ms] EVENT: set BIT_LOG_ACTIVE\n", TIME_MS());
    if (bits & BIT_REPORT_READY) safe_printf("[%6lu ms] EVENT: set BIT_REPORT_READY\n", TIME_MS());
    if (bits & BIT_LOG_OVERFLOW) safe_printf("[%6lu ms] EVENT: set BIT_LOG_OVERFLOW\n", TIME_MS());
    print_event_bits("after set");
}

static void eg_clear_bits(EventBits_t bits)
{
    if (xEvents == NULL) return;
    xEventGroupClearBits(xEvents, bits);
    if (bits & BIT_LOG_ACTIVE) safe_printf("[%6lu ms] EVENT: cleared BIT_LOG_ACTIVE\n", TIME_MS());
    if (bits & BIT_REPORT_READY) safe_printf("[%6lu ms] EVENT: cleared BIT_REPORT_READY\n", TIME_MS());
    if (bits & BIT_LOG_OVERFLOW) safe_printf("[%6lu ms] EVENT: cleared BIT_LOG_OVERFLOW\n", TIME_MS());
    print_event_bits("after clear");
}

/* ---------- TIMER CALLBACKS ---------- */

/* Periodic timer: notify reporter task to build a summary (direct-to-task notify) */
static void report_timer_cb(TimerHandle_t t)
{
    (void)t;
    if (xMsgReporterHandle != NULL) {
        xTaskNotifyGive(xMsgReporterHandle); /* direct notify to reporter */
        safe_printf("[%6lu ms] Timer: requested report -> notified MsgReporterTask\n", TIME_MS());
    }
}

/* One-shot timer: clears overflow event bit after timeout (demonstration) */
static void overflow_clear_cb(TimerHandle_t t)
{
    (void)t;
    eg_clear_bits(BIT_LOG_OVERFLOW);
    safe_printf("[%6lu ms] Timer: overflow_clear_cb executed\n", TIME_MS());
}

/* ---------- TASKS ---------- */

/* EventProducerTask
   - periodically produces small bursts of raw_event_t structures
   - writes bytes into a stream buffer using xStreamBufferSend (non-blocking)
   - sets BIT_LOG_ACTIVE when writes succeed
   - when stream buffer is full (send returns 0) sets BIT_LOG_OVERFLOW and starts overflow-clear timer
   - occasionally triggers a big flood (FLOOD_COUNT items) to deliberately cause overflow for demo
*/
static void EventProducerTask(void *pv)
{
    (void)pv;
    uint32_t id = 1;
    uint32_t last_flood = TIME_MS();
    srand((unsigned)TIME_MS());

    for (;;) {
        /* Normal small burst */
        int burst = PRODUCER_BURST_MIN + (rand() % (PRODUCER_BURST_MAX - PRODUCER_BURST_MIN + 1));
        for (int i = 0; i < burst; ++i) {
            raw_event_t ev = { .id = id++, .ts_ms = TIME_MS(), .type = (uint8_t)(rand() & 0x7F) };
            /* try to send without blocking (timeout 0) */
            size_t wrote = xStreamBufferSend(xStreamBuf, &ev, sizeof(ev), 0);
            if (wrote == 0) {
                /* overflow: set event bit and schedule overflow-clear */
                eg_set_bits(BIT_LOG_OVERFLOW);
                xTimerStart(xOverflowClearTimer, 0);
                safe_printf("[%6lu ms] Producer: STREAM OVERFLOW on id=%" PRIu32 "\n", TIME_MS(), ev.id);
            } else {
                /* success: mark active and increment counters */
                eg_set_bits(BIT_LOG_ACTIVE);
                g_total_produced++;
                safe_printf("[%6lu ms] Producer: pushed id=%" PRIu32 " (total_produced=%u)\n", TIME_MS(), ev.id, (unsigned)g_total_produced);
            }
        }

        /* Flood occasionally to force overflow (demo) */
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
            xTimerStart(xOverflowClearTimer, 0);
        }

        /* Sleep a randomized pause between bursts */
        uint32_t pause = PRODUCER_PERIOD_MIN_MS + (rand() % (PRODUCER_PERIOD_MAX_MS - PRODUCER_PERIOD_MIN_MS + 1));
        vTaskDelay(pdMS_TO_TICKS(pause));
    }
}

/* StreamLoggerTask
   - periodically wakes and reads available bytes from stream buffer into recv_buf
   - parses raw_event_t structures from the received byte stream
   - logs events, updates counters, and clears BIT_LOG_ACTIVE when buffer becomes empty
*/
static void StreamLoggerTask(void *pv)
{
    (void)pv;
    uint8_t recv_buf[STREAM_BUFFER_SIZE];

    for (;;) {
        /* small delay to allow accumulation of bytes */
        vTaskDelay(pdMS_TO_TICKS(LOGGER_BATCH_DELAY_MS));

        /* try to receive up to recv_buf bytes; wait up to 100 ms if none */
        size_t bytes = xStreamBufferReceive(xStreamBuf, recv_buf, sizeof(recv_buf), pdMS_TO_TICKS(100));
        if (bytes == 0) {
            /* if buffer empty, clear LOG_ACTIVE bit for coordination */
            if (xStreamBufferBytesAvailable(xStreamBuf) == 0) {
                eg_clear_bits(BIT_LOG_ACTIVE);
            }
            continue;
        }

        /* parse raw_event_t items */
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

        /* clear LOG_ACTIVE if buffer is now empty */
        if (xStreamBufferBytesAvailable(xStreamBuf) == 0) {
            eg_clear_bits(BIT_LOG_ACTIVE);
            safe_printf("[%6lu ms] Logger: stream buffer EMPTY -> cleared BIT_LOG_ACTIVE\n", TIME_MS());
        }
    }
}

/* MsgReporterTask
   - waits for a direct-to-task notification from the periodic timer (ulTaskNotifyTake)
   - builds a summary and sends it to Supervisor via message buffer
   - sets BIT_REPORT_READY when summary is posted
*/
static void MsgReporterTask(void *pv)
{
    (void)pv;
    for (;;) {
        /* Wait until timer notifies (direct-to-task notify) */
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

        /* Build summary and post */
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

/* SupervisorTask
   - periodically prints the whole event-group state for monitoring
   - reacts to BIT_LOG_OVERFLOW (prints alert)
   - reads summary from message buffer and clears BIT_REPORT_READY after processing
*/
static void SupervisorTask(void *pv)
{
    (void)pv;
    summary_t in;
    uint32_t last_print = 0;

    for (;;) {
        if ((TIME_MS() - last_print) >= 2000) {
            print_event_bits("Supervisor periodic");
            last_print = TIME_MS();
        }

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
    /* create mutex for printing */
    xPrintMutex = xSemaphoreCreateMutex();

    /* create IPC primitives */
    xStreamBuf = xStreamBufferCreate(STREAM_BUFFER_SIZE, 1); /* trigger level 1 */
    xMsgBuf   = xMessageBufferCreate(MESSAGE_BUFFER_SIZE);
    xEvents   = xEventGroupCreate();

    if (!xStreamBuf || !xMsgBuf || !xEvents) {
        safe_printf("IPC primitives creation FAILED\n");
        return;
    }

    /* create timers */
    xReportTimer = xTimerCreate("ReportTimer", pdMS_TO_TICKS(REPORT_PERIOD_MS), pdTRUE, NULL, report_timer_cb);
    xOverflowClearTimer = xTimerCreate("OverflowClear", pdMS_TO_TICKS(OVERFLOW_CLEAR_MS), pdFALSE, NULL, overflow_clear_cb);

    if (!xReportTimer || !xOverflowClearTimer) {
        safe_printf("Timer creation FAILED\n");
        return;
    }

    /* start periodic report timer; overflow timer started on-demand when overflow occurs */
    xTimerStart(xReportTimer, 0);

    /* create consumer tasks first so handles are valid when producer starts */
    xTaskCreate(StreamLoggerTask, "StreamLogger", TASK_STACK_SZ, NULL, 3, &xStreamLoggerHandle);
    xTaskCreate(MsgReporterTask,  "MsgReporter",  TASK_STACK_SZ, NULL, 2, &xMsgReporterHandle);
    xTaskCreate(SupervisorTask,   "Supervisor",   TASK_STACK_SZ, NULL, 2, &xSupervisorHandle);
    xTaskCreate(EventProducerTask,"Producer",     TASK_STACK_SZ, NULL, 1, &xEventProducerHandle);

    safe_printf("Demo started: StreamBuffer/MessageBuffer/EventGroup (overflow demo + bit prints)\n");
}
