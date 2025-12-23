#include <stdio.h>
#include <stdlib.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

/* --- CONFIGURATION --- */
#define MAX_PARKING_SLOTS   3
#define NUM_CARS            5
#define PARKING_TIME_MS  1000

/* --- GLOBALS --- */
SemaphoreHandle_t xParkingSemaphore;

/* --- HELPER MACRO --- */
#define TIME_MS() (xTaskGetTickCount() * portTICK_PERIOD_MS)

/* --- TASK FUNCTION --- */
void vCarTask(void *pvParameters)
{
    int car_id = (int) pvParameters;

    vTaskDelay(pdMS_TO_TICKS((rand() % 500) + 100));

    for (;;)
    {
        printf("[%6lu ms] Car %d arrived, trying to park...\n",
               TIME_MS(), car_id);

        if (xSemaphoreTake(xParkingSemaphore, 0) == pdFALSE)
        {
            printf("[%6lu ms] >>> Car %d WAITING — parking full\n",
                   TIME_MS(), car_id);
            xSemaphoreTake(xParkingSemaphore, portMAX_DELAY);
        }

        uint32_t park_start = TIME_MS();
        printf("[%6lu ms]     Car %d PARKED\n",
               park_start, car_id);

        vTaskDelay(pdMS_TO_TICKS(PARKING_TIME_MS));

        uint32_t park_end = TIME_MS();
        printf("[%6lu ms]     Car %d LEFT (parked %lu ms)\n",
               park_end, car_id, park_end - park_start);

        xSemaphoreGive(xParkingSemaphore);

        vTaskDelay(pdMS_TO_TICKS(2000 + (rand() % 1000)));
    }
}

/* --- MAIN ENTRY POINT --- */
void app_main(void)
{
    srand((unsigned int) xTaskGetTickCount());

    printf("\n=== Parking simulation started ===\n");
    printf("Slots: %d | Cars: %d | Parking time: %d ms\n\n",
           MAX_PARKING_SLOTS, NUM_CARS, PARKING_TIME_MS);

    xParkingSemaphore = xSemaphoreCreateCounting(
        MAX_PARKING_SLOTS,
        MAX_PARKING_SLOTS
    );

    if (xParkingSemaphore == NULL)
    {
        printf("ERROR: Failed to create semaphore\n");
        return;
    }

    for (int i = 1; i <= NUM_CARS; i++)
    {
        xTaskCreate(
            vCarTask,
            "CarTask",
            2048,
            (void *) i,
            1,
            NULL
        );
    }
}
