#include "freertos/queue.h"
#include "freertos/semphr.h"

#include <stddef.h>
#include <string.h>

/* ------------------------------------------------------------------------- */
/* 静态队列桩                                                                 */
/* ------------------------------------------------------------------------- */

int fake_queue_create_calls;
UBaseType_t fake_queue_last_item_size;
UBaseType_t fake_queue_last_item_count;
uint8_t *fake_queue_last_storage;
TickType_t fake_queue_last_send_timeout;
TickType_t fake_queue_last_receive_timeout;

void fake_queue_reset(void)
{
    fake_queue_create_calls = 0;
    fake_queue_last_item_size = 0u;
    fake_queue_last_item_count = 0u;
    fake_queue_last_storage = NULL;
    fake_queue_last_send_timeout = 0u;
    fake_queue_last_receive_timeout = 0u;
}

QueueHandle_t xQueueCreateStatic(UBaseType_t item_count,
                                 UBaseType_t item_size,
                                 uint8_t *storage,
                                 StaticQueue_t *queue)
{
    fake_queue_create_calls++;
    fake_queue_last_item_count = item_count;
    fake_queue_last_item_size = item_size;
    fake_queue_last_storage = storage;

    if ((item_count == 0u) || (item_size == 0u) ||
        (storage == NULL) || (queue == NULL))
    {
        return NULL;
    }

    queue->storage = storage;
    queue->item_size = item_size;
    queue->item_count = item_count;
    queue->head = 0u;
    queue->tail = 0u;
    queue->count = 0u;

    return queue;
}

BaseType_t xQueueSend(QueueHandle_t queue, const void *item, TickType_t timeout)
{
    fake_queue_last_send_timeout = timeout;

    if ((queue == NULL) || (item == NULL))
    {
        return pdFAIL;
    }

    if (queue->count == queue->item_count)
    {
        return pdFAIL;
    }

    memcpy(&queue->storage[(size_t)queue->tail * (size_t)queue->item_size],
           item,
           (size_t)queue->item_size);

    queue->tail++;
    if (queue->tail == queue->item_count)
    {
        queue->tail = 0u;
    }
    queue->count++;

    return pdPASS;
}

BaseType_t xQueueReceive(QueueHandle_t queue, void *item_out, TickType_t timeout)
{
    fake_queue_last_receive_timeout = timeout;

    if ((queue == NULL) || (item_out == NULL))
    {
        return pdFAIL;
    }

    if (queue->count == 0u)
    {
        return pdFAIL;
    }

    memcpy(item_out,
           &queue->storage[(size_t)queue->head * (size_t)queue->item_size],
           (size_t)queue->item_size);

    queue->head++;
    if (queue->head == queue->item_count)
    {
        queue->head = 0u;
    }
    queue->count--;

    return pdPASS;
}

/* ------------------------------------------------------------------------- */
/* 静态互斥量 / 二值信号量桩                                                  */
/* ------------------------------------------------------------------------- */

int fake_sema_mutex_create_calls;
int fake_sema_binary_create_calls;
int fake_sema_take_calls;
int fake_sema_give_calls;
int fake_sema_reentered;
TickType_t fake_sema_last_take_timeout;

void fake_sema_reset(void)
{
    fake_sema_mutex_create_calls = 0;
    fake_sema_binary_create_calls = 0;
    fake_sema_take_calls = 0;
    fake_sema_give_calls = 0;
    fake_sema_reentered = 0;
    fake_sema_last_take_timeout = 0u;
}

SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t *control)
{
    fake_sema_mutex_create_calls++;

    if (control == NULL)
    {
        return NULL;
    }

    control->kind = 1;
    control->count = 1;
    control->depth = 0;

    return control;
}

SemaphoreHandle_t xSemaphoreCreateBinaryStatic(StaticSemaphore_t *control)
{
    fake_sema_binary_create_calls++;

    if (control == NULL)
    {
        return NULL;
    }

    control->kind = 0;
    control->count = 0;
    control->depth = 0;

    return control;
}

BaseType_t xSemaphoreTake(SemaphoreHandle_t semaphore, TickType_t timeout)
{
    fake_sema_take_calls++;
    fake_sema_last_take_timeout = timeout;

    if (semaphore == NULL)
    {
        return pdFALSE;
    }

    if (semaphore->kind == 1)
    {
        /* 非递归互斥量：已经在持有时再次获取就标记为重入。 */
        if (semaphore->depth > 0)
        {
            fake_sema_reentered = 1;
            return pdFALSE;
        }

        semaphore->depth = 1;
        semaphore->count = 0;
        return pdTRUE;
    }

    if (semaphore->count > 0)
    {
        semaphore->count = 0;
        return pdTRUE;
    }

    /* 没有 token：有限超时直接按超时处理，避免 host 测试真的睡眠。 */
    (void)timeout;
    return pdFALSE;
}

BaseType_t xSemaphoreGive(SemaphoreHandle_t semaphore)
{
    fake_sema_give_calls++;

    if (semaphore == NULL)
    {
        return pdFALSE;
    }

    if (semaphore->kind == 1)
    {
        semaphore->depth = 0;
        semaphore->count = 1;
    }
    else
    {
        semaphore->count = 1;
    }

    return pdTRUE;
}
