#ifndef KJ_POOL_CONFIG_H
#define KJ_POOL_CONFIG_H

/*
 * kj_pool 配置头模板。
 *
 * 使用方法：把本文件复制为 kj_pool_config.h，放到你的工程中，并按需修改
 * 下面的宏。组件自带的 config/kj_pool_config.h 是组件测试使用的默认配置，
 * 修改模板不会影响组件本身。
 */

/*
 * 实现选择：
 * 0 = 裸机版（非线程安全，可通过下面的 LOCK/UNLOCK 注入每个实例的临界区）
 * 1 = FreeRTOS 版（内部使用静态互斥量，线程安全，
 *     要求 configSUPPORT_STATIC_ALLOCATION == 1 且 configUSE_MUTEXES == 1）
 */
#ifndef KJ_POOL_CONFIG_USE_FREERTOS
#define KJ_POOL_CONFIG_USE_FREERTOS 0
#endif

/*
 * FreeRTOS 头文件路径，仅在 KJ_POOL_CONFIG_USE_FREERTOS == 1 时使用。
 * 不同工程的头文件布局可能不同，可按需覆盖。
 */
#ifndef KJ_POOL_CONFIG_FREERTOS_HEADER
#define KJ_POOL_CONFIG_FREERTOS_HEADER "freertos/FreeRTOS.h"
#endif

#ifndef KJ_POOL_CONFIG_FREERTOS_SEMAPHORE_HEADER
#define KJ_POOL_CONFIG_FREERTOS_SEMAPHORE_HEADER "freertos/semphr.h"
#endif

/*
 * 裸机版的临界区注入，默认展开为空，即非线程安全。
 *
 * 宏参数 pool 是当前操作的 kj_pool_t 指针，因此可以按实例加锁。
 * kj_pool_t 的 lock_ctx 成员由调用方使用，组件本身不读不写，例如：
 *
 *   #define KJ_POOL_CONFIG_LOCK(pool)   my_pool_lock((pool)->lock_ctx)
 *   #define KJ_POOL_CONFIG_UNLOCK(pool) my_pool_unlock((pool)->lock_ctx)
 *
 * 使用前把 pool.lock_ctx 指向该实例的锁对象即可：
 *
 *   pool.lock_ctx = &my_mutex;
 *
 * 如果整个工程只使用一把全局锁，也可以忽略 lock_ctx：
 *
 *   #define KJ_POOL_CONFIG_LOCK(pool)   platform_enter_critical()
 *   #define KJ_POOL_CONFIG_UNLOCK(pool) platform_exit_critical()
 *
 * FreeRTOS 版使用内部互斥量，不使用这两个宏。
 */
#ifndef KJ_POOL_CONFIG_LOCK
#define KJ_POOL_CONFIG_LOCK(pool) ((void)(pool))
#endif

#ifndef KJ_POOL_CONFIG_UNLOCK
#define KJ_POOL_CONFIG_UNLOCK(pool) ((void)(pool))
#endif

/*
 * 归还检查开关。
 *
 * KJ_POOL_CONFIG_CHECK_OWNERSHIP：
 *   1（默认）= kj_pool_put() 检查条目属于该池且按 entry_size 对齐。
 *   0        = 不检查。调用方必须保证 entry 是合法的池内条目，否则可能
 *              写坏内存。
 *
 * KJ_POOL_CONFIG_CHECK_DOUBLE_PUT：
 *   1（默认）= kj_pool_put() 遍历空闲链表检查重复归还，单次 put 最坏
 *              O(entry_count)。
 *   0        = 不检查，put 为 O(1)。调用方必须保证不会重复归还。
 *
 * 检查命中时触发 KJ_POOL_CONFIG_ASSERT(cond)（cond 为假），断言返回后
 * 函数返回 false，且不修改空闲链表。
 */
#ifndef KJ_POOL_CONFIG_CHECK_OWNERSHIP
#define KJ_POOL_CONFIG_CHECK_OWNERSHIP 1
#endif

#ifndef KJ_POOL_CONFIG_CHECK_DOUBLE_PUT
#define KJ_POOL_CONFIG_CHECK_DOUBLE_PUT 1
#endif

#if (KJ_POOL_CONFIG_CHECK_OWNERSHIP != 0) && (KJ_POOL_CONFIG_CHECK_OWNERSHIP != 1)
#error "KJ_POOL_CONFIG_CHECK_OWNERSHIP must be 0 or 1"
#endif

#if (KJ_POOL_CONFIG_CHECK_DOUBLE_PUT != 0) && (KJ_POOL_CONFIG_CHECK_DOUBLE_PUT != 1)
#error "KJ_POOL_CONFIG_CHECK_DOUBLE_PUT must be 0 or 1"
#endif

/*
 * 断言钩子。默认展开为空，不产生任何代码。
 *
 * kj_pool_put() 检测到“归还不属于该池的条目”或“重复归还”时会调用
 * KJ_POOL_CONFIG_ASSERT(cond)，此时 cond 为假。可定义为工程自己的断言，
 * 例如：
 *   #define KJ_POOL_CONFIG_ASSERT(cond) assert(cond)
 * 或记录日志、触发断点。断言返回后，kj_pool_put() 仍返回 false。
 */
#ifndef KJ_POOL_CONFIG_ASSERT
#define KJ_POOL_CONFIG_ASSERT(cond) ((void)(cond))
#endif

#endif /* KJ_POOL_CONFIG_H */
