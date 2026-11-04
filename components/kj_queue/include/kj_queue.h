#ifndef KJ_QUEUE_H
#define KJ_QUEUE_H

#include <stdbool.h>
#include <stdint.h>

#include "kj_common.h"
#include "kj_queue_config.h"

#if KJ_QUEUE_CONFIG_USE_FREERTOS
#include KJ_QUEUE_CONFIG_FREERTOS_HEADER
#include KJ_QUEUE_CONFIG_FREERTOS_QUEUE_HEADER

#if (configSUPPORT_STATIC_ALLOCATION != 1)
#error "kj_queue FreeRTOS implementation requires configSUPPORT_STATIC_ALLOCATION == 1"
#endif
#endif

#ifdef __cplusplus
extern "C"
{
#endif

/*
 * kj_queue - 定长队列组件（要求 C99 或更新标准）。
 *
 * 为上层提供统一的定长队列抽象，通过配置头选择实现：
 * - KJ_QUEUE_CONFIG_USE_FREERTOS == 0：裸机环形缓冲实现。
 * - KJ_QUEUE_CONFIG_USE_FREERTOS == 1：FreeRTOS 静态队列包装。
 *
 * 两种实现的接口和调用方式完全相同。队列不分配任何内存：存储区由调用方在
 * kj_queue_init() 时传入，kj_queue_t 也由调用方提供。
 *
 * 线程安全：
 * - 裸机实现：默认非线程安全。把 KJ_QUEUE_CONFIG_LOCK/UNLOCK 定义为临界区后，
 *   kj_queue_enqueue()/kj_queue_dequeue() 可安全地被并发调用；init 必须在任何
 *   并发访问开始之前完成。
 * - FreeRTOS 实现：enqueue/dequeue 线程安全，可在多个任务间并发使用。
 *   组件只封装了任务上下文 API，不提供 FromISR 接口，ISR 中请勿调用。
 * - 不论哪种实现，同一个 kj_queue_t 的 init 与其它操作都不能并发。
 *
 * 超时参数：
 * - 裸机实现不阻塞，timeout_ticks 被忽略，函数立即返回。
 * - FreeRTOS 实现把 timeout_ticks 直接传给 xQueueSend/xQueueReceive，
 *     0 表示不等待，KJ_QUEUE_WAIT_FOREVER 表示永久等待。
 *   单位是 FreeRTOS tick；若 TickType_t 为 16 位，调用方需自行保证参数范围。
 *
 * 内存要求：
 * - mem 指向至少 item_size * item_count 字节的缓冲区，并在队列使用期间保持有效。
 * - 裸机实现只用 memcpy 访问该缓冲区，不要求特定对齐。
 * - FreeRTOS 实现把 mem 作为静态队列存储区，需满足 FreeRTOS 的对齐要求。
 * - 队列保存的是 item 的字节副本；item 内部指针不会被深拷贝。
 *
 * 本组件没有全局或文件级静态变量，因此不需要 retention 配置宏；
 * kj_queue_t 和 mem 是否需要低功耗保持，由调用方决定。
 */

/* 不等待。 */
#define KJ_QUEUE_NO_WAIT 0u

/* 永久等待。裸机实现会忽略它。 */
#if KJ_QUEUE_CONFIG_USE_FREERTOS
#define KJ_QUEUE_WAIT_FOREVER portMAX_DELAY
#else
#define KJ_QUEUE_WAIT_FOREVER 0xFFFFFFFFu
#endif

/*
 * 配置检查：永久等待必须与“不等待”区分开，否则调用方无法表达无限等待。
 * 该约束对两种实现都成立，放在契约头里做编译期校验。
 */
KJ_STATIC_ASSERT(KJ_QUEUE_WAIT_FOREVER != KJ_QUEUE_NO_WAIT);

typedef struct kj_queue
{
#if KJ_QUEUE_CONFIG_USE_FREERTOS
    StaticQueue_t control;
    QueueHandle_t handle;
#else
    uint8_t *mem;
    uint32_t item_size;
    uint32_t item_count;
    uint32_t head;
    uint32_t tail;
    uint32_t count;
#endif
} kj_queue_t;

/*
 * 初始化队列。
 * item_size:  单个元素的字节数，不能为 0。
 * item_count: 队列容量，不能为 0。
 * mem:        调用方提供的存储区，至少 item_size * item_count 字节。
 *
 * 返回 true 表示成功。参数非法、存储区为空或实现初始化失败时返回 false。
 * 裸机实现还会检查 item_size * item_count 是否可用 uint32_t 表示。
 * 初始化后队列为空。
 */
bool kj_queue_init(kj_queue_t *queue, uint32_t item_size, uint32_t item_count, void *mem);

/*
 * 入队。队列已满时返回 false。
 * 裸机实现忽略 timeout_ticks；FreeRTOS 实现按 tick 等待。
 */
bool kj_queue_enqueue(kj_queue_t *queue, const void *item, uint32_t timeout_ticks);

/*
 * 出队。队列为空时返回 false，且不修改 item_out 指向的内容。
 * 裸机实现忽略 timeout_ticks；FreeRTOS 实现按 tick 等待。
 */
bool kj_queue_dequeue(kj_queue_t *queue, void *item_out, uint32_t timeout_ticks);

#ifdef __cplusplus
}
#endif

#endif /* KJ_QUEUE_H */
