#ifndef KJ_POOL_H
#define KJ_POOL_H

#include <stdint.h>

#include "kj_common.h"
#include "kj_pool_config.h"

#if KJ_POOL_CONFIG_USE_FREERTOS
#include KJ_POOL_CONFIG_FREERTOS_HEADER
#include KJ_POOL_CONFIG_FREERTOS_SEMAPHORE_HEADER

#if (configSUPPORT_STATIC_ALLOCATION != 1)
#error "kj_pool FreeRTOS implementation requires configSUPPORT_STATIC_ALLOCATION == 1"
#endif

#if (configUSE_MUTEXES != 1)
#error "kj_pool FreeRTOS implementation requires configUSE_MUTEXES == 1"
#endif
#endif

#ifdef __cplusplus
extern "C"
{
#endif

/*
 * kj_pool - 定长内存池组件（要求 C99 或更新标准）。
 *
 * 把一块连续的存储区切分成固定大小的条目，提供 get/put 接口。通过配置头
 * 选择实现：
 * - KJ_POOL_CONFIG_USE_FREERTOS == 0：裸机版。
 * - KJ_POOL_CONFIG_USE_FREERTOS == 1：FreeRTOS 版，内部使用静态互斥量。
 *
 * 两种实现的接口和调用方式完全相同。组件不分配任何内存：存储区由调用方在
 * kj_pool_init() 时传入，kj_pool_t 也由调用方提供。组件没有 deinit：
 * 池不持有动态资源，需要重置时重新调用 kj_pool_init()。
 *
 * 线程安全：
 * - 裸机版：默认非线程安全。把 KJ_POOL_CONFIG_LOCK/UNLOCK 定义为临界区后，
 *   kj_pool_get()/kj_pool_put() 可安全地被并发调用。宏参数是当前池实例，
 *   可以通过 kj_pool_t.lock_ctx 为每个池绑定独立的锁。
 * - FreeRTOS 版：get/put 由内部互斥量保护，可在多个任务间并发使用。
 *   互斥量在 init 时创建，init 必须在任何并发访问开始之前完成。
 *   组件只使用任务上下文 API，不提供 FromISR 接口，ISR 中请勿调用。
 * - 不论哪种实现，同一个 kj_pool_t 的 init 与其它操作都不能并发。
 *
 * 内存要求：
 * - mem 指向至少 entry_size * entry_count 字节的缓冲区，并在池使用期间保持有效。
 * - mem 的起始地址必须按指针大小对齐；entry_size 必须是 sizeof(void *) 的整数倍。
 *   空闲链表节点直接存放在条目内部，这两个条件保证节点指针正确对齐。
 * - entry_size 至少为 sizeof(void *)，因为空闲时条目里要保存链表指针。
 *
 * 本组件没有全局或文件级静态变量，因此不需要 retention 配置宏；
 * kj_pool_t 和 mem 是否需要低功耗保持，由调用方决定。
 */

typedef struct kj_pool
{
    uint8_t *mem;          /* 池存储区起始地址 */
    uint32_t entry_size;   /* 每个条目的字节数 */
    uint32_t entry_count;  /* 条目总数 */
    void *free_list;       /* 空闲链表头 */

#if KJ_POOL_CONFIG_USE_FREERTOS
    StaticSemaphore_t mutex_control; /* 静态互斥量控制块，属于池实例 */
    SemaphoreHandle_t mutex;         /* 互斥量句柄 */
#else
    void *lock_ctx; /* 调用方私有；组件不读不写，用于按实例注入锁 */
#endif
} kj_pool_t;

/*
 * 返回值为 kj_common 的 kj_ret_t：KJ_OK 表示成功，其它值为具体错误码。
 * 池为空时 get 返回 KJ_ERR_NO_MEM，属于正常的非阻塞结果。
 */

/*
 * 初始化内存池，并把所有条目放回空闲链表。
 *
 * mem:        调用方提供的存储区。
 * entry_size: 每个条目的字节数，必须 >= sizeof(void *) 且为 sizeof(void *) 的整数倍。
 * entry_count: 条目总数，不能为 0。
 *
 * 返回 KJ_OK 表示成功；失败时可能的值：
 * - KJ_ERR_NULL：pool 或 mem 为 NULL；
 * - KJ_ERR_INVALID_LENGTH：entry_size 为 0、小于 sizeof(void *)，或不是
 *   sizeof(void *) 的整数倍；
 * - KJ_ERR_INVALID_PARAM：entry_count 为 0；
 * - KJ_ERR_INVALID_ADDR：mem 未按 sizeof(void *) 对齐；
 * - KJ_ERR_DATA_SIZE：entry_size * entry_count 超出 uint32_t 范围；
 * - KJ_ERR_NO_MEM：FreeRTOS 互斥量创建失败。
 *
 * 参数检查失败时不修改池；FreeRTOS 互斥量创建失败时池被置为未初始化状态。
 * 裸机版不修改 lock_ctx；需要按实例加锁时，请在 init 之后、并发访问之前设置它。
 */
kj_ret_t kj_pool_init(kj_pool_t *pool, void *mem, uint32_t entry_size, uint32_t entry_count);

/*
 * 从池中获取一个空闲条目。
 * 成功时通过 entry_out 返回条目地址并返回 KJ_OK；失败时 *entry_out 置 NULL：
 * - KJ_ERR_NULL：pool 或 entry_out 为 NULL；
 * - KJ_ERR_INVALID_STATE：池未初始化，或 FreeRTOS 互斥量不可用；
 * - KJ_ERR_NO_MEM：池中没有空闲条目。
 * 返回的条目内容未初始化，由调用方自行管理。
 */
kj_ret_t kj_pool_get(kj_pool_t *pool, void **entry_out);

/*
 * 把条目归还给池。
 * entry 必须是同一个池通过 kj_pool_get() 返回过的地址。
 * 返回 KJ_OK 表示成功；失败时可能的值：
 * - KJ_ERR_NULL：pool 或 entry 为 NULL；
 * - KJ_ERR_INVALID_STATE：池未初始化，或 FreeRTOS 互斥量不可用；
 * - KJ_ERR_INVALID_PARAM：entry 不属于该池或未按 entry_size 对齐；
 * - KJ_ERR_ALREADY_EXISTS：entry 已经在空闲链表中（重复归还）。
 *
 * 后两种调用方错误还会触发 KJ_POOL_CONFIG_ASSERT(cond)（cond 为假），
 * 断言返回后函数仍返回对应错误码，且不会修改空闲链表。
 *
 * 两项检查可通过配置头关闭：
 * - KJ_POOL_CONFIG_CHECK_OWNERSHIP：默认 1，关闭后不检查条目归属和对齐，
 *   此时不会返回 KJ_ERR_INVALID_PARAM。
 * - KJ_POOL_CONFIG_CHECK_DOUBLE_PUT：默认 1，关闭后 put 为 O(1)，
 *   此时不会返回 KJ_ERR_ALREADY_EXISTS。
 * 关闭检查后，对应错误不再被检测，必须由调用方保证调用合法。
 * 检查开启时，重复归还检查会遍历空闲链表，单次 put 最坏 O(entry_count)。
 * KJ_POOL_CONFIG_ASSERT 默认展开为空；需要时可在配置头中注入工程自己的断言。
 */
kj_ret_t kj_pool_put(kj_pool_t *pool, void *entry);

#ifdef __cplusplus
}
#endif

#endif /* KJ_POOL_H */
