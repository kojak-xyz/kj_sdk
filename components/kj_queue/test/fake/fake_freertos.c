#include "freertos/queue.h"

#include <stddef.h>
#include <string.h>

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

    if ((item_count == 0u) || (item_size == 0u) || (storage == NULL) || (queue == NULL))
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
