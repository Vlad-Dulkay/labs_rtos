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

typedef struct {
    char     name[12];
    uint32_t iter;
    uint32_t checksum;
    uint32_t delayTicksOrCycles;
    uint32_t seed;
    char     line1[BURST_MAX][64];
    uint8_t  bcnt;
} task_context_t;

typedef struct {
    run_mode_t mode;
    uint8_t    burstCount;
    uint32_t   baseDelayMs;
    uint32_t   baseCycles;
} profile_t;

static inline void busy_loop(uint32_t cycles)
{
    volatile uint32_t x = 0;
    for (uint32_t i = 0; i < cycles; ++i) {
        x += i;
    }
    (void)x;
}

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

static uint32_t checksum_update(uint32_t iter, uint32_t seed)
{
    uint8_t buf[8];
    memcpy(buf, &iter, 4);
    memcpy(buf + 4, &seed, 4);
    return (uint32_t)crc8_sae_j1850(buf, sizeof(buf));
}

static void burst_flush(task_context_t* ctx)
{
    for (uint8_t k = 0; k < ctx->bcnt; ++k) {
        printf("%s\n", ctx->line1[k]);
    }
    ctx->bcnt = 0;
}

static void vWorker(void* arg)
{
    int i = (int)(uintptr_t)arg;

    task_context_t* ctx = pvPortMalloc(sizeof(task_context_t));
    profile_t* prof = pvPortMalloc(sizeof(profile_t));
    configASSERT(ctx && prof);

    memset(ctx, 0, sizeof(*ctx));
    snprintf(ctx->name, sizeof(ctx->name), "T%02d_%d", IDX, i);
    ctx->seed = IDX;

    prof->mode = MODE_BUSY;
    prof->burstCount = 3;
    prof->baseDelayMs = 0;
    prof->baseCycles = BASE_CYCLES;

    vTaskSetThreadLocalStoragePointer(NULL, TLS_IDX_V1, ctx);
    vTaskSetThreadLocalStoragePointer(NULL, TLS_IDX_V2, prof);

    uint32_t Ni = 10 * NTASKS + IDX;

    for (uint32_t n = 0; n < Ni; ++n) {
        ctx->iter++;
        ctx->checksum = checksum_update(ctx->iter, ctx->seed);

        TickType_t tick = xTaskGetTickCount();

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
        if (ctx->bcnt >= prof->burstCount || ctx->bcnt >= BURST_MAX) {
            burst_flush(ctx);
        }

        uint32_t cyc = prof->baseCycles + STEP_CYCLES * i;
        ctx->delayTicksOrCycles = cyc;
        busy_loop(cyc);
        taskYIELD();
    }

    if (ctx->bcnt) {
        burst_flush(ctx);
    }

    printf("Task finished %s\n", ctx->name);

    vPortFree(ctx);
    vPortFree(prof);

    vTaskSetThreadLocalStoragePointer(NULL, TLS_IDX_V1, NULL);
    vTaskSetThreadLocalStoragePointer(NULL, TLS_IDX_V2, NULL);

    vTaskDelete(NULL);
}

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
