#include "kj_queue.h"

#include <stddef.h>
#include <string.h>

#if KJ_QUEUE_CONFIG_USE_FREERTOS

bool kj_queue_init(kj_queue_t *queue, uint32_t item_size, uint32_t item_count, void *mem)
{
    if ((queue == NULL) || (mem == NULL) || (item_size == 0u) || (item_count == 0u))
    {
        return false;
    }

    queue->handle = xQueueCreateStatic((UBaseType_t)item_count,
                                       (UBaseType_t)item_size,
                                       (uint8_t *)mem,
                                       &queue->control);
    return queue->handle != NULL;
}

bool kj_queue_enqueue(kj_queue_t *queue, const void *item, uint32_t timeout_ticks)
{
    if ((queue == NULL) || (queue->handle == NULL) || (item == NULL))
    {
        return false;
    }

    return xQueueSend(queue->handle, item, (TickType_t)timeout_ticks) == pdPASS;
}

bool kj_queue_dequeue(kj_queue_t *queue, void *item_out, uint32_t timeout_ticks)
{
    if ((queue == NULL) || (queue->handle == NULL) || (item_out == NULL))
    {
        return false;
    }

    return xQueueReceive(queue->handle, item_out, (TickType_t)timeout_ticks) == pdPASS;
}

#else /* KJ_QUEUE_CONFIG_USE_FREERTOS */

bool kj_queue_init(kj_queue_t *queue, uint32_t item_size, uint32_t item_count, void *mem)
{
    if ((queue == NULL) || (mem == NULL) || (item_size == 0u) || (item_count == 0u))
    {
        return false;
    }

    if (item_count > (UINT32_MAX / item_size))
    {
        return false;
    }

    queue->mem = (uint8_t *)mem;
    queue->item_size = item_size;
    queue->item_count = item_count;
    queue->head = 0u;
    queue->tail = 0u;
    queue->count = 0u;

    return true;
}

bool kj_queue_enqueue(kj_queue_t *queue, const void *item, uint32_t timeout_ticks)
{
    bool queued = false;

    (void)timeout_ticks;

    if ((queue == NULL) || (item == NULL))
    {
        return false;
    }

    KJ_QUEUE_CONFIG_LOCK(queue);
    if (queue->count < queue->item_count)
    {
        memcpy(&queue->mem[(size_t)queue->tail * (size_t)queue->item_size],
               item,
               (size_t)queue->item_size);
        queue->tail++;
        if (queue->tail == queue->item_count)
        {
            queue->tail = 0u;
        }
        queue->count++;
        queued = true;
    }
    KJ_QUEUE_CONFIG_UNLOCK(queue);

    return queued;
}

bool kj_queue_dequeue(kj_queue_t *queue, void *item_out, uint32_t timeout_ticks)
{
    bool dequeued = false;

    (void)timeout_ticks;

    if ((queue == NULL) || (item_out == NULL))
    {
        return false;
    }

    KJ_QUEUE_CONFIG_LOCK(queue);
    if (queue->count > 0u)
    {
        memcpy(item_out,
               &queue->mem[(size_t)queue->head * (size_t)queue->item_size],
               (size_t)queue->item_size);
        queue->head++;
        if (queue->head == queue->item_count)
        {
            queue->head = 0u;
        }
        queue->count--;
        dequeued = true;
    }
    KJ_QUEUE_CONFIG_UNLOCK(queue);

    return dequeued;
}

#endif /* KJ_QUEUE_CONFIG_USE_FREERTOS */
