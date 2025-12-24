#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"

#define IDX             3
#define NTASKS          3
#define TLS_IDX_V1      1
#define TLS_IDX_V2      0
#define BASE_CYCLES     19600UL
#define STEP_CYCLES     800UL
#define BURST_MAX       4

typedef enum { MODE_DELAY = 0, MODE_BUSY = 1 } run_mode_t;

/* Task-local context that stores runtime state, buffers and counters */
typedef struct {
    char     name[12];                    /* task name */
    uint32_t iter;                        /* iteration counter */
    uint32_t checksum;                    /* checksum computed each iteration */
    uint32_t delayTicksOrCycles;          /* chosen delay (ticks or cycles) */
    uint32_t seed;                        /* seed used for checksum */
    char     line1[BURST_MAX][64];        /* burst buffer for batched print lines */
    uint8_t  bcnt;                        /* number of buffered lines */
} task_context_t;

/* Profile/configuration stored in TLS slot V2 */
typedef struct {
    run_mode_t mode;                      /* run mode: busy or delay */
    uint8_t    burstCount;                /* how many lines to batch before flush */
    uint32_t   baseDelayMs;               /* base delay in ms (if used) */
    uint32_t   baseCycles;                /* base busy-loop cycles */
} profile_t;

/* Small CPU-burning busy loop used for 'busy' mode delays */
static inline void busy_loop(uint32_t cycles)
{
    volatile uint32_t x = 0;
    for (uint32_t i = 0; i < cycles; ++i) {
        x += i;
    }
    (void)x; /* avoid compiler optimizing x away */
}

/* crc8 SAE J1850 implementation (bytewise) returning 8-bit CRC */
static uint8_t crc8_sae_j1850(const uint8_t* data, size_t len)
{
    uint8_t crc = 0xFF;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (uint8_t b = 0; b < 8; ++b) {
            if (crc & 0x80) crc = (uint8_t)((crc << 1) ^ 0x1D);
            else crc <<= 1;
        }
    }
    return (uint8_t)(crc ^ 0xFF);
}

/* Combine iter and seed into a small buffer and return CRC as 32-bit value */
static uint32_t checksum_update(uint32_t iter, uint32_t seed)
{
    uint8_t buf[8];
    memcpy(buf, &iter, 4);
    memcpy(buf + 4, &seed, 4);
    return (uint32_t)crc8_sae_j1850(buf, sizeof(buf));
}

/* Flush the accumulated burst lines to stdout and reset the counter */
static void burst_flush(task_context_t* ctx)
{
    for (uint8_t k = 0; k < ctx->bcnt; ++k) {
        printf("%s\n", ctx->line1[k]);
    }
    ctx->bcnt = 0;
}

/* Worker task function:
   - allocates task-local context (task_context_t) and profile (profile_t)
   - stores pointers in TLS slots (TLS_IDX_V1, TLS_IDX_V2)
   - runs Ni iterations, buffering lines and printing them in bursts
   - uses busy_loop for 'busy' mode delay
   - frees TLS memory and clears TLS before deleting itself
*/
static void vWorker(void* arg)
{
    /* task index passed via pvParameters */
    int i = (int)(uintptr_t)arg;

    /* allocate TLS structures on heap */
    task_context_t* ctx = pvPortMalloc(sizeof(task_context_t));
    profile_t* prof = pvPortMalloc(sizeof(profile_t));
    configASSERT(ctx && prof);

    /* initialize context and profile */
    memset(ctx, 0, sizeof(*ctx));
    snprintf(ctx->name, sizeof(ctx->name), "T%02d_%d", IDX, i);
    ctx->seed = IDX; /* use variant-specific seed */

    prof->mode = MODE_BUSY;         /* this variant uses busy mode */
    prof->burstCount = 3;           /* buffer 3 lines before flushing (burst) */
    prof->baseDelayMs = 0;
    prof->baseCycles = BASE_CYCLES;

    /* store pointers in task-local storage (TLS) so other code can access if needed */
    vTaskSetThreadLocalStoragePointer(NULL, TLS_IDX_V1, ctx);
    vTaskSetThreadLocalStoragePointer(NULL, TLS_IDX_V2, prof);

    /* compute number of iterations Ni according to specification:
       Ni = 10 * Ntasks + IDX
       With NTASKS = 3 and IDX = 3, Ni = 10*3 + 3 = 33
    */
    uint32_t Ni = 10 * NTASKS + IDX;

    for (uint32_t n = 0; n < Ni; ++n) {
        /* increment iteration counter and update checksum using iter and seed */
        ctx->iter++;
        ctx->checksum = checksum_update(ctx->iter, ctx->seed);

        /* capture current tick for logging */
        TickType_t tick = xTaskGetTickCount();

        /* format a line into the burst buffer (do not print immediately) */
        snprintf(
            ctx->line1[ctx->bcnt],
            sizeof(ctx->line1[0]),
            "[Task %s] Tick:%lu Iter:%lu Sum:0x%08lX",
            ctx->name,
            (unsigned long)tick,
            (unsigned long)ctx->iter,
            (unsigned long)ctx->checksum
        );

        ctx->bcnt++;
        /* if burst buffer full according to profile, flush the buffered lines */
        if (ctx->bcnt >= prof->burstCount || ctx->bcnt >= BURST_MAX) {
            burst_flush(ctx);
        }

        /* compute busy-loop cycles based on base and step per task index */
        uint32_t cyc = prof->baseCycles + STEP_CYCLES * i;
        ctx->delayTicksOrCycles = cyc;

        /* busy delay */
        busy_loop(cyc);

        /* voluntarily yield CPU to allow other tasks to run */
        taskYIELD();
    }

    /* flush any remaining buffered lines before finishing */
    if (ctx->bcnt) {
        burst_flush(ctx);
    }

    printf("Task finished %s\n", ctx->name);

    /* Clear TLS pointers first to avoid dangling TLS references (safer order) */
    vTaskSetThreadLocalStoragePointer(NULL, TLS_IDX_V1, NULL);
    vTaskSetThreadLocalStoragePointer(NULL, TLS_IDX_V2, NULL);

    /* free TLS-allocated memory */
    vPortFree(ctx);
    vPortFree(prof);

    /* delete self */
    vTaskDelete(NULL);
}

/* Application entry: create NTASKS worker tasks */
void app_main(void)
{
    for (int i = 0; i < NTASKS; ++i) {
        BaseType_t ok = xTaskCreate(
            vWorker,
            "Task",
            2048,
            (void*)(uintptr_t)i,
            tskIDLE_PRIORITY + 1,
            NULL
        );
        configASSERT(ok == pdPASS);
    }
}
