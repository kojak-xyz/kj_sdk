#ifndef KJ_PT_CONFIG_H
#define KJ_PT_CONFIG_H

/*
 * kj_pt 配置头模板。
 *
 * 使用方法：把本文件复制为 kj_pt_config.h，放到你的工程中，并按需修改
 * 下面的宏。组件自带的 config/kj_pt_config.h 是组件测试使用的默认配置，
 * 修改模板不会影响组件本身。
 */

/*
 * 实现选择：
 * 0 = 裸机版（调度器本身不加锁，可通过下面的 LOCK/UNLOCK 注入临界区）
 * 1 = FreeRTOS 版（调度操作由实例内部的静态互斥量保护）
 *
 * 使用 FreeRTOS 版时，kj_queue 和 kj_pool 也必须选择 FreeRTOS 实现。
 */
#ifndef KJ_PT_CONFIG_USE_FREERTOS
#define KJ_PT_CONFIG_USE_FREERTOS 0
#endif

/*
 * 待添加队列深度。add 只把新协程记录到该队列，下一次 process 开始时才插入
 * 运行链表。深度决定了一次调度周期内最多能积压多少个尚未生效的 add。
 */
#ifndef KJ_PT_CONFIG_ADD_QUEUE_DEPTH
#define KJ_PT_CONFIG_ADD_QUEUE_DEPTH 16
#endif

/*
 * FreeRTOS 头文件路径，仅在 KJ_PT_CONFIG_USE_FREERTOS == 1 时使用。
 */
#ifndef KJ_PT_CONFIG_FREERTOS_HEADER
#define KJ_PT_CONFIG_FREERTOS_HEADER "freertos/FreeRTOS.h"
#endif

#ifndef KJ_PT_CONFIG_FREERTOS_SEMAPHORE_HEADER
#define KJ_PT_CONFIG_FREERTOS_SEMAPHORE_HEADER "freertos/semphr.h"
#endif

/*
 * 裸机版的临界区注入。需要跨上下文调用 add/remove/wake 时定义。
 * 宏参数是当前 kj_pt_runner_t 指针。
 *
 * 注意：add/remove 会在持锁期间调用 kj_pool/kj_queue 的接口。如果这两个
 * 组件也注入了同一把非递归锁，会发生嵌套。推荐只在这里保护 runner，
 * 并让 kj_queue/kj_pool 的锁保持为空。
 */
#ifndef KJ_PT_CONFIG_LOCK
#define KJ_PT_CONFIG_LOCK(runner) ((void)(runner))
#endif

#ifndef KJ_PT_CONFIG_UNLOCK
#define KJ_PT_CONFIG_UNLOCK(runner) ((void)(runner))
#endif

/*
 * 裸机版的低功耗入口，由 kj_pt_runner_wait() 调用。
 * timeout_ms 为本次允许休眠的最长时间；KJ_PT_NO_TIMEOUT 表示应休眠到
 * 外部事件唤醒。默认展开为空，即不进入低功耗。
 *
 * 示例：
 *   #define KJ_PT_CONFIG_IDLE(timeout_ms) platform_low_power_sleep(timeout_ms)
 */
#ifndef KJ_PT_CONFIG_IDLE
#define KJ_PT_CONFIG_IDLE(timeout_ms) ((void)(timeout_ms))
#endif

#endif /* KJ_PT_CONFIG_H */
