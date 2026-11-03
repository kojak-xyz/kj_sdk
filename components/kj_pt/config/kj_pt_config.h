#ifndef KJ_PT_CONFIG_H
#define KJ_PT_CONFIG_H

/*
 * kj_pt 组件配置。
 *
 * 本文件是组件自带的默认配置，参与构建与测试。实际使用时请把
 * kj_pt_config_template.h 复制为 kj_pt_config.h 放到自己的工程中，
 * 并保证该目录在 include 路径中优先于本组件目录。
 */

/*
 * 实现选择：
 * 0 = 裸机版（调度器本身不加锁，可通过下面的 LOCK/UNLOCK 注入临界区）
 * 1 = FreeRTOS 版（调度操作由实例内部的静态互斥量保护）
 *
 * FreeRTOS 版同时要求 kj_queue、kj_pool 也使用 FreeRTOS 实现，否则
 * kj_pt.h 会直接报错。这样 add 操作使用的队列和协程条目的内存池才是线程安全的。
 */
#ifndef KJ_PT_CONFIG_USE_FREERTOS
#define KJ_PT_CONFIG_USE_FREERTOS 0
#endif

#if (KJ_PT_CONFIG_USE_FREERTOS != 0) && (KJ_PT_CONFIG_USE_FREERTOS != 1)
#error "KJ_PT_CONFIG_USE_FREERTOS must be 0 or 1"
#endif

/*
 * 待添加队列深度。kj_pt_runner_add() 只把新协程放入该队列，真正的插入在
 * 下一次 kj_pt_runner_process() 开始时完成，避免在执行协程时修改链表。
 * 队列满时 add 失败并返回 NULL。
 *
 * 该队列的存储区内嵌在 kj_pt_runner_t 中，因此会随深度增加 runner 的体积。
 */
#ifndef KJ_PT_CONFIG_ADD_QUEUE_DEPTH
#define KJ_PT_CONFIG_ADD_QUEUE_DEPTH 16
#endif

#if (KJ_PT_CONFIG_ADD_QUEUE_DEPTH < 1)
#error "KJ_PT_CONFIG_ADD_QUEUE_DEPTH must be at least 1"
#endif

/*
 * FreeRTOS 头文件路径，仅在 KJ_PT_CONFIG_USE_FREERTOS == 1 时使用。
 * 不同工程的头文件布局可能不同，可按需覆盖。
 */
#ifndef KJ_PT_CONFIG_FREERTOS_HEADER
#define KJ_PT_CONFIG_FREERTOS_HEADER "freertos/FreeRTOS.h"
#endif

#ifndef KJ_PT_CONFIG_FREERTOS_SEMAPHORE_HEADER
#define KJ_PT_CONFIG_FREERTOS_SEMAPHORE_HEADER "freertos/semphr.h"
#endif

/*
 * 裸机版的临界区注入。默认展开为空，即调用方需要自行保证调度操作不在
 * 并发上下文中发生。
 *
 * 需要跨上下文调用 add/remove/wake 时，定义为工程自己的加锁/解锁操作：
 *   #define KJ_PT_CONFIG_LOCK(runner)   platform_enter_critical()
 *   #define KJ_PT_CONFIG_UNLOCK(runner) platform_exit_critical()
 *
 * 宏参数是当前 kj_pt_runner_t 指针，可以通过 runner->lock_ctx 为每个 runner
 * 绑定独立的锁。组件不会在持锁期间执行用户协程，因此这里可以使用非递归锁。
 * 注意：add/remove 内部会调用 kj_pool/kj_queue 的接口，如果这两个组件在
 * 裸机版也注入了同一把非递归锁，会造成嵌套。推荐只用这里的一把锁保护
 * runner，并把 kj_queue/kj_pool 的锁保持为空。
 *
 * FreeRTOS 版自带互斥量，不使用这两个宏。
 */
#ifndef KJ_PT_CONFIG_LOCK
#define KJ_PT_CONFIG_LOCK(runner) ((void)(runner))
#endif

#ifndef KJ_PT_CONFIG_UNLOCK
#define KJ_PT_CONFIG_UNLOCK(runner) ((void)(runner))
#endif

/*
 * 裸机版的低功耗入口，由 kj_pt_runner_wait() 调用。
 *
 * timeout_ms 是本次允许休眠的最长时间，KJ_PT_NO_TIMEOUT 表示没有定时唤醒
 * 需求（应休眠到外部事件把 CPU 唤醒）。钩子返回后，调用方会重新调度。
 *
 * 典型实现：
 *   #define KJ_PT_CONFIG_IDLE(timeout_ms) platform_low_power_sleep(timeout_ms)
 *
 * 默认展开为空，此时 kj_pt_runner_wait() 立即返回，不会真正进入低功耗。
 * FreeRTOS 版使用内部二值信号量的阻塞等待，不使用该宏。
 */
#ifndef KJ_PT_CONFIG_IDLE
#define KJ_PT_CONFIG_IDLE(timeout_ms) ((void)(timeout_ms))
#endif

/*
 * 低功耗 retention：本组件没有全局或文件级静态变量。runner、协程条目内存
 * 和 add 队列存储都由调用方提供，是否放到 retention 区域由调用方决定。
 */

#endif /* KJ_PT_CONFIG_H */
