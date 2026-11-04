# kj_queue

定长队列组件（C99，纯软件，无动态内存分配）。为上层提供统一的定长队列接口，
通过配置头在“裸机环形缓冲”和“FreeRTOS 静态队列包装”两种实现之间选择。

## 用途

- 在任务、中断或主循环之间传递固定大小的数据块。
- 上层代码只依赖 `kj_queue_*` 接口，不关心底层是裸机实现还是 FreeRTOS 实现。
- 队列存储区和队列控制块都由调用方提供，组件不做任何内存分配。
- 适合作为 RTOS/裸机工程的通用 FIFO 抽象。

## 接口

契约头：`include/kj_queue.h`

```c
#include "kj_queue.h"

#define ITEM_SIZE  4u
#define ITEM_COUNT 8u

static uint8_t queue_mem[ITEM_SIZE * ITEM_COUNT];
static kj_queue_t queue;

void init(void)
{
    kj_ret_t ret = kj_queue_init(&queue, ITEM_SIZE, ITEM_COUNT, queue_mem);

    if (ret != KJ_OK)
    {
        /* 参数非法或初始化失败，ret 为具体错误码 */
    }
}

void send(const void *item)
{
    (void)kj_queue_enqueue(&queue, item, KJ_QUEUE_NO_WAIT);
}

kj_ret_t receive(void *item)
{
    return kj_queue_dequeue(&queue, item, KJ_QUEUE_NO_WAIT);
}
```

| 接口 | 说明 |
| --- | --- |
| `kj_queue_init(queue, item_size, item_count, mem)` | 初始化队列，成功后队列为空；返回 `kj_ret_t` |
| `kj_queue_enqueue(queue, item, timeout_ticks)` | 入队；队列满返回 `KJ_ERR_BUSY`，FreeRTOS 等待超时返回 `KJ_ERR_TIMEOUT` |
| `kj_queue_dequeue(queue, item_out, timeout_ticks)` | 出队；队列空返回 `KJ_ERR_NOT_FOUND`（不修改 `item_out`），FreeRTOS 等待超时返回 `KJ_ERR_TIMEOUT` |
| `KJ_QUEUE_NO_WAIT` | 不等待（值为 `0`） |
| `KJ_QUEUE_WAIT_FOREVER` | 永久等待；FreeRTOS 实现映射为 `portMAX_DELAY`，裸机实现忽略 |

接口统一返回 `kj_common` 的 `kj_ret_t`（`KJ_OK` 为 0）。常用错误码：

| 错误码 | 出现场景 |
| --- | --- |
| `KJ_ERR_NULL` | `queue`、`mem`、`item` 或 `item_out` 为 `NULL` |
| `KJ_ERR_INVALID_LENGTH` | `item_size` 为 0 |
| `KJ_ERR_INVALID_PARAM` | `item_count` 为 0 |
| `KJ_ERR_DATA_SIZE` | `item_size * item_count` 超出 `uint32_t`（仅裸机实现检查） |
| `KJ_ERR_INVALID_STATE` | 队列未初始化（裸机看存储区字段，FreeRTOS 看句柄） |
| `KJ_ERR_BUSY` | 队列已满且不等待 |
| `KJ_ERR_NOT_FOUND` | 队列为空且不等待 |
| `KJ_ERR_TIMEOUT` | FreeRTOS 实现等待超时 |
| `KJ_ERR_NO_MEM` | FreeRTOS 静态队列创建失败 |

`KJ_ERR_BUSY` 和 `KJ_ERR_NOT_FOUND` 是正常结果，不是内部故障；不需要区分原因时
可以用 `!= KJ_OK` 统一判断。

命名统一使用组件名作为前缀：类型 `kj_queue_t`，函数 `kj_queue_*`，宏 `KJ_QUEUE_*`。

## 构建与依赖

组件依赖同仓库的 `kj_common`（`KJ_STATIC_ASSERT` 等编译期宏）。组件的
`CMakeLists.txt` 会先检查 `kj_common` target 是否已经存在，不存在时自动从同级
目录引入，因此外部工程只需要引入 `kj_queue` 本身：

```cmake
add_subdirectory(components/kj_queue)
target_link_libraries(your_target PRIVATE kj_queue)
```

`kj_common` 通过 `target_link_libraries(kj_queue PUBLIC kj_common)` 传递，链接
本组件即可获得 `kj_common` 的头文件路径。

## 两种实现

通过 `KJ_QUEUE_CONFIG_USE_FREERTOS` 选择：

| 值 | 实现 | 说明 |
| --- | --- | --- |
| `0`（默认） | 裸机环形缓冲 | 无阻塞、无内部锁；可通过配置宏注入临界区 |
| `1` | FreeRTOS 静态队列包装 | 使用 `xQueueCreateStatic()`，线程安全，任务上下文使用 |

两种实现的函数签名和行为一致。`timeout_ticks` 在裸机实现中被忽略，
上层如果需要同时支持两种实现，应把“等待”语义视为可选的实现能力。

## 线程安全

- **裸机实现默认非线程安全**。`kj_queue_enqueue()`/`kj_queue_dequeue()` 内部
  用 `KJ_QUEUE_CONFIG_LOCK/UNLOCK` 宏包裹临界区；默认宏为空。
- 把这两个宏定义为关中断、互斥锁或调度器临界区后，入队/出队即可安全地并发调用：

  ```c
  #define KJ_QUEUE_CONFIG_LOCK(q)   platform_enter_critical()
  #define KJ_QUEUE_CONFIG_UNLOCK(q) platform_exit_critical()
  ```

  宏参数 `q` 是当前 `kj_queue_t *`，可用于实现每队列独立的锁。
- 加锁范围覆盖整个入队/出队过程，包括 `memcpy`。如果锁用关中断实现，
  元素较大时需评估中断延迟；对延迟敏感的场景可改用互斥锁或减小元素尺寸。
- `kj_queue_init()` 不参与加锁，必须在任何并发访问开始之前完成。
- **FreeRTOS 实现线程安全**，可在多个任务间并发调用。组件只封装任务上下文
  API，不提供 `FromISR` 接口，**中断中不能调用**。
- 两种实现都要求：同一个 `kj_queue_t` 的初始化和其它操作不能并发。

## 配置

契约头与配置头分离：

```text
include/kj_queue.h                 契约：类型、接口、宏
config/kj_queue_config.h           组件自带默认配置，参与构建与测试
config/kj_queue_config_template.h  模板：复制成你自己的 kj_queue_config.h
```

| 宏 | 默认值 | 说明 |
| --- | --- | --- |
| `KJ_QUEUE_CONFIG_USE_FREERTOS` | `0` | `0` = 裸机环形缓冲；`1` = FreeRTOS 静态队列 |
| `KJ_QUEUE_CONFIG_LOCK(queue)` | 空实现 | 裸机实现的入队/出队加锁钩子 |
| `KJ_QUEUE_CONFIG_UNLOCK(queue)` | 空实现 | 裸机实现的解锁钩子 |
| `KJ_QUEUE_CONFIG_FREERTOS_HEADER` | `"freertos/FreeRTOS.h"` | FreeRTOS 主头文件路径，仅 FreeRTOS 实现使用 |
| `KJ_QUEUE_CONFIG_FREERTOS_QUEUE_HEADER` | `"freertos/queue.h"` | FreeRTOS 队列头文件路径 |

实际使用时，把 `kj_queue_config_template.h` 复制为 `kj_queue_config.h`，
放到自己的工程中，并保证该目录在 include 路径中优先于组件自带的 `config/`。

**同一次构建中，组件源文件和所有包含 `kj_queue.h` 的文件必须看到同一份配置。**
否则 `kj_queue_t` 的布局会不一致。

FreeRTOS 实现要求：

- `configSUPPORT_STATIC_ALLOCATION == 1`，否则编译时直接报错。
- `mem` 指向的存储区必须满足 FreeRTOS 对静态队列存储区的对齐要求。
- 超时单位是 FreeRTOS tick；若 `TickType_t` 为 16 位，调用方需自行保证
  `timeout_ticks` 不超出范围。

## 低功耗与 retention

- 组件没有全局或文件级静态变量，所有状态都在调用方提供的 `kj_queue_t` 中。
- 缓冲区 `mem` 也由调用方提供。
- 因此组件本身不需要 retention 配置宏。`kj_queue_t` 和 `mem` 是否放到
  retention 区域由调用方决定；如果两者在唤醒后丢失内容，需要重新
  `kj_queue_init()`（队列中未取走的数据会丢失）。
- FreeRTOS 实现的 `StaticQueue_t` 控制块嵌入在 `kj_queue_t` 内，
  其 retention 属性跟随 `kj_queue_t`。

## 限制

- 只支持定长元素；元素按字节 `memcpy`，内部指针不会被深拷贝。
- 不管理内存：没有 deinit，也不分配/释放存储区；调用方必须保证
  `kj_queue_t` 和 `mem` 在队列使用期间有效。
- `mem` 至少需要 `item_size * item_count` 字节；组件不检查实际缓冲区大小。
- 裸机实现会检查 `item_size * item_count` 是否可用 `uint32_t` 表示；
  FreeRTOS 实现依赖 FreeRTOS 自身的类型和参数检查。
- 裸机实现不阻塞，`timeout_ticks` 被忽略；不支持“等待直到有空间/有数据”。
- FreeRTOS 实现不支持 ISR 上下文，不提供 `FromISR` 接口。
- FreeRTOS 实现把 `item_size`/`item_count` 转换为 `UBaseType_t`；若
  `UBaseType_t` 小于 32 位，调用方需保证参数不超出其范围。
- 不支持运行时修改容量、清空队列、查询当前元素个数；需要这些能力时由上层
  自行封装或在组件外维护状态。
- 重复初始化正在使用的队列、初始化和读写并发，都属于未定义行为。
- 不支持元素优先级、覆盖旧元素、批量入队/出队。

## 资源占用

裸机实现（32 位平台）：

- `kj_queue_t`：24 字节（1 个指针 + 5 个 `uint32_t`）。
- 元素存储区：`item_size * item_count` 字节，由调用方提供。
- 静态 RAM：0 字节。
- 栈：无递归、无局部数组，单个操作只需少量指针和计数器。
- 代码：主要是入队/出队的边界判断和 `memcpy` 调用，体积很小。
- 加锁宏默认展开为空，不产生额外代码。

FreeRTOS 实现：

- `kj_queue_t`：`sizeof(StaticQueue_t) + sizeof(QueueHandle_t)`，具体大小取决于
  FreeRTOS 版本和配置，通常为几十字节。
- 元素存储区：`item_size * item_count` 字节，由调用方提供。
- 静态分配模式下不会从 heap 申请内存。
- 队列内部行为、锁和阻塞语义由 FreeRTOS 提供。

## 测试

```sh
python test_util/kjtest.py run -c kj_queue --report-dir component
```

- 测试报告：`test_report.md`、`test_report.xml`（随组件提交）。
- 共 3 个测试可执行文件、20 个 Unity 用例：
  - `test/test_queue.c`（8 项）：裸机实现。初始化参数校验（空指针、零值、
    溢出）、FIFO 顺序、满/空错误码、出队为空时不修改输出、环绕、单元素队列、
    多队列独立、缓冲区边界。
  - `test/test_queue_freertos.c`（6 项）：FreeRTOS 适配层。初始化参数透传、
    非法参数不调用创建、FIFO、超时参数透传、未初始化队列的容错、
    满/空时的 `KJ_ERR_BUSY`/`KJ_ERR_NOT_FOUND` 与等待超时的 `KJ_ERR_TIMEOUT`。
    使用 `test/fake/` 下的最小 FreeRTOS 静态队列桩，不依赖真实 RTOS。
  - `test/test_queue_lock.c`（6 项）：锁注入。验证成功/失败路径都恰好
    加锁、解锁一次，参数非法时不加锁。

FreeRTOS 桩只验证适配层调用和参数映射，不验证真实 FreeRTOS 的调度、
阻塞和中断行为；这部分需要在目标工程中验证。

## 原理说明

裸机实现使用环形缓冲：

```text
mem: [item 0][item 1][...][item N-1]
head -> 下一个出队位置
tail -> 下一个入队位置
count -> 当前元素个数
```

入队把数据 `memcpy` 到 `tail`，出队从 `head` 复制；`head`/`tail` 到达容量后
回绕到 0。用 `count` 区分“空”和“满”，因此不需要牺牲一个槽位。
`KJ_QUEUE_CONFIG_LOCK/UNLOCK` 包裹整个判断、复制和索引更新过程。

FreeRTOS 实现把存储区和控制块交给 `xQueueCreateStatic()`，之后把
`kj_queue_enqueue/dequeue` 直接映射到 `xQueueSend/xQueueReceive`。

## 编译器支持

组件要求 C99 或更新标准，不使用 GNU 扩展。

| 编译器 | 支持情况 |
| --- | --- |
| GCC / Clang | 支持 |
| ARM Compiler 6（armclang） | 支持 |
| ARM Compiler 5（armcc） | 支持，使用 `--c99`；不需要 `--gnu` |

FreeRTOS 实现还需要对应 FreeRTOS 版本支持静态队列分配。

## 版本更新历史

| 版本 | 日期 | 说明 |
| --- | --- | --- |
| 0.1.0 | 2026-11-03 | 初始版本：统一 `kj_queue_*` 接口，裸机环形缓冲与 FreeRTOS 静态队列两种实现，支持锁注入，无 deinit 和动态内存分配 |
| 0.2.0 | 2026-11-04 | 接口返回值统一改用 `kj_common` 的 `kj_ret_t`：初始化按原因返回 `KJ_ERR_NULL`/`KJ_ERR_INVALID_LENGTH`/`KJ_ERR_INVALID_PARAM`/`KJ_ERR_DATA_SIZE`/`KJ_ERR_NO_MEM`；队列满返回 `KJ_ERR_BUSY`、队列空返回 `KJ_ERR_NOT_FOUND`、FreeRTOS 等待超时返回 `KJ_ERR_TIMEOUT`；补充未初始化检查 |
