# kj_pt

基于 protothread 的协程调度器（C99，无动态内存分配，无独立协程栈）。
通过配置头在“裸机版”和“FreeRTOS 版”两种实现之间选择。

## 用途

- 用一个任务上下文交替执行多个协作式流程（周期性任务、状态机、等待条件的
  业务流程），而不需要为每个流程分配独立栈。
- 每个协程保存一个 32 位续体和少量等待状态；挂起/恢复不涉及上下文切换。
- 支持按毫秒等待、等待条件、带超时等待条件，以及主动让出一轮（`KJ_PT_YIELD`）
  和显式挂起/恢复（`KJ_PT_SUSPEND`/`KJ_PT_RESUME`）。
- 支持在一个协程中同步调用另一个协程（`KJ_PT_WAIT_THREAD`），把可复用的
  子流程写成独立协程，由父协程等待其结束。
- 协程条目存储区、runner 和毫秒时间源都由调用方提供，组件不做任何内存分配。
- 时间判断基于毫秒计数和绝对到期时刻，不要求固定周期 tick，天然支持 tickless：
  调用方可用 `kj_pt_runner_next_timeout_ms()` 得到本次最长休眠时间。

## 接口

契约头：`include/kj_pt.h`

```c
#include "kj_pt.h"

static kj_pt_runner_t runner;
static uint64_t thread_mem[32]; /* 32 * 8 = 256 字节，可容纳若干协程 */

static uint32_t platform_now_ms(void *ctx)
{
    (void)ctx;
    return my_millis();
}

static char blink_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    for (;;)
    {
        led_toggle();
        KJ_PT_SLEEP_MS(pt, 500u);
    }
    KJ_PT_END(pt);
}

static char wait_thread(kj_pt_t *pt, void *ctx)
{
    bool timed_out = false;

    (void)ctx;

    KJ_PT_BEGIN(pt);
    KJ_PT_WAIT_UNTIL(pt, m_ready);                 /* 一直等到条件成立 */
    KJ_PT_WAIT_UNTIL_TIMEOUT(pt, m_ready, 1000u, &timed_out);
    if (timed_out)
    {
        /* 超时处理 */
    }
    (void)kj_pt_remove(pt);                        /* 结束并删除自己 */
    KJ_PT_END(pt);
}

void init(void)
{
    kj_pt_t *pt;

    if (kj_pt_runner_init(&runner, thread_mem, sizeof(thread_mem),
                          platform_now_ms, NULL) != KJ_OK)
    {
        /* 参数非法或初始化失败 */
        return;
    }

    /* 句柄可保存下来用于 resume/remove；不需要时用临时变量接收即可。 */
    (void)kj_pt_runner_add(&runner, blink_thread, NULL, &pt);
    (void)kj_pt_runner_add(&runner, wait_thread, NULL, &pt);
}

void runner_task(void)
{
    for (;;)
    {
        (void)kj_pt_runner_process(&runner, NULL);
        if (kj_pt_runner_can_sleep(&runner))
        {
            kj_pt_runner_wait(&runner,
                              kj_pt_runner_next_timeout_ms(&runner));
        }
    }
}
```

主动让出与显式挂起：

```c
static char worker_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    /* ... */
    KJ_PT_YIELD(pt);      /* 让出一次，下一轮 process 立即继续 */
    /* ... */
    KJ_PT_SUSPEND(pt);    /* 挂起，直到其它上下文调用 KJ_PT_RESUME */
    /* ... */
    KJ_PT_END(pt);
}

/* worker_pt 为 kj_pt_runner_add() 通过 pt_out 返回的句柄。
 * 在其它协程、任务或主循环中恢复；返回 kj_ret_t，KJ_OK 表示已恢复。 */
(void)KJ_PT_RESUME(worker_pt);
```

在协程中调用协程：

```c
/* 子协程，可以像顶层协程一样等待、让出或挂起。 */
static char handshake_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    send_request();
    KJ_PT_SLEEP_MS(pt, 100u);
    KJ_PT_WAIT_UNTIL(pt, m_response_ready);
    KJ_PT_END(pt);
}

static char main_thread(kj_pt_t *pt, void *ctx)
{
    /* 子协程的续体要跨 process 保留，必须使用 static 存储或放进 ctx。 */
    static kj_pt_t child;

    (void)ctx;

    KJ_PT_BEGIN(pt);
    KJ_PT_WAIT_THREAD(pt, &child, handshake_thread, NULL); /* 等待子协程结束 */
    /* 子协程结束后从这里继续；定时等待由父协程代为计入休眠时间。 */
    KJ_PT_END(pt);
}
```

调度接口：

| 接口 | 说明 |
| --- | --- |
| `kj_pt_runner_init(runner, thread_mem, size, tick_fn, tick_ctx)` | 初始化 runner；返回 `kj_ret_t`。重复 init 会丢弃原有协程，失败后 runner 不可用，必须重新 init |
| `kj_pt_thread_entry_size()` | 返回单个协程条目的字节数，用于计算存储区容量 |
| `kj_pt_runner_add(runner, thread_fn, ctx, pt_out)` | 添加协程；成功时通过 `pt_out` 返回句柄，下一次 process 才进入运行链表；失败返回错误码，`*pt_out` 置 `NULL` |
| `kj_pt_runner_remove(runner, pt)` | 请求删除指定协程；只设置标记并唤醒 |
| `kj_pt_remove(pt)` | 删除当前协程的便捷形式 |
| `kj_pt_runner_resume(runner, pt)` | 恢复被 `KJ_PT_SUSPEND` 挂起的协程；清标志并唤醒 |
| `kj_pt_resume(pt)` | `kj_pt_runner_resume(pt->runner, pt)` 的便捷形式 |
| `kj_pt_runner_process(runner, non_empty)` | 运行一个调度周期；成功返回 `KJ_OK`，`non_empty` 非空时写入链表是否仍非空；重入返回 `KJ_ERR_BUSY`；挂起的协程被跳过 |
| `kj_pt_runner_next_timeout_ms(runner)` | 距下一个定时等待到期的毫秒数；有 yielded 协程或已到期等待返回 `0`；没有定时等待返回 `KJ_PT_NO_TIMEOUT` |
| `kj_pt_runner_can_sleep(runner)` | 当前是否允许休眠；存在 yielded 协程或已到期等待时返回 `false`；runner 为空或未初始化也返回 `false` |
| `kj_pt_runner_wait(runner, timeout_ms)` | 休眠到超时或被唤醒；FreeRTOS 版阻塞在内部二值信号量上 |
| `kj_pt_runner_wake(runner)` | 唤醒 `wait`；外部条件变化时调用 |

调度类接口统一返回 `kj_common` 的 `kj_ret_t`（`KJ_OK` 为 0）。常用错误码：

| 错误码 | 出现场景 |
| --- | --- |
| `KJ_ERR_NULL` | 必需指针为 `NULL`（runner、thread_mem、tick_fn、thread_fn、pt_out、pt 等） |
| `KJ_ERR_INVALID_ADDR` | `thread_mem` 未按指针大小对齐 |
| `KJ_ERR_INVALID_LENGTH` | `thread_mem_size` 小于一个协程条目 |
| `KJ_ERR_INVALID_STATE` | runner 未初始化、协程未挂起、协程已请求删除 |
| `KJ_ERR_INVALID_PARAM` | `pt` 属于另一个 runner |
| `KJ_ERR_NOT_FOUND` | `pt` 已经删除、不属于任何 runner |
| `KJ_ERR_ALREADY_EXISTS` | 重复请求删除同一协程 |
| `KJ_ERR_NO_MEM` | 协程条目内存池耗尽，或 FreeRTOS 静态对象创建失败 |
| `KJ_ERR_BUSY` | add 队列已满，或 `process` 重入 |
| `KJ_ERR_INTERNAL` | 内部队列初始化失败，或 `process` 第二次加锁失败 |

`can_sleep()` 和 `next_timeout_ms()` 是只读查询，保持各自的返回值语义；
需要判断 runner 是否可用时，以 `process()` 的返回值为准。

协程宏：

| 宏 | 说明 |
| --- | --- |
| `KJ_PT_BEGIN(pt)` / `KJ_PT_END(pt)` | 协程函数体开始/结束；`END` 复位续体和全部状态并返回 `KJ_PT_EXITED` |
| `KJ_PT_WAIT_UNTIL(pt, cond)` | 条件不成立时让出，每次 process 重新求值；不参与定时计算 |
| `KJ_PT_SLEEP_MS(pt, ms)` | 原地等待 `ms` 毫秒；`0` 立即继续、不让出 |
| `KJ_PT_WAIT_UNTIL_TIMEOUT(pt, cond, ms, timed_out)` | 等待条件，最多 `ms` 毫秒；条件先成立时 `*timed_out = false`，超时置 `true`，`timed_out` 可为 `NULL` |
| `KJ_PT_YIELD(pt)` | 主动让出 CPU；只让出一次，下一次 process 从宏后面继续，不需要 resume |
| `KJ_PT_SUSPEND(pt)` | 显式挂起当前协程；直到 `KJ_PT_RESUME(pt)` 或 `kj_pt_runner_resume()` |
| `KJ_PT_RESUME(pt)` | 恢复指定协程，等价于 `kj_pt_resume(pt)`；返回 `kj_ret_t` |
| `KJ_PT_WAIT_THREAD(pt, child, fn, ctx)` | 在当前协程中同步调用子协程 `child`/`fn`，直到它执行到 `KJ_PT_END` 或删除自己；子协程的定时/让出状态镜像到父协程 |

`KJ_PT_WAIT_THREAD` 的 `child` 必须是调用方提供的、与 `pt` 不同的
`kj_pt_t`，并且使用 `static` 存储或放进 `ctx`（普通局部变量跨 process 会
丢失）。不要在多个协程中同时使用同一个 `child`，否则各自的续体会互相覆盖。子协程不占用 runner 的协程条目，也不在运行链表中，因此不计入
`thread_mem` 容量；但它运行期间仍占用父协程所在任务的栈。子协程的定时等待
和让出状态由父协程代为镜像，`next_timeout_ms()`/`can_sleep()` 无需特殊处理。
子协程被 `KJ_PT_SUSPEND` 挂起时，用 `kj_pt_runner_resume(runner, child)`
恢复；子协程调用 `kj_pt_remove(child)` 等价于调用结束，父协程会继续执行。

命名统一使用组件名作为前缀：类型 `kj_pt_t`/`kj_pt_runner_t`，函数 `kj_pt_*`。

## 构建与依赖

`kj_pt` 依赖同仓库的 `kj_common`、`kj_dlink`、`kj_queue`、`kj_pool`。组件的
`CMakeLists.txt` 会先检查对应 target 是否已经存在，不存在时自动从同级目录
引入依赖，因此外部工程只需要引入 `kj_pt` 本身：

```cmake
add_subdirectory(components/kj_pt)
target_link_libraries(your_target PRIVATE kj_pt)
```

- 如果工程在引入 `kj_pt` 之前已经添加了这些依赖组件，`kj_pt` 会直接复用已有
  target，不会重复创建；引入 `kj_pt` 后不要再手动添加这些依赖。
- 依赖由 `kj_pt` 通过 `target_link_libraries(kj_pt PUBLIC ...)` 传递，链接
  `kj_pt` 即可获得全部头文件路径和库。
- 依赖关系不允许成环；`kj_pt` 只依赖上述四个基础组件。

## 两种实现

通过 `KJ_PT_CONFIG_USE_FREERTOS` 选择：

| 值 | 实现 | 说明 |
| --- | --- | --- |
| `0`（默认） | 裸机版 | 调度器本身不加锁；可注入临界区；低功耗由 `KJ_PT_CONFIG_IDLE` 钩子实现 |
| `1` | FreeRTOS 版 | runner 内部静态互斥量 + 二值信号量；add/remove/resume/wake 可跨任务调用 |

FreeRTOS 版有以下编译期要求，不满足会直接报错：

- `kj_queue` 也必须选择 FreeRTOS 实现（`KJ_QUEUE_CONFIG_USE_FREERTOS == 1`）。
- `kj_pool` 也必须选择 FreeRTOS 实现（`KJ_POOL_CONFIG_USE_FREERTOS == 1`）。
- `configUSE_MUTEXES == 1`；队列和池还要求 `configSUPPORT_STATIC_ALLOCATION == 1`。

两种实现的函数签名和调度语义一致。组件没有 `deinit`：需要重置时重新调用
`kj_pt_runner_init()`（原有协程全部失效）。

## 线程安全

FreeRTOS 版：

- `kj_pt_runner_add()`、`kj_pt_runner_remove()`、`kj_pt_runner_resume()`、
  `kj_pt_runner_wake()` 可以由不同任务并发调用，内部使用 runner 实例的静态
  互斥量保护。
- `kj_pt_runner_process()`、`kj_pt_runner_next_timeout_ms()`、
  `kj_pt_runner_can_sleep()`、`kj_pt_runner_wait()` 必须由同一个 runner 任务
  调用。`process` 有重入保护，重入时返回 `KJ_ERR_BUSY`。
- `process` 执行用户协程时**不持有** runner 互斥量。因此协程内部可以安全地
  调用 `add/remove/resume/wake`，包括删除当前协程；不会与内部状态更新互相
  阻塞。
- `remove` 只设置 `remove_requested` 标记，真正的链表摘除和条目归还发生在
  `process` 开始/结束的安全点，因此不会在协程执行期间释放其存储区。
- 挂起标志 `suspended` 单独占一个字节，resume 只写这一个字节，不会对协程
  正在更新的 `flags` 做读-改-写，因此不会丢失等待状态。
- 组件只使用任务上下文 API，不提供 `FromISR` 接口，中断中不能调用。

裸机版：

- 默认要求所有调用都在同一上下文。需要跨上下文调用 `add/remove/resume/wake`
  时，注入 `KJ_PT_CONFIG_LOCK/UNLOCK`；它们保护 runner 的内部状态，但不覆盖
  用户协程的执行，所以协程内部调用 `add/remove/resume` 不会造成锁重入。
- `add/remove` 会在持有 runner 锁期间调用 `kj_queue`/`kj_pool` 的接口。如果
  这两个组件也注入了同一把非递归锁，会发生嵌套死锁。推荐只注入 runner 锁，
  并让 queue/pool 的锁保持为空；如果必须同时使用，请使用不同的锁。
- `kj_pt_runner_wake()` 只写一个 `volatile` 标志，在目标平台对字节访问原子
  的前提下可以在中断中调用。`add/remove` 会操作队列和内存池，除非注入的锁
  在中断中也可用，否则不要在中断中调用。

两种实现共同的约束：

- 同一个 runner 的初始化与其它操作不能并发；初始化必须在并发访问开始之前完成。
- 不要复制 `kj_pt_runner_t`（FreeRTOS 版的句柄指向结构体内部的控制块）。
- 一个协程条目被安全点归还后，`kj_pt_t *` 立即失效，不能再传给任何接口。

## 配置

契约头与配置头分离：

```text
include/kj_pt.h                 契约：类型、接口、协程宏
config/kj_pt_config.h           组件自带默认配置，参与构建与测试
config/kj_pt_config_template.h  模板：复制成你自己的 kj_pt_config.h
```

| 宏 | 默认值 | 说明 |
| --- | --- | --- |
| `KJ_PT_CONFIG_USE_FREERTOS` | `0` | `0` = 裸机版；`1` = FreeRTOS 版 |
| `KJ_PT_CONFIG_ADD_QUEUE_DEPTH` | `16` | add 积压队列深度；必须 ≥ 1 |
| `KJ_PT_CONFIG_LOCK(runner)` | 空实现 | 裸机版临界区加锁钩子 |
| `KJ_PT_CONFIG_UNLOCK(runner)` | 空实现 | 裸机版临界区解锁钩子 |
| `KJ_PT_CONFIG_IDLE(timeout_ms)` | 空实现 | 裸机版低功耗入口，由 `kj_pt_runner_wait()` 调用 |
| `KJ_PT_CONFIG_FREERTOS_HEADER` | `"freertos/FreeRTOS.h"` | FreeRTOS 主头文件 |
| `KJ_PT_CONFIG_FREERTOS_SEMAPHORE_HEADER` | `"freertos/semphr.h"` | FreeRTOS 信号量头文件 |

低功耗钩子示例：

```c
#define KJ_PT_CONFIG_IDLE(timeout_ms) \
    platform_low_power_sleep(timeout_ms)
```

`timeout_ms` 是本次允许休眠的最长时间；`KJ_PT_NO_TIMEOUT` 表示当前没有定时
等待，应休眠到外部事件唤醒。钩子应当能被外部事件提前唤醒，否则会睡满超时。

实际使用时，把 `kj_pt_config_template.h` 复制为 `kj_pt_config.h`，放到自己的
工程中，并保证该目录在 include 路径中优先于组件自带的 `config/`。

**同一次构建中，组件源文件和所有包含 `kj_pt.h` 的文件必须看到同一份配置。**
否则 `kj_pt_runner_t` 的布局会不一致。

## tickless 与低功耗

- 组件不要求周期性 tick。毫秒时间源只在 `process` 内部、`next_timeout_ms`
  和等待判断中被读取；没有定时等待时不读取。
- `kj_pt_runner_next_timeout_ms()` 取所有定时等待中最近的剩余时间；已经到期
  的等待返回 `0`，没有定时等待返回 `KJ_PT_NO_TIMEOUT`。有协程执行了
  `KJ_PT_YIELD` 时也返回 `0`，因为该协程需要立即再次调度。
- `kj_pt_runner_can_sleep()` 汇总“当前是否允许休眠”：
  - yielded 协程或已经到期的定时等待 → `false`，应先再次 process；
  - 定时等待尚未到期 → `true`，按剩余时间休眠；
  - 只有条件等待、被挂起的协程，或链表为空 → `true`，可按
    `KJ_PT_NO_TIMEOUT` 休眠到外部唤醒。
- 推荐的主循环顺序是“先 process，再判断能否休眠，再计算超时，再 wait”：

  ```c
  for (;;)
  {
      (void)kj_pt_runner_process(&runner, NULL);
      if (kj_pt_runner_can_sleep(&runner))
      {
          kj_pt_runner_wait(&runner,
                            kj_pt_runner_next_timeout_ms(&runner));
      }
  }
  ```

  不能休眠时（有 yielded 协程），主循环会立即进入下一轮 process；不会忙等，
  因为 `KJ_PT_YIELD` 只让出一次。如果需要给同优先级的其它任务让出 CPU，
  可以在这条分支里调用 RTOS 的 `taskYIELD()`。
- 条件等待默认不阻止休眠。条件由中断、其它任务或同一 runner 中的其它协程
  改变时，都必须调用 `kj_pt_runner_wake()`；否则等待者可能在本轮已经被跳过，
  runner 随后一直休眠到下一个定时/外部唤醒，看不到这次变化。如果某个条件
  等待不能被长时间休眠耽误，请改用 `KJ_PT_WAIT_UNTIL_TIMEOUT` 做有界轮询，
  或由外部定时器唤醒。被挂起的协程同样不阻止休眠，`KJ_PT_SUSPEND` 适合
  “等外部事件再恢复”的流程（`KJ_PT_RESUME` 会自动唤醒 runner）。
- `add/remove/resume/wake` 都会触发一次唤醒。唤醒令牌在 `process` 与 `wait`
  之间不会丢失：FreeRTOS 版保留在二值信号量中，裸机版保留在
  `wake_pending` 中，因此不会错过在本周期内新产生的唤醒。
- FreeRTOS 版把毫秒换算为 tick 后阻塞在内部二值信号量上；非零但不足 1 tick
  的等待向上取为 1 tick，其余遵循 `pdMS_TO_TICKS()` 的截断行为。
- 裸机版调用 `KJ_PT_CONFIG_IDLE(timeout_ms)`；默认钩子为空，立即返回。

retention：

- 组件没有全局或文件级静态变量，所有状态都在调用方提供的 `kj_pt_runner_t`
  和 `thread_mem` 中。
- 因此组件本身不需要 retention 配置宏。`kj_pt_runner_t`、`thread_mem` 是否
  放到 retention 区域由调用方决定；如果低功耗唤醒后内容丢失，需要重新
  `kj_pt_runner_init()`，原有协程会全部失效。
- FreeRTOS 版的互斥量和信号量控制块内嵌在 `kj_pt_runner_t` 内，其 retention
  属性跟随 runner。

## 限制

- 纯协作式调度：协程不让出就不会返回，会阻塞同一 runner 上的所有其它协程，
  也会阻塞低功耗等待。耗时操作必须自行拆分到多个 `KJ_PT_SLEEP_MS` 之间。
- 没有优先级、时间片或抢占；每个 process 按链表顺序调用每个协程一次。
  新添加的协程追加到链表尾部。
- 不为协程分配栈。跨越等待点使用的普通局部变量会丢失，必须声明为 `static`
  或放进 `ctx`；只在一个等待点之前使用、不跨越等待点的局部变量可以正常使用。
- 协程函数内不能使用 `switch` 语句（protothread 用 switch 实现局部续体），
  也不能使用 `goto` 跳过等待点；请改用 `if/else`。
- 每个等待/让出/挂起宏（`KJ_PT_WAIT_UNTIL`、`KJ_PT_SLEEP_MS`、
  `KJ_PT_WAIT_UNTIL_TIMEOUT`、`KJ_PT_YIELD`、`KJ_PT_SUSPEND`、
  `KJ_PT_WAIT_THREAD`）必须独占一行；同一行出现两个这类宏会导致续体行号
  冲突。
- 子协程与父协程共用 runner 和调用栈：子协程不让出时会阻塞整个 runner；
  嵌套层级只受调用栈深度限制。子协程函数同样不能使用 `switch` 语句。
- `KJ_PT_YIELD` 和 `KJ_PT_SUSPEND` 是语句，不产生值。需要把结果带出协程时，
  请在宏之前写入 `ctx` 或 `static` 变量。
- `KJ_PT_YIELD` 只让出一次，下一次 process 自动继续；`KJ_PT_SUSPEND` 不会
  自动恢复，必须由其它上下文调用 `KJ_PT_RESUME`/`kj_pt_runner_resume`。
- 对未被挂起的协程调用 resume 返回 `KJ_ERR_INVALID_STATE`，不会修改状态。如果 resume 与
  协程执行 `KJ_PT_SUSPEND` 并发，最终状态取决于两者时序：resume 先完成时
  协程不再挂起，挂起先完成时协程保持挂起，需要再次 resume。
- 挂起中的协程仍然占用内存池条目，也仍然算在运行链表中（`process` 的 `non_empty` 为
  `true`）；需要释放时调用 `remove`，对挂起协程同样有效。
- 协程函数必须通过 `KJ_PT_END` 结束。执行到 `END` 后续体复位，下一次
  process 会从函数开头重新执行，协程**不会**被自动删除；需要停止时调用
  `kj_pt_remove()`/`kj_pt_runner_remove()`。
- `KJ_PT_WAIT_UNTIL` 不会自动感知条件变化，也不会参与定时计算。条件由中断、
  其它任务或同一 runner 中的其它协程改变时，请调用 `kj_pt_runner_wake()`，
  否则 runner 可能睡到下一个定时等待到期（或用 `KJ_PT_NO_TIMEOUT` 睡到外部
  唤醒）。如果等待者在链表中位于修改者之前，本轮会先被跳过，因此这次唤醒
  是必要的。跨上下文修改条件变量时请自行使用 `volatile`/内存屏障。
- 时间以毫秒为单位。等待时长和两次 tick 之差都必须小于 2^31 ms，否则
  `uint32_t` 回绕判断会失效。tick 回调必须单调递增并允许回绕。
- 到期判断发生在 process 调用时；因此实际唤醒时刻受 `wait` 返回时间和主循环
  调度延迟影响，不保证毫秒级精确。
- `remove` 是延迟的：安全点是 process 的开始和结束。如果协程 A 在执行中删除
  协程 B，B 仍可能在同一个周期内被执行一次，然后在周期结束时被摘除。删除
  当前协程则是安全的：本次调用返回后不会再进入该协程，条目也不会在执行期间
  被释放。
- 协程被安全点归还后，其 `kj_pt_t *` 和条目内存都失效，内存池可能马上复用。
  不要跨任务对一个可能已被删除的 `pt` 调用 `kj_pt_remove()`；确认所有权时用
  `kj_pt_runner_remove(runner, pt)`，它在 runner 不匹配时返回 `KJ_ERR_INVALID_PARAM`。
- `add` 使用固定深度的内部队列。一次调度周期内积压的 add 超过
  `KJ_PT_CONFIG_ADD_QUEUE_DEPTH` 时，`add` 返回 `KJ_ERR_BUSY`（内存池条目会被归还）。
- 同时存在的协程数量受 `thread_mem_size / kj_pt_thread_entry_size()` 限制；
  内存池耗尽时 `add` 返回 `KJ_ERR_NO_MEM`，不会阻塞或扩容。
- `kj_pt_runner_process()` 的重入保护针对同一 runner。不要在协程内部对同一个
  runner 再次调用 `process`；该调用返回 `KJ_ERR_BUSY`，不执行任何协程。
- 不支持在 runner 运行期间重新 `kj_pt_runner_init()`；重新初始化前必须先停止
  所有并发访问。
- 没有栈溢出检测、死锁检测或协程统计（运行次数、CPU 占用等）；需要时由上层
  自行维护。
- FreeRTOS 版不支持 ISR 上下文，不提供 `FromISR` 接口；互斥量是非递归的，
  不要在 runner 锁的保护范围内再次进入同一个 runner 的加锁接口。用户协程
  执行时不在锁内，因此协程内调用 `add/remove` 是安全的。
- 裸机版的 `KJ_PT_CONFIG_IDLE` 钩子不能回调 runner 的接口，否则会破坏
  “wait 之后进程”的唤醒语义。

## 资源占用

裸机版（32 位平台）：

- `kj_pt_t`：16 字节（32 位续体、到期时刻、标志、删除标记、挂起标志、
  runner 指针）。字段已按对齐要求重排，32 位续体没有增加结构体大小；64 位
  平台为 24 字节（指针按 8 字节对齐）。
- `kj_pt_runner_t`：136 字节，其中包含：
  - 运行链表头 8 字节；
  - `kj_queue_t` 24 字节；
  - `kj_pool_t` 20 字节；
  - tick 回调、上下文、标志和 `lock_ctx` 等；
  - 内嵌 add 队列存储区 `4 * KJ_PT_CONFIG_ADD_QUEUE_DEPTH` 字节
    （默认 16 时共 64 字节）。
- 协程条目：32 字节/个（链表节点 8 + 函数指针 4 + `kj_pt_t` 16 + 上下文 4）。
  实际大小以 `kj_pt_thread_entry_size()` 的返回值为准。
- 静态 RAM：0 字节；所有内存由调用方提供。
- 代码：裸机实现约 882 字节（Cortex-M4、`-Os`、GCC 10.3，不含 queue/pool）。
- 栈：组件无递归；一次 process 只需少量局部变量。协程与 runner 共用调用方
  任务栈，栈需求约为“最深函数调用链 + 最大的非持久局部变量集合”。

FreeRTOS 版：

- `kj_pt_runner_t` 在裸机版字段的基础上，增加两个 `StaticSemaphore_t`
  控制块、两个信号量句柄，以及 `kj_queue_t` 的静态队列控制块和句柄；
  具体大小取决于 FreeRTOS 版本和配置。
- 互斥量和信号量使用静态分配，不从 heap 申请内存。
- 阻塞、超时和唤醒由 FreeRTOS 信号量提供。

## 测试

```sh
python test_util/kjtest.py run -c kj_pt --report-dir component
```

- 测试报告：`test_report.md`、`test_report.xml`（随组件提交）。
- 共 4 个测试可执行文件、59 个 Unity 用例：
  - `test/test_pt.c`（36 项）：裸机版调度语义。毫秒等待与 tickless 超时、
    条件等待、带超时等待（到期、条件优先、条件已成立、零超时、`NULL` 结果）、
    删除当前/其它协程、协程内添加协程、process 重入拒绝、END 后重启、同一
    函数多实例、add 后立即 remove、add 队列深度、内存池耗尽、非法参数、
    错误 runner 删除、重复删除与删除后 resume 的错误码、多个定时等待取最小值、
    `uint32_t` 时间回绕；主动让出（下一次 process 继续、多次让出、让出时
    不休眠）、显式挂起/恢复（process 跳过、协程内恢复、挂起后删除、错误
    runner 恢复）、`can_sleep` 状态、65535 以上行号的续体（`#line 70000`）；
    协程内调用协程（子协程定时等待镜像到父协程、子协程让出使父协程不休眠、
    子协程条件等待、循环中重复调用、子协程删除自己、嵌套调用的逐层超时镜像）。
  - `test/test_pt_time.c`（4 项）：零延时不让出、deadline 只记录一次、
    tick 上下文传递、条件等待不影响 tickless 超时计算。
  - `test/test_pt_lock.c`（6 项）：裸机锁注入。init 不加锁、process 执行协程
    期间不持锁（协程内 add/remove 不产生嵌套）、两个 runner 使用各自的
    `lock_ctx`、低功耗钩子与 wake 标志、resume 正常加解锁、协程内 resume
    不产生锁嵌套。
  - `test/test_pt_freertos.c`（13 项）：FreeRTOS 版。静态互斥量/二值信号量/
    静态队列创建、非法初始化不创建对象、add/remove 唤醒、等待超时映射
    （0、毫秒、`KJ_PT_NO_TIMEOUT`）、协程内 add 不触发互斥量重入、删除当前
    协程、process 重入拒绝、add 队列满、入队前删除；yield 使超时为 0、
    跨任务挂起/恢复及 wake 信号量、协程内 resume 不触发互斥量重入；协程内
    调用协程不触发互斥量重入且定时等待镜像正确。

FreeRTOS 桩只验证适配层调用、参数映射和锁的使用范围，不验证真实 FreeRTOS
的调度、阻塞和优先级继承行为；这部分需要在目标工程中验证。

## 原理说明

### protothread 局部续体

每个协程的 `lc` 保存上次挂起时的源码行号。`KJ_PT_BEGIN` 展开为一个
`switch (lc)`：

```c
switch (lc)
{
case 0:                       /* 第一次调用从这里开始 */
    ...
    lc = __LINE__;            /* 记录续体 */
    /* fall through */
case 42:                      /* 下次调用直接跳到这里 */
    ...
}
```

等待宏在条件不满足时返回，不保存任何栈帧。恢复时直接从对应的 `case` 继续，
因此函数返回后普通局部变量的值会丢失，必须用 `static` 或 `ctx` 持久化。

`lc` 使用 `uint32_t` 保存行号。Contiki 原版通常使用 16 位续体，但生成代码、
合并源文件或 `#line` 重编号后行号可能超过 65535，16 位会静默截断，导致恢复
到错误的等待点或丢失等待点。改为 32 位后，字段按对齐要求重排，32 位平台上
`kj_pt_t` 仍为 16 字节。

### 延迟添加与删除

- `add` 只在 runner 锁内从内存池取出条目，写入初始化字段，然后把 `kj_pt_t *`
  放入内部固定深度队列；真正插入运行链表发生在下一次 process 开始时。
- `remove` 只设置 `remove_requested` 并唤醒 runner。
- process 在开始和结束的安全点（持锁）分别处理待添加队列和待删除条目，链表
  的修改与协程执行完全分离。因此：
  - 协程执行期间链表稳定，遍历不会被修改；
  - 删除当前协程不会在自己仍在栈上时释放自己的存储区；
  - 协程内部可以自由调用 `add/remove`，不需要递归锁。

### tickless

定时等待只记录绝对到期时刻 `deadline_ms`，每次 process 用 32 位差值判断是否
到期。`next_timeout_ms` 遍历带定时标志的协程取最小剩余时间，因此没有固定
tick 开销；等待期间 runner 通过 FreeRTOS 信号量或裸机低功耗钩子休眠，由
定时到期或外部 `wake` 唤醒。

### 让出与挂起

- `KJ_PT_YIELD` 使用一个 `yielded` 标志作为“已让出/待恢复”的哨兵：首次执行
  设置标志并返回，下一次进入宏时看到标志已设置就清除并继续。标志在 process
  返回后仍然保留，`next_timeout_ms`/`can_sleep` 据此要求立即再次调度。
- `KJ_PT_SUSPEND` 把 `suspended` 置 1 并返回；process 在调用协程前检查该
  标志，为 1 时跳过。resume 只把该字节清零并唤醒 runner，协程再次进入宏时
  看到 0 就直接继续。挂起状态不参与超时计算，因此不会阻止休眠。
- `suspended` 没有放进 `flags`：resume 可能由其它任务执行，若对 `flags` 做
  读-改-写，会与协程更新 `WAITING`/`TIMED` 的操作竞争并丢失状态；独立字节
  的写入是原子的，交叉时序只影响挂起本身。

### 协程内调用协程

`KJ_PT_WAIT_THREAD` 把子协程的等待点当作父协程自己的等待点：

1. 宏内先复位子协程，再执行 `KJ_PT_LC_SET`。续体行号位于复位语句之后，
   因此父协程下次从本行恢复时不会复位子协程，而是从子协程上次的等待点
   继续。
2. 父协程调用子协程函数一次。子协程返回 `KJ_PT_EXITED` 时父协程继续；
   否则父协程把子协程的返回值原样返回给 runner。
3. 返回前，父协程清除自己的等待状态，再把子协程的 `TIMED`/`YIELDED`
   状态和到期时刻镜像到自己的 `flags`/`deadline_ms`。`next_timeout_ms()`
   和 `can_sleep()` 只遍历运行链表，因此必须由父协程代为反映子协程的
   定时需求，否则 runner 会漏掉子协程的睡醒时刻。
4. 嵌套调用时每一层都执行同样的镜像，最内层子协程的定时等待会逐层传递到
   顶层协程。

子协程不在运行链表中，因此 `remove` 的标记不会被安全点处理；调用结束
（子协程执行 `kj_pt_remove(child)`）由镜像函数识别并清除，按正常返回处理。

## 编译器支持

组件要求 C99 或更新标准，不使用 GNU 扩展（包括 `__typeof__`、语句表达式等）。

| 编译器 | 支持情况 |
| --- | --- |
| GCC / Clang | 支持 |
| ARM Compiler 6（armclang） | 支持 |
| ARM Compiler 5（armcc） | 支持，使用 `--c99`；不需要 `--gnu` |

protothread 的 `case` 标签使用 `__LINE__`，要求每个等待宏独占一行；这是
C 标准行为，与编译器无关。FreeRTOS 版还需要对应 FreeRTOS 版本支持静态
互斥量、静态二值信号量和静态队列。

## 版本更新历史

| 版本 | 日期 | 说明 |
| --- | --- | --- |
| 0.1.0 | 2026-11-03 | 初始版本：基于 protothread 的协程调度器，统一 `kj_pt_*` 接口；提供毫秒等待、条件等待、带超时条件等待三种协程宏；支持协程内嵌套 add/remove 和删除自身；支持 tickless；裸机版与 FreeRTOS 静态互斥量版两种实现 |
| 0.2.0 | 2026-11-03 | 新增 `KJ_PT_YIELD`（让出一次，下一轮继续）和 `KJ_PT_SUSPEND`/`KJ_PT_RESUME`（显式挂起/恢复，可跨任务）；新增 `kj_pt_runner_can_sleep()` 查询当前是否允许系统休眠；`next_timeout_ms()` 在存在 yielded 协程时返回 0；挂起不阻止休眠 |
| 0.2.1 | 2026-11-03 | 续体 `lc` 由 16 位改为 32 位，避免行号超过 65535 时静默截断；重排 `kj_pt_t` 字段以保持 32 位平台上 16 字节大小；新增 `#line 70000` 回归测试 |
| 0.3.0 | 2026-11-04 | 调度类接口的返回值统一改用 `kj_common` 的 `kj_ret_t`：init/add/remove/resume/process 返回具体错误码；`kj_pt_runner_add()` 改为通过 `pt_out` 输出句柄；`process()` 通过 `non_empty` 输出链表状态；`can_sleep()`/`next_timeout_ms()` 保持只读查询语义 |
| 0.4.0 | 2026-12-04 | 新增 `KJ_PT_WAIT_THREAD` 和 `kj_pt_wait_thread()`：在一个协程中同步调用另一个协程直到其结束；子协程的定时/让出状态镜像到父协程，支持嵌套调用；子协程删除自己等价于调用结束 |
