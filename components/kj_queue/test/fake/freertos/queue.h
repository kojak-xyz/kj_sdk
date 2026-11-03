#ifndef FAKE_FREERTOS_QUEUE_H
#define FAKE_FREERTOS_QUEUE_H

/*
 * 仅供 host 测试使用的最小 FreeRTOS 静态队列桩。
 * 实现 FIFO 语义，并提供调用参数供测试断言。
 */

#include "FreeRTOS.h"

typedef struct
{
    uint8_t *storage;
    UBaseType_t item_size;
    UBaseType_t item_count;
    UBaseType_t head;
    UBaseType_t tail;
    UBaseType_t count;
} StaticQueue_t;

typedef StaticQueue_t *QueueHandle_t;

extern int fake_queue_create_calls;
extern UBaseType_t fake_queue_last_item_size;
extern UBaseType_t fake_queue_last_item_count;
extern uint8_t *fake_queue_last_storage;
extern TickType_t fake_queue_last_send_timeout;
extern TickType_t fake_queue_last_receive_timeout;

void fake_queue_reset(void);

QueueHandle_t xQueueCreateStatic(UBaseType_t item_count,
                                 UBaseType_t item_size,
                                 uint8_t *storage,
                                 StaticQueue_t *queue);

BaseType_t xQueueSend(QueueHandle_t queue, const void *item, TickType_t timeout);

BaseType_t xQueueReceive(QueueHandle_t queue, void *item_out, TickType_t timeout);

#endif /* FAKE_FREERTOS_QUEUE_H */
