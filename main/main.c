#include <stdio.h>
#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "sdkconfig.h"

/* ===== Sensor data type ===== */
typedef struct
{
    uint32_t id;
    float    temp;
} SensorData_t;

/* ===== Settings ===== */
#define QUEUE_LEN        10
#define SEND_TIMEOUT_MS  200
#define RECV_TIMEOUT_MS  1000

static QueueHandle_t xQueue = NULL;

static void vProducer(void* pvParameters);
static void vConsumer(void* pvParameters);

/* ===== app_main ===== */
void app_main(void)
{
    printf("Lab3 Sensor Queue START\n");

    /* Create queue */
    xQueue = xQueueCreate(QUEUE_LEN, sizeof(SensorData_t));
    configASSERT(xQueue != NULL);

    /* Producer task */
    configASSERT(
        xTaskCreate(
            vProducer,
            "SensorProducer",
            2048,
            NULL,
            2,
            NULL
        ) == pdPASS
    );

    /* Consumer task */
    configASSERT(
        xTaskCreate(
            vConsumer,
            "SensorConsumer",
            2048,
            NULL,
            1,
            NULL
        ) == pdPASS
    );
}

/* ===== Producer Task ===== */
static void vProducer(void* pvParameters)
{
    (void)pvParameters;

    SensorData_t sensor;
    sensor.id = 1;
    sensor.temp = 25.0f;

    for (;;)
    {
        if (xQueueSend(xQueue, &sensor, pdMS_TO_TICKS(SEND_TIMEOUT_MS)) == pdPASS)
        {
            printf("[Producer] Sensor ID=%lu Temp=%.2f C\n",
                   (unsigned long)sensor.id,
                   sensor.temp);
        }
        else
        {
            printf("[Producer] QUEUE FULL\n");
        }

        /* Imitation of sensor update */
        sensor.id++;
        sensor.temp += 0.5f;
        if (sensor.temp > 30.0f)
            sensor.temp = 25.0f;

        vTaskDelay(pdMS_TO_TICKS(500));
    }
}

/* ===== Consumer Task ===== */
static void vConsumer(void* pvParameters)
{
    (void)pvParameters;

    SensorData_t sensor;

    for (;;)
    {
        if (xQueueReceive(xQueue, &sensor, pdMS_TO_TICKS(RECV_TIMEOUT_MS)) == pdPASS)
        {
            printf("[Consumer] Sensor ID=%lu Temp=%.2f C\n",
                   (unsigned long)sensor.id,
                   sensor.temp);
        }
        else
        {
            printf("[Consumer] TIMEOUT\n");
        }
    }
}
