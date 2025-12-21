#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"

// PARAMETERS FOR LAB 1 (ID=3)
#define TASK1_PERIOD_MS 16
#define TASK2_PERIOD_MS 24
#define TASK3_PERIOD_MS 37

#define TASK1_COMPUTE_MS 2
#define TASK2_COMPUTE_MS 4
#define TASK3_COMPUTE_MS 4

// task function prototype
void DUVL_T1(void* pvParameters);
void DUVL_T2(void* pvParameters);
void DUVL_T3(void* pvParameters);


void app_main(void)
{
    printf( "Starting Lab 1 tasks...\n" );
    
    /*
    priority 
    if (ID == 2) -> t1>t2>t3
    else t2>t1>t3
    */
    xTaskCreate(DUVL_T1, "DUVL_T1", 4096, NULL, 2, NULL);
    xTaskCreate(DUVL_T2, "DUVL_T2", 4096, NULL, 3, NULL);
    xTaskCreate(DUVL_T3, "DUVL_T3", 4096, NULL, 1, NULL);
}

void DUVL_T1(void *pvParameters)
{
    const TickType_t xPeriod = pdMS_TO_TICKS(TASK1_PERIOD_MS);
    TickType_t xLastWakeTime = xTaskGetTickCount();

    while (1)
    {
        printf("T1 START tick %lu\n", (unsigned long)xTaskGetTickCount());
        vTaskDelay(pdMS_TO_TICKS(TASK1_COMPUTE_MS));
        printf("T1 END tick %lu\n", (unsigned long)xTaskGetTickCount());
        vTaskDelayUntil(&xLastWakeTime, xPeriod);
    }
}

void DUVL_T2(void *pvParameters)
{
    const TickType_t xPeriod = pdMS_TO_TICKS(TASK2_PERIOD_MS);
    TickType_t xLastWakeTime = xTaskGetTickCount();

    while (1)
    {
        printf("T2 START tick %lu\n", (unsigned long)xTaskGetTickCount());
        vTaskDelay(pdMS_TO_TICKS(TASK2_COMPUTE_MS));
        printf("T2 END tick %lu\n", (unsigned long)xTaskGetTickCount());
        vTaskDelayUntil(&xLastWakeTime, xPeriod);
    }
}

void DUVL_T3(void *pvParameters)
{
    const TickType_t xPeriod = pdMS_TO_TICKS(TASK3_PERIOD_MS);
    TickType_t xLastWakeTime = xTaskGetTickCount();

    while (1)
    {
        printf("T3 START tick %lu\n", (unsigned long)xTaskGetTickCount());
        vTaskDelay(pdMS_TO_TICKS(TASK3_COMPUTE_MS));
        printf("T3 END tick %lu\n", (unsigned long)xTaskGetTickCount());
        vTaskDelayUntil(&xLastWakeTime, xPeriod);
    }
}