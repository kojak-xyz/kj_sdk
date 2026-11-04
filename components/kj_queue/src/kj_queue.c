#include "kj_queue.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#if KJ_QUEUE_CONFIG_USE_FREERTOS

kj_ret_t kj_queue_init(kj_queue_t *queue, uint32_t item_size, uint32_t item_count, void *mem)
{
    if ((queue == NULL) || (mem == NULL))
    {
        return KJ_ERR_NULL;
    }

    if (item_size == 0u)
    {
        return KJ_ERR_INVALID_LENGTH;
    }

    if (item_count == 0u)
    {
        return KJ_ERR_INVALID_PARAM;
    }

    queue->handle = xQueueCreateStatic((UBaseType_t)item_count,
                                       (UBaseType_t)item_size,
                                       (uint8_t *)mem,
                                       &queue->control);
    if (queue->handle == NULL)
    {
        return KJ_ERR_NO_MEM;
    }

    return KJ_OK;
}

kj_ret_t kj_queue_enqueue(kj_queue_t *queue, const void *item, uint32_t timeout_ticks)
{
    if ((queue == NULL) || (item == NULL))
    {
        return KJ_ERR_NULL;
    }

    if (queue->handle == NULL)
    {
        return KJ_ERR_INVALID_STATE;
    }

    if (xQueueSend(queue->handle, item, (TickType_t)timeout_ticks) == pdPASS)
    {
        return KJ_OK;
    }

    return (timeout_ticks == KJ_QUEUE_NO_WAIT) ? KJ_ERR_BUSY : KJ_ERR_TIMEOUT;
}

kj_ret_t kj_queue_dequeue(kj_queue_t *queue, void *item_out, uint32_t timeout_ticks)
{
    if ((queue == NULL) || (item_out == NULL))
    {
        return KJ_ERR_NULL;
    }

    if (queue->handle == NULL)
    {
        return KJ_ERR_INVALID_STATE;
    }

    if (xQueueReceive(queue->handle, item_out, (TickType_t)timeout_ticks) == pdPASS)
    {
        return KJ_OK;
    }

    return (timeout_ticks == KJ_QUEUE_NO_WAIT) ? KJ_ERR_NOT_FOUND : KJ_ERR_TIMEOUT;
}

#else /* KJ_QUEUE_CONFIG_USE_FREERTOS */

/* 裸机实现没有句柄，用存储区指针和容量表示是否已完成初始化。 */
static bool queue_is_ready(const kj_queue_t *queue)
{
    return (queue->mem != NULL) && (queue->item_size != 0u) && (queue->item_count != 0u);
}

kj_ret_t kj_queue_init(kj_queue_t *queue, uint32_t item_size, uint32_t item_count, void *mem)
{
    if ((queue == NULL) || (mem == NULL))
    {
        return KJ_ERR_NULL;
    }

    if (item_size == 0u)
    {
        return KJ_ERR_INVALID_LENGTH;
    }

    if (item_count == 0u)
    {
        return KJ_ERR_INVALID_PARAM;
    }

    if (item_count > (UINT32_MAX / item_size))
    {
        return KJ_ERR_DATA_SIZE;
    }

    queue->mem = (uint8_t *)mem;
    queue->item_size = item_size;
    queue->item_count = item_count;
    queue->head = 0u;
    queue->tail = 0u;
    queue->count = 0u;

    return KJ_OK;
}

kj_ret_t kj_queue_enqueue(kj_queue_t *queue, const void *item, uint32_t timeout_ticks)
{
    kj_ret_t ret = KJ_ERR_BUSY;

    (void)timeout_ticks;

    if ((queue == NULL) || (item == NULL))
    {
        return KJ_ERR_NULL;
    }

    if (!queue_is_ready(queue))
    {
        return KJ_ERR_INVALID_STATE;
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
        ret = KJ_OK;
    }
    KJ_QUEUE_CONFIG_UNLOCK(queue);

    return ret;
}

kj_ret_t kj_queue_dequeue(kj_queue_t *queue, void *item_out, uint32_t timeout_ticks)
{
    kj_ret_t ret = KJ_ERR_NOT_FOUND;

    (void)timeout_ticks;

    if ((queue == NULL) || (item_out == NULL))
    {
        return KJ_ERR_NULL;
    }

    if (!queue_is_ready(queue))
    {
        return KJ_ERR_INVALID_STATE;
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
        ret = KJ_OK;
    }
    KJ_QUEUE_CONFIG_UNLOCK(queue);

    return ret;
}

#endif /* KJ_QUEUE_CONFIG_USE_FREERTOS */
