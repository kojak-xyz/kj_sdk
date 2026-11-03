#ifndef FAKE_FREERTOS_SEMPHR_H
#define FAKE_FREERTOS_SEMPHR_H

/*
 * 仅供 host 测试使用的最小 FreeRTOS 静态互斥量/二值信号量桩。
 *
 * - 互斥量记录持有深度；重复获取会被标记为错误并返回失败，用于验证组件
 *   没有在持锁期间执行用户协程。
 * - 二值信号量保存一个 token；为空且 timeout 非 0 时直接返回失败，模拟超时，
 *   避免测试真的阻塞。
 */

#include "FreeRTOS.h"

typedef struct
{
    int kind;  /* 1 = 互斥量，0 = 二值信号量 */
    int count; /* 二值信号量的 token 数 */
    int depth; /* 互斥量的持有深度 */
} StaticSemaphore_t;

typedef StaticSemaphore_t *SemaphoreHandle_t;

extern int fake_sema_mutex_create_calls;
extern int fake_sema_binary_create_calls;
extern int fake_sema_take_calls;
extern int fake_sema_give_calls;
extern int fake_sema_reentered;
extern TickType_t fake_sema_last_take_timeout;

void fake_sema_reset(void);

SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t *control);

SemaphoreHandle_t xSemaphoreCreateBinaryStatic(StaticSemaphore_t *control);

BaseType_t xSemaphoreTake(SemaphoreHandle_t semaphore, TickType_t timeout);

BaseType_t xSemaphoreGive(SemaphoreHandle_t semaphore);

#endif /* FAKE_FREERTOS_SEMPHR_H */
