#include <stddef.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

int fake_sema_create_calls;
int fake_sema_take_calls;
int fake_sema_give_calls;
TickType_t fake_sema_last_take_timeout;
SemaphoreHandle_t fake_sema_last_created;

void fake_sema_reset(void)
{
    fake_sema_create_calls = 0;
    fake_sema_take_calls = 0;
    fake_sema_give_calls = 0;
    fake_sema_last_take_timeout = 0u;
    fake_sema_last_created = NULL;
}

SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t *control)
{
    fake_sema_create_calls++;
    fake_sema_last_created = control;

    if (control == NULL)
    {
        return NULL;
    }

    control->created = 1;
    return control;
}

BaseType_t xSemaphoreTake(SemaphoreHandle_t semaphore, TickType_t timeout)
{
    fake_sema_take_calls++;
    fake_sema_last_take_timeout = timeout;

    return (semaphore != NULL) ? pdTRUE : pdFALSE;
}

BaseType_t xSemaphoreGive(SemaphoreHandle_t semaphore)
{
    fake_sema_give_calls++;

    return (semaphore != NULL) ? pdTRUE : pdFALSE;
}
