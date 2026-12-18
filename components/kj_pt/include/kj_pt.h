#ifndef KJ_PT_H
#define KJ_PT_H

#include <stdbool.h>
#include <stdint.h>

#include "kj_common.h"
#include "kj_pt_config.h"

#include "kj_dlink.h"
#include "kj_queue.h"
#include "kj_pool.h"

#if KJ_PT_CONFIG_USE_FREERTOS
#include KJ_PT_CONFIG_FREERTOS_HEADER
#include KJ_PT_CONFIG_FREERTOS_SEMAPHORE_HEADER

#if (KJ_QUEUE_CONFIG_USE_FREERTOS != 1)
#error "kj_pt FreeRTOS implementation requires KJ_QUEUE_CONFIG_USE_FREERTOS == 1"
#endif

#if (KJ_POOL_CONFIG_USE_FREERTOS != 1)
#error "kj_pt FreeRTOS implementation requires KJ_POOL_CONFIG_USE_FREERTOS == 1"
#endif

#if (configUSE_MUTEXES != 1)
#error "kj_pt FreeRTOS implementation requires configUSE_MUTEXES == 1"
#endif
#endif /* KJ_PT_CONFIG_USE_FREERTOS */

#ifdef __cplusplus
extern "C"
{
#endif

/*
 * kj_pt - 基于 protothread 的协程调度器（要求 C99 或更新标准）。
 *
 * 一个 kj_pt_runner_t 管理多个协程。协程是一个返回 char 的函数，函数体内用
 * KJ_PT_BEGIN/KJ_PT_END 包裹，并用 KJ_PT_SLEEP_MS、KJ_PT_WAIT_UNTIL、
 * KJ_PT_WAIT_UNTIL_TIMEOUT 等宏等待，或用 KJ_PT_YIELD 让出、用
 * KJ_PT_SUSPEND 挂起自己。协程函数每次被调用时从上次停下的位置继续执行，
 * 因此不需要为每个协程分配独立的栈。
 *
 * KJ_PT_WAIT_THREAD 允许在一个协程中同步调用另一个协程（子协程），直到子
 * 协程结束；子协程的等待、让出、挂起语义与顶层协程一致，其定时等待会镜像
 * 到父协程，不影响 tickless 休眠计算。
 *
 * 实现通过配置头选择：
 * - KJ_PT_CONFIG_USE_FREERTOS == 0：裸机版。
 * - KJ_PT_CONFIG_USE_FREERTOS == 1：FreeRTOS 版，调度操作用实例内部的静态
 *   互斥量保护，并提供一个内部二值信号量用于 tickless 阻塞/唤醒。
 *
 * 时间基准：
 * - 每个 runner 在初始化时传入一个返回毫秒计数的回调。组件只用该回调计算
 *   等待是否到期，不要求固定周期的 tick，因此天然支持 tickless。
 * - kj_pt_runner_next_timeout_ms() 返回距离下一个定时等待到期的毫秒数；
 *   没有任何定时等待时返回 KJ_PT_NO_TIMEOUT；有协程执行了 KJ_PT_YIELD 时
 *   返回 0，表示需要立即再次调度。
 * - kj_pt_runner_can_sleep() 查询当前是否允许休眠：存在 yielded 协程或已到期
 *   的定时等待时返回 false；条件等待和被挂起的协程不阻止休眠。
 * - 调用方在协程全部运行完毕后按该结果休眠，再调用 process：
 *
 *       for (;;)
 *       {
 *           (void)kj_pt_runner_process(&runner, NULL);
 *           if (kj_pt_runner_can_sleep(&runner))
 *           {
 *               kj_pt_runner_wait(&runner,
 *                                 kj_pt_runner_next_timeout_ms(&runner));
 *           }
 *       }
 *
 * 返回值：
 * - 会修改状态、可能失败的操作（init/add/remove/resume/process）返回
 *   kj_common 的 kj_ret_t：KJ_OK 表示成功，其它值为具体错误码。
 * - 只读查询（can_sleep/next_timeout_ms）仍返回各自的取值，runner 为空或
 *   未初始化时返回保守值（false / KJ_PT_NO_TIMEOUT），调用方应以 process
 *   的结果判断实例是否可用。
 *
 *   允许休眠且 next_timeout_ms() 返回 KJ_PT_NO_TIMEOUT 时，wait 会一直睡到
 *   外部事件唤醒。条件变量发生变化时（包括在同一 runner 的其它协程中修改）
 *   调用 kj_pt_runner_wake()，让 wait 提前返回。
 *
 * 线程安全（FreeRTOS 版）：
 * - kj_pt_runner_add()、kj_pt_runner_remove()、kj_pt_runner_resume()、
 *   kj_pt_runner_wake() 可以从不同任务并发调用，内部用 runner 的静态互斥量
 *   保护。
 * - kj_pt_runner_process()、kj_pt_runner_next_timeout_ms()、
 *   kj_pt_runner_can_sleep()、kj_pt_runner_wait() 必须由同一个 runner 任务
 *   调用。process 有重入保护，重入时返回 KJ_ERR_BUSY。
 * - process 执行用户协程时不持有 runner 互斥量，因此协程内部可以安全地调用
 *   add/remove/resume/wake，包括删除当前协程。remove 只是设置标记，真正的
 *   链表摘除和条目归还发生在 process 的安全点，不会在协程运行期间释放其
 *   内存。
 * - 组件只使用任务上下文 API，不提供 FromISR 接口，中断中请勿调用。
 *
 * 线程安全（裸机版）：
 * - 默认要求所有调用都在同一上下文。需要跨上下文调用 add/remove/resume/wake
 *   时，注入 KJ_PT_CONFIG_LOCK/UNLOCK；它们只保护 runner 的内部状态，不覆盖
 *   用户协程的执行。
 * - kj_pt_runner_wake() 只写一个 volatile 标志，可以在中断中调用（前提是
 *   目标平台对字节访问是原子的）。add/remove/resume 会操作队列、内存池或
 *   挂起标志，除非注入的锁在中断中也可用，否则不要在中断中调用。
 *
 * 协程编写限制：
 * - 协程函数内不能使用 switch 语句（protothread 用 switch 实现局部续体），
 *   请改用 if/else。
 * - 每个等待/让出/挂起宏（KJ_PT_SLEEP_MS、KJ_PT_WAIT_UNTIL、
 *   KJ_PT_WAIT_UNTIL_TIMEOUT、KJ_PT_YIELD、KJ_PT_SUSPEND、
 *   KJ_PT_WAIT_THREAD）必须独占一行；同一行出现两个这类宏会导致续体行号
 *   冲突。
 * - 需要跨等待点保留的局部变量必须声明为 static；普通局部变量在函数返回后
 *   会丢失。只在一个等待点之前使用、不跨越等待点的局部变量可以正常使用。
 * - 协程函数必须通过 KJ_PT_END 结束；到达 END 后续体和等待状态复位，下一次
 *   process 会从函数开头重新执行（协程不会被自动删除）。要停止协程请调用
 *   kj_pt_remove() 或 kj_pt_runner_remove()。
 * - 毫秒等待的时长和两次 tick 之差都必须小于 2^31 ms，否则无符号回绕判断
 *   会失效。
 *
 * 内存：
 * - runner 由调用方提供；协程条目存储区和 tick 回调也由调用方提供。
 * - 协程条目存储区大小决定最多能同时存在多少个协程：
 *       thread_count = thread_mem_size / kj_pt_thread_entry_size()
 *   可用 kj_pt_thread_entry_size() 精确计算每个协程占用的字节数。
 * - add 队列的存储区内嵌在 kj_pt_runner_t 中，深度由
 *   KJ_PT_CONFIG_ADD_QUEUE_DEPTH 配置。add 只入队，下一次 process 开始时才
 *   真正插入运行链表；队列满时 add 返回 KJ_ERR_BUSY。
 *
 * 本组件没有全局或文件级静态变量，因此不需要 retention 配置宏；runner、
 * 协程条目内存和 tick 回调的状态是否低功耗保持，由调用方决定。
 */

/* 协程本次被调用后仍在等待（由等待宏返回给 runner）。 */
#define KJ_PT_WAITING ((char)0)

/* 协程执行到 KJ_PT_END（不等于被删除，下一次 process 会重新开始）。 */
#define KJ_PT_EXITED ((char)1)

/* 协程执行了 KJ_PT_YIELD，下一次 process 从宏后面继续。 */
#define KJ_PT_YIELDED ((char)2)

/* 协程执行了 KJ_PT_SUSPEND，等待 kj_pt_runner_resume()。 */
#define KJ_PT_SUSPENDED ((char)3)

/* next_timeout_ms 的返回值：当前没有定时等待。 */
#define KJ_PT_NO_TIMEOUT 0xFFFFFFFFu

typedef struct kj_pt kj_pt_t;
typedef struct kj_pt_runner kj_pt_runner_t;

/*
 * 协程函数原型。
 * pt:  当前协程实例，等待宏和 kj_pt_remove() 都使用它。
 * ctx: kj_pt_runner_add() 时传入的用户上下文。
 *
 * 返回值应为 KJ_PT_WAITING、KJ_PT_YIELDED、KJ_PT_SUSPENDED 或
 * KJ_PT_EXITED；等待/让出/挂起宏会自动返回。
 */
typedef char (*kj_pt_thread_fn_t)(kj_pt_t *pt, void *ctx);

/* 毫秒时间源：返回单调递增的毫秒计数，允许在 uint32_t 范围内回绕。 */
typedef uint32_t (*kj_pt_tick_fn_t)(void *ctx);

/*
 * 协程实例。字段由组件维护，调用方只应把指针传给等待宏和删除接口。
 */
struct kj_pt
{
    /*
     * protothread 局部续体，保存等待点所在源码行号。使用 32 位而不是 16 位：
     * 生成代码、合并源文件或 #line 重编号后，行号可能超过 65535；16 位会
     * 静默截断，导致恢复点错误或等待点丢失。32 位在 32/64 位平台上不增加
     * 结构体大小（字段顺序已按对齐要求重排）。
     */
    uint32_t lc;
    uint32_t deadline_ms;     /* 定时等待的绝对到期时刻 */
    uint16_t flags;           /* 等待/定时/让出标志 */
    uint8_t remove_requested; /* 删除请求标记，由 runner 在安全点处理 */
    /*
     * 挂起标志。单独使用一个字节而不是放入 flags：resume 可能由其它任务调用，
     * 对 flags 做读-改-写会与协程自身更新 WAITING/TIMED 冲突，丢失状态。
     * 字节读写本身是原子的，因此挂起/恢复只影响这一个标志。
     */
    volatile uint8_t suspended;
    kj_pt_runner_t *runner;   /* 所属 runner */
};

/*
 * 配置检查：add 队列存储区按 KJ_PT_CONFIG_ADD_QUEUE_DEPTH * sizeof(kj_pt_t *)
 * 计算。深度由调用方配置，这里在编译期确认乘积不会超出 32 位 size_t 范围，
 * 避免在 32 位目标上静默回绕成过小的存储区。
 */
KJ_STATIC_ASSERT(KJ_PT_CONFIG_ADD_QUEUE_DEPTH <=
                 (0xFFFFFFFFu / sizeof(kj_pt_t *)));

/*
 * add 队列存储区。使用联合体保证满足 FreeRTOS 静态队列的对齐要求。
 * 该类型是内部实现细节，随 kj_pt_runner_t 一起由调用方分配。
 */
typedef union kj_pt_add_queue_storage
{
    uint8_t bytes[KJ_PT_CONFIG_ADD_QUEUE_DEPTH * sizeof(kj_pt_t *)];
    uint64_t align_u64;
    void *align_ptr;
    long double align_long_double;
} kj_pt_add_queue_storage_t;

/*
 * 协程调度器实例。由调用方分配并保持有效，不要复制。
 *
 * FreeRTOS 版中的锁/信号量控制块内嵌在结构体内，句柄指向这些内嵌控制块，
 * 因此复制结构体会破坏句柄。
 */
struct kj_pt_runner
{
    kj_dlink_t thread_list;   /* 正在运行的协程链表 */
    kj_queue_t add_queue;     /* 待插入的协程指针队列 */
    kj_pool_t thread_pool;    /* 协程条目内存池 */

    kj_pt_tick_fn_t tick_fn;  /* 毫秒时间源 */
    void *tick_ctx;           /* 时间源上下文 */

    uint8_t initialized;      /* init 成功的标志 */
    uint8_t processing;       /* process 重入保护 */

#if KJ_PT_CONFIG_USE_FREERTOS
    StaticSemaphore_t lock_control;
    SemaphoreHandle_t lock;
    StaticSemaphore_t wake_control;
    SemaphoreHandle_t wake;
#else
    void *lock_ctx;           /* 调用方私有；组件不读不写，用于按实例注入锁 */
    volatile uint8_t wake_pending;
#endif

    kj_pt_add_queue_storage_t add_queue_storage;
};

/*
 * 初始化 runner。
 *
 * thread_mem:      协程条目存储区，至少在 runner 使用期间保持有效。
 * thread_mem_size: 存储区字节数。可容纳的协程数量为
 *                  thread_mem_size / kj_pt_thread_entry_size()，至少为 1。
 * tick_fn:         毫秒时间源，不能为 NULL。
 * tick_ctx:        传给 tick_fn 的上下文。
 *
 * 返回 KJ_OK 表示成功，其它值表示失败：
 * - KJ_ERR_NULL：runner、thread_mem 或 tick_fn 为 NULL；
 * - KJ_ERR_INVALID_ADDR：thread_mem 未按指针大小对齐；
 * - KJ_ERR_INVALID_LENGTH：thread_mem_size 小于一个协程条目；
 * - KJ_ERR_NO_MEM：FreeRTOS 静态互斥量/信号量创建失败；
 * - KJ_ERR_INTERNAL：内部队列初始化失败。
 *
 * 初始化必须在任何并发操作之前完成。裸机版不修改 lock_ctx；需要按实例加锁
 * 时，请在 init 之后、并发访问之前设置它。重复 init 会丢弃原有协程；初始化
 * 失败后 runner 处于未初始化状态，原有协程同样失效，必须重新 init。
 */
kj_ret_t kj_pt_runner_init(kj_pt_runner_t *runner,
                           void *thread_mem,
                           uint32_t thread_mem_size,
                           kj_pt_tick_fn_t tick_fn,
                           void *tick_ctx);

/*
 * 返回一个协程条目占用的字节数，用于计算 thread_mem 容量。
 */
uint32_t kj_pt_thread_entry_size(void);

/*
 * 添加一个协程。成功时通过 pt_out 返回协程句柄。
 *
 * 返回 KJ_OK 表示已入队；失败时 pt_out 被置为 NULL，可能的值：
 * - KJ_ERR_NULL：runner、thread_fn 或 pt_out 为 NULL；
 * - KJ_ERR_INVALID_STATE：runner 未初始化；
 * - KJ_ERR_NO_MEM：协程条目内存池已耗尽；
 * - KJ_ERR_BUSY：add 队列已满。
 *
 * 协程不会立即运行，而是在下一次 process 开始时插入运行链表。
 *
 * FreeRTOS 版可从任意任务调用；裸机版是否可跨上下文调用取决于注入的锁。
 */
kj_ret_t kj_pt_runner_add(kj_pt_runner_t *runner,
                          kj_pt_thread_fn_t thread_fn,
                          void *ctx,
                          kj_pt_t **pt_out);

/*
 * 请求删除指定协程。
 * 只设置删除标记并唤醒 runner；真正的摘除和内存归还发生在 process 的安全点。
 * 因此调用后协程不会立即消失，但在安全点之后不会再运行。删除当前正在执行的
 * 协程是允许的：本次调用返回后不会再进入该协程，其条目也不会在协程执行期间
 * 被释放。
 *
 * 返回 KJ_OK 表示请求已记录；失败时可能的值：
 * - KJ_ERR_NULL：runner 或 pt 为 NULL；
 * - KJ_ERR_INVALID_STATE：runner 未初始化；
 * - KJ_ERR_NOT_FOUND：pt 已经不属于任何 runner（已删除）；
 * - KJ_ERR_INVALID_PARAM：pt 属于另一个 runner；
 * - KJ_ERR_ALREADY_EXISTS：删除请求已经记录过。
 *
 * FreeRTOS 版可从任意任务调用；裸机版是否可跨上下文调用取决于注入的锁。
 */
kj_ret_t kj_pt_runner_remove(kj_pt_runner_t *runner, kj_pt_t *pt);

/*
 * 删除当前协程（kj_pt_runner_remove(pt->runner, pt) 的便捷形式）。
 * 典型用法是在协程函数内部调用。
 *
 * 该函数读取 pt->runner 后转调 kj_pt_runner_remove()；请勿在其它任务中对
 * 一个可能已被删除的 pt 调用它。pt 为 NULL 返回 KJ_ERR_NULL，pt 已经删除
 * 返回 KJ_ERR_NOT_FOUND，其余返回值同 kj_pt_runner_remove()。
 */
kj_ret_t kj_pt_remove(kj_pt_t *pt);

/*
 * 恢复一个被 KJ_PT_SUSPEND 挂起的协程。
 * 清除挂起标志并唤醒 runner；协程在下一个调度周期从 KJ_PT_SUSPEND 宏之后
 * 继续执行。对未被挂起的协程调用是安全的空操作。
 *
 * 返回 KJ_OK 表示该协程原本处于挂起状态并已恢复；失败时可能的值：
 * - KJ_ERR_NULL：runner 或 pt 为 NULL；
 * - KJ_ERR_INVALID_STATE：runner 未初始化、pt 已请求删除或 pt 未挂起；
 * - KJ_ERR_NOT_FOUND：pt 已经不属于任何 runner（已删除）；
 * - KJ_ERR_INVALID_PARAM：pt 属于另一个 runner。
 *
 * FreeRTOS 版可从任意任务调用；裸机版是否可跨上下文调用取决于注入的锁。
 * 若 resume 与协程执行 KJ_PT_SUSPEND 并发，最终状态取决于两者的时序。
 */
kj_ret_t kj_pt_runner_resume(kj_pt_runner_t *runner, kj_pt_t *pt);

/*
 * 恢复指定协程（kj_pt_runner_resume(pt->runner, pt) 的便捷形式）。
 *
 * 该函数读取 pt->runner 后转调 kj_pt_runner_resume()；请勿在其它任务中对
 * 一个可能已被删除的 pt 调用它。pt 为 NULL 返回 KJ_ERR_NULL，pt 已经删除
 * 返回 KJ_ERR_NOT_FOUND，其余返回值同 kj_pt_runner_resume()。
 */
kj_ret_t kj_pt_resume(kj_pt_t *pt);

/*
 * 运行一个调度周期：先处理待添加队列和已请求删除的协程，再依次调用链表中
 * 每个协程一次（被 KJ_PT_SUSPEND 挂起的协程跳过）。执行协程期间不持有
 * runner 锁，因此协程内可以 add/remove/resume。
 *
 * 返回 KJ_OK 表示本次调度周期正常完成；non_empty 非空时写入链表是否仍
 * 非空（即以后是否还需要继续调度）。失败时可能的值：
 * - KJ_ERR_NULL：runner 为 NULL；
 * - KJ_ERR_INVALID_STATE：runner 未初始化或内部锁不可用；
 * - KJ_ERR_BUSY：本次调用发生重入；
 * - KJ_ERR_INTERNAL：调度结束后重新加锁失败。
 *
 * 失败时不执行任何协程；non_empty 在入口处先被置为 false。只能由同一个
 * runner 任务调用。
 */
kj_ret_t kj_pt_runner_process(kj_pt_runner_t *runner, bool *non_empty);

/*
 * 计算距离下一个定时等待到期的毫秒数。
 * - 没有定时等待（例如所有协程都在等待条件、被挂起，或链表为空）时返回
 *   KJ_PT_NO_TIMEOUT。
 * - 有协程执行了 KJ_PT_YIELD 时返回 0：让出的协程需要立即再次调度，runner
 *   不能休眠。
 * - 已经到期的定时等待返回 0。
 *
 * 必须在 process 之后、由同一个 runner 任务调用。
 */
uint32_t kj_pt_runner_next_timeout_ms(kj_pt_runner_t *runner);

/*
 * 查询当前是否允许系统休眠。
 *
 * 返回 true 表示没有协程需要立即再次执行，调用方可以按
 * kj_pt_runner_next_timeout_ms() 的结果休眠：
 * - 返回 KJ_PT_NO_TIMEOUT：可以一直休眠，直到外部事件调用 wake。
 * - 返回 N：最多休眠 N 毫秒。
 * 返回 false 表示存在 yielded 协程或已到期的定时等待，应先再次 process。
 *
 * 等待条件和被挂起的协程默认不阻止休眠；如果某个条件等待不能被长时间休眠
 * 耽误，请改用 KJ_PT_WAIT_UNTIL_TIMEOUT 做有界轮询，或由外部定时唤醒。
 *
 * 与 next_timeout_ms() 一样，必须在 process 之后、由同一个 runner 任务调用。
 * runner 为 NULL 或未初始化时返回 false。
 */
bool kj_pt_runner_can_sleep(kj_pt_runner_t *runner);

/*
 * 休眠，直到超时、被 kj_pt_runner_wake() 唤醒，或底层低功耗钩子返回。
 *
 * timeout_ms: 最长休眠时间；KJ_PT_NO_TIMEOUT 表示没有定时唤醒需求。
 * - FreeRTOS 版：在内部二值信号量上阻塞，时间由 pdMS_TO_TICKS() 换算。
 * - 裸机版：调用 KJ_PT_CONFIG_IDLE(timeout_ms)；默认钩子为空，立即返回。
 *
 * 只能由 runner 任务调用。裸机版的钩子应能被外部事件中断，否则会睡满超时。
 */
void kj_pt_runner_wait(kj_pt_runner_t *runner, uint32_t timeout_ms);

/*
 * 唤醒正在 kj_pt_runner_wait() 中休眠的 runner。
 *
 * 当外部条件（协程等待的条件）发生变化时调用。FreeRTOS 版给出内部二值
 * 信号量，只支持任务上下文；裸机版只设置标志，可以在中断中调用。
 */
void kj_pt_runner_wake(kj_pt_runner_t *runner);

/*
 * 以下函数由等待宏调用，不应直接使用。
 * 它们只在协程执行期间（即 process 内部）调用，不需要额外加锁。
 */
bool kj_pt_wait_ms(kj_pt_t *pt, uint32_t ms);
bool kj_pt_wait_until_timeout(kj_pt_t *pt,
                              bool condition,
                              uint32_t timeout_ms,
                              bool *timed_out);

/*
 * 执行子协程一次，由 KJ_PT_WAIT_THREAD 宏调用，不应直接使用。
 *
 * 返回子协程本次的返回值：
 * - KJ_PT_EXITED：子协程已经结束（执行到 KJ_PT_END 或删除自己），父协程
 *   可以继续执行。
 * - KJ_PT_WAITING/KJ_PT_YIELDED/KJ_PT_SUSPENDED：子协程仍在等待，父协程
 *   应把该值返回给 runner。
 *
 * 函数会清除父协程原有的等待/让出状态，并把子协程的定时等待和让出状态
 * 镜像到父协程，使 kj_pt_runner_next_timeout_ms()/can_sleep() 能正确安排
 * 休眠。
 *
 * pt、child、thread_fn 均不能为 NULL，且 child 必须与 pt 不同。
 */
char kj_pt_wait_thread(kj_pt_t *pt,
                       kj_pt_t *child,
                       kj_pt_thread_fn_t thread_fn,
                       void *ctx);

/*
 * 局部续体实现。
 *
 * 以下 switch 实现派生自 Contiki 的 lc-switch.h，保留原始 BSD 许可：
 *
 * Copyright (c) 2004-2005, Swedish Institute of Computer Science.
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 * 3. Neither the name of the Institute nor the names of its contributors
 *    may be used to endorse or promote products derived from this software
 *    without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE INSTITUTE AND CONTRIBUTORS ``AS IS'' AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED. IN NO EVENT SHALL THE INSTITUTE OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
 * OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
 * HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 * LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
 * OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 *
 * This file is part of the Contiki operating system.
 * Author: Adam Dunkels <adam@sics.se>
 */

/* 内部标志。 */
#define KJ_PT_FLAG_WAITING 0x0001u
#define KJ_PT_FLAG_TIMED   0x0002u
#define KJ_PT_FLAG_YIELDED 0x0004u

#define KJ_PT_LC_RESUME(lc) switch (lc) { case 0:

/*
 * 记录续体行号并生成 case 标签。fall through 注释用于抑制
 * -Wimplicit-fallthrough：进入 case 后本来就要继续执行后面的代码。
 */
#define KJ_PT_LC_SET(lc) \
    (lc) = (uint32_t)__LINE__; \
    /* fall through */ \
    case __LINE__:

#define KJ_PT_LC_END(lc) \
    default: \
        break; \
    }

/*
 * 协程函数体开始。必须放在局部变量声明之后、所有等待宏之前。
 */
#define KJ_PT_BEGIN(pt) KJ_PT_LC_RESUME((pt)->lc)

/*
 * 协程函数体结束。复位续体和等待状态，并返回 KJ_PT_EXITED。
 * 下一次 process 会从函数开头重新执行该协程。
 */
#define KJ_PT_END(pt) \
    KJ_PT_LC_END((pt)->lc); \
    (pt)->lc = 0u; \
    (pt)->flags = 0u; \
    (pt)->deadline_ms = 0u; \
    (pt)->suspended = 0u; \
    return KJ_PT_EXITED

/*
 * 等待条件成立。条件在每次 process 时重新求值；条件不成立时让出。
 * 不涉及定时器，因此不影响 next_timeout_ms()。
 */
#define KJ_PT_WAIT_UNTIL(pt, condition) \
    do \
    { \
        KJ_PT_LC_SET((pt)->lc); \
        if (!(condition)) \
        { \
            (pt)->flags = (uint16_t)((pt)->flags | KJ_PT_FLAG_WAITING); \
            return KJ_PT_WAITING; \
        } \
        (pt)->flags = (uint16_t)((pt)->flags & \
                                 (uint16_t)~(uint16_t)(KJ_PT_FLAG_WAITING | KJ_PT_FLAG_TIMED)); \
    } while (0)

/*
 * 原地等待 ms 毫秒。首次执行时记录到期时刻，之后每次 process 检查是否到期。
 * 到期后继续执行；等待期间让出。
 *
 * ms 为 0 时立即继续，不让出。
 */
#define KJ_PT_SLEEP_MS(pt, ms) \
    do \
    { \
        KJ_PT_LC_SET((pt)->lc); \
        if (!kj_pt_wait_ms((pt), (ms))) \
        { \
            return KJ_PT_WAITING; \
        } \
    } while (0)

/*
 * 等待条件成立，最多等待 timeout_ms 毫秒。
 * - 条件成立：继续执行，*timed_out 置 false。
 * - 条件不成立且到期：继续执行，*timed_out 置 true。
 * - 条件与到期同时满足时按条件成立处理（false）。
 *
 * timed_out 可以为 NULL。timeout_ms 为 0 时，只要条件不成立就立即超时。
 */
#define KJ_PT_WAIT_UNTIL_TIMEOUT(pt, condition, timeout_ms, timed_out) \
    do \
    { \
        KJ_PT_LC_SET((pt)->lc); \
        if (!kj_pt_wait_until_timeout((pt), (condition), (timeout_ms), (timed_out))) \
        { \
            return KJ_PT_WAITING; \
        } \
    } while (0)

/*
 * 在当前协程中同步调用另一个协程，直到它执行到 KJ_PT_END 或删除自己。
 *
 * child:     子协程实例，由调用方提供，必须与 pt 不同。子协程的续体要跨
 *            process 保留，因此必须使用 static 存储或放进 ctx，不能是
 *            普通栈变量。不要在多个协程中同时使用同一个 child，否则各自的
 *            续体会互相覆盖。
 * thread_fn: 子协程函数，签名与顶层协程相同。
 * ctx:       传给 thread_fn 的上下文。
 *
 * 子协程内部的等待/让出/挂起语义与顶层协程一致：子协程等待时父协程也从
 * 这里返回，下一次 process 从宏后面继续并再次进入子协程。子协程的定时等待
 * 和让出状态会镜像到父协程，next_timeout_ms()/can_sleep() 因此能正确安排
 * 休眠，调用方不需要额外处理。
 *
 * 子协程不占用 runner 的协程条目，也不在运行链表中，因此不计入 thread_mem
 * 的容量；但它的调用帧仍占用父协程所在任务的栈。子协程被 KJ_PT_SUSPEND
 * 挂起时不会阻止父协程被调度，可用 kj_pt_runner_resume(runner, child) 恢复；
 * 子协程删除自己（kj_pt_remove(child)）等价于调用结束。
 *
 * 宏在第一次进入时复位 child，之后同一行的再次进入从子协程上次的等待点
 * 继续。子协程结束后，父协程从宏后面继续；在下一轮循环中再次调用本宏会
 * 重新启动子协程。
 *
 * 子协程函数内同样不能使用 switch 语句，且每个等待宏必须独占一行。
 */
#define KJ_PT_WAIT_THREAD(pt, child, thread_fn, ctx) \
    do \
    { \
        (child)->lc = 0u; \
        (child)->flags = 0u; \
        (child)->deadline_ms = 0u; \
        (child)->remove_requested = 0u; \
        (child)->suspended = 0u; \
        (child)->runner = (pt)->runner; \
        KJ_PT_LC_SET((pt)->lc); \
        { \
            char kj_pt_child_status = \
                kj_pt_wait_thread((pt), (child), (thread_fn), (ctx)); \
            if (kj_pt_child_status != KJ_PT_EXITED) \
            { \
                return kj_pt_child_status; \
            } \
        } \
    } while (0)

/*
 * 主动让出 CPU，返回 runner；下一次 process 立即从宏后面继续执行。
 * 只让出一次，不需要显式恢复。
 *
 * 该宏是语句，不产生值。需要把计算结果带出协程时，请在调用前写入 ctx 或
 * static 变量，因为函数返回后普通局部变量会丢失。
 *
 * 有协程处于让出状态时，next_timeout_ms() 返回 0、can_sleep() 返回 false，
 * runner 不会休眠；下一次 process 后自动恢复。
 */
#define KJ_PT_YIELD(pt) \
    do \
    { \
        (pt)->flags = (uint16_t)((pt)->flags & \
                                 (uint16_t)~(uint16_t)KJ_PT_FLAG_YIELDED); \
        KJ_PT_LC_SET((pt)->lc); \
        if (((pt)->flags & KJ_PT_FLAG_YIELDED) == 0u) \
        { \
            (pt)->flags = (uint16_t)((pt)->flags | KJ_PT_FLAG_YIELDED); \
            return KJ_PT_YIELDED; \
        } \
        (pt)->flags = (uint16_t)((pt)->flags & \
                                 (uint16_t)~(uint16_t)KJ_PT_FLAG_YIELDED); \
    } while (0)

/*
 * 显式挂起当前协程，直到其它上下文调用 KJ_PT_RESUME(pt)（或
 * kj_pt_runner_resume()）。与 KJ_PT_YIELD 不同，挂起不会自动恢复，并且不
 * 阻止系统休眠。
 *
 * 挂起期间 process 会跳过该协程；对挂起中的协程调用 remove 同样有效。
 */
#define KJ_PT_SUSPEND(pt) \
    do \
    { \
        (pt)->suspended = 1u; \
        KJ_PT_LC_SET((pt)->lc); \
        if ((pt)->suspended != 0u) \
        { \
            return KJ_PT_SUSPENDED; \
        } \
    } while (0)

/*
 * 恢复被 KJ_PT_SUSPEND 挂起的协程，等价于 kj_pt_resume(pt)。
 * 这是一个返回 kj_ret_t 的表达式：KJ_OK 表示已恢复，其它值为错误码。
 */
#define KJ_PT_RESUME(pt) kj_pt_resume(pt)

#ifdef __cplusplus
}
#endif

#endif /* KJ_PT_H */
