#include <stdio.h>
#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "sdkconfig.h"

/* ===== Sensor data type =====
   This is the message payload that Producer will send into the queue
   and Consumer will receive. It matches the required variant:
   struct { uint32_t id; float temp; }
*/
typedef struct
{
    uint32_t id;
    float    temp;
} SensorData_t;

/* ===== Settings =====
   QUEUE_LEN: number of elements the queue can hold
   SEND_TIMEOUT_MS: maximum time Producer will block when queue is full
   RECV_TIMEOUT_MS: maximum time Consumer will block waiting for data
*/
#define QUEUE_LEN        10
#define SEND_TIMEOUT_MS  200   /* Producer timeout for xQueueSend (ms) */
#define RECV_TIMEOUT_MS  1000  /* Consumer timeout for xQueueReceive (ms) */

static QueueHandle_t xQueue = NULL;

static void vProducer(void* pvParameters);
static void vConsumer(void* pvParameters);

/* ===== app_main =====
   Create queue and two tasks: Producer and Consumer.
   The tasks have different priorities (Producer=2, Consumer=1) but that is adjustable.
*/
void app_main(void)
{
    printf("Lab3 Sensor Queue START\n");

    /* Create the queue that will hold SensorData_t items */
    xQueue = xQueueCreate(QUEUE_LEN, sizeof(SensorData_t));
    configASSERT(xQueue != NULL);

    /* Create Producer task.
       The Producer tries to send with a timeout of SEND_TIMEOUT_MS (converted to ticks).
       If the queue is full and the timeout elapses, the send fails (we print "QUEUE FULL").
    */
    configASSERT(
        xTaskCreate(
            vProducer,
            "SensorProducer",
            2048,
            NULL,
            2,      /* priority */
            NULL
        ) == pdPASS
    );

    /* Create Consumer task.
       The Consumer waits up to RECV_TIMEOUT_MS for a message.
       If no message arrives within that timeout, it prints "TIMEOUT".
    */
    configASSERT(
        xTaskCreate(
            vConsumer,
            "SensorConsumer",
            2048,
            NULL,
            1,      /* lower priority than producer */
            NULL
        ) == pdPASS
    );
}

/* ===== Producer Task =====
   Generates SensorData_t messages and sends them to the queue.

   Behavior:
   - sensor.id and sensor.temp are incremented/updated each loop.
   - attempt to send with xQueueSend(..., pdMS_TO_TICKS(SEND_TIMEOUT_MS)).
   - sleep between iterations with vTaskDelay(pdMS_TO_TICKS(500)) to simulate sensor update rate.
*/
static void vProducer(void* pvParameters)
{
    (void)pvParameters;

    SensorData_t sensor;
    sensor.id = 1;
    sensor.temp = 25.0f;

    for (;;)
    {
        /* Try to send to queue with specified timeout (non-blocking beyond timeout) */
        if (xQueueSend(xQueue, &sensor, pdMS_TO_TICKS(SEND_TIMEOUT_MS)) == pdPASS)
        {
            printf("[Producer] Sensor ID=%lu Temp=%.2f C\n",
                   (unsigned long)sensor.id,
                   sensor.temp);
        }
        else
        {
            /* The send timed out (queue full for SEND_TIMEOUT_MS) */
            printf("[Producer] QUEUE FULL\n");
        }

        /* Update sensor values for next message (simulation) */
        sensor.id++;
        sensor.temp += 0.5f;
        if (sensor.temp > 30.0f)
            sensor.temp = 25.0f;

        /* Wait some time before producing next sample */
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}

/* ===== Consumer Task =====
   Receives SensorData_t messages from the queue.

   Behavior:
   - Blocks up to RECV_TIMEOUT_MS waiting for a message.
   - If a message is received within the timeout, prints data.
   - If no message within timeout, prints "TIMEOUT".
*/
static void vConsumer(void* pvParameters)
{
    (void)pvParameters;

    SensorData_t sensor;

    for (;;)
    {
        /* Wait for an item up to RECV_TIMEOUT_MS */
        if (xQueueReceive(xQueue, &sensor, pdMS_TO_TICKS(RECV_TIMEOUT_MS)) == pdPASS)
        {
            /* Successfully received one sensor message from the queue */
            printf("[Consumer] Sensor ID=%lu Temp=%.2f C\n",
                   (unsigned long)sensor.id,
                   sensor.temp);
        }
        else
        {
            /* No item received in RECV_TIMEOUT_MS */
            printf("[Consumer] TIMEOUT\n");
        }
    }
}
