#ifndef KJ_QUEUE_CONFIG_H
#define KJ_QUEUE_CONFIG_H

/*
 * kj_queue 配置头模板。
 *
 * 使用方法：把本文件复制为 kj_queue_config.h，放到你的工程中，并按需修改
 * 下面的宏。组件自带的 config/kj_queue_config.h 是组件测试使用的默认配置，
 * 修改模板不会影响组件本身。
 */

/*
 * 实现选择：
 * 0 = 裸机环形缓冲实现（非线程安全，可通过下面的 LOCK/UNLOCK 注入临界区）
 * 1 = FreeRTOS 静态队列包装（线程安全，要求 configSUPPORT_STATIC_ALLOCATION == 1）
 */
#ifndef KJ_QUEUE_CONFIG_USE_FREERTOS
#define KJ_QUEUE_CONFIG_USE_FREERTOS 0
#endif

/*
 * FreeRTOS 头文件路径，仅在 KJ_QUEUE_CONFIG_USE_FREERTOS == 1 时使用。
 * 不同工程的头文件布局可能不同，可按需覆盖。
 */
#ifndef KJ_QUEUE_CONFIG_FREERTOS_HEADER
#define KJ_QUEUE_CONFIG_FREERTOS_HEADER "freertos/FreeRTOS.h"
#endif

#ifndef KJ_QUEUE_CONFIG_FREERTOS_QUEUE_HEADER
#define KJ_QUEUE_CONFIG_FREERTOS_QUEUE_HEADER "freertos/queue.h"
#endif

/*
 * 裸机实现的临界区注入。默认展开为空，即非线程安全。
 *
 * 需要线程安全时，定义为工程自己的加锁/解锁操作，例如：
 *   #define KJ_QUEUE_CONFIG_LOCK(q)   platform_enter_critical()
 *   #define KJ_QUEUE_CONFIG_UNLOCK(q) platform_exit_critical()
 *
 * q 是当前操作的 kj_queue_t 指针。用户可以在自己的 lock/unlock 函数里把 q
 * 映射到具体锁，或直接使用全局临界区：
 *   #define KJ_QUEUE_CONFIG_LOCK(q)   my_queue_lock(q)
 *   #define KJ_QUEUE_CONFIG_UNLOCK(q) my_queue_unlock(q)
 *
 * FreeRTOS 实现自带队列保护，不使用这两个宏。
 */
#ifndef KJ_QUEUE_CONFIG_LOCK
#define KJ_QUEUE_CONFIG_LOCK(queue) ((void)(queue))
#endif

#ifndef KJ_QUEUE_CONFIG_UNLOCK
#define KJ_QUEUE_CONFIG_UNLOCK(queue) ((void)(queue))
#endif

#endif /* KJ_QUEUE_CONFIG_H */
