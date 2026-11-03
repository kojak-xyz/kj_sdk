#ifndef FAKE_FREERTOS_SEMPHR_H
#define FAKE_FREERTOS_SEMPHR_H

/*
 * 仅供 host 测试使用的最小 FreeRTOS 静态互斥量桩。
 * 提供调用参数和次数供测试断言，不模拟互斥和阻塞行为。
 */

#include "FreeRTOS.h"

typedef struct
{
    int created;
} StaticSemaphore_t;

typedef StaticSemaphore_t *SemaphoreHandle_t;

extern int fake_sema_create_calls;
extern int fake_sema_take_calls;
extern int fake_sema_give_calls;
extern TickType_t fake_sema_last_take_timeout;
extern SemaphoreHandle_t fake_sema_last_created;

void fake_sema_reset(void);

SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t *control);

BaseType_t xSemaphoreTake(SemaphoreHandle_t semaphore, TickType_t timeout);

BaseType_t xSemaphoreGive(SemaphoreHandle_t semaphore);

#endif /* FAKE_FREERTOS_SEMPHR_H */
