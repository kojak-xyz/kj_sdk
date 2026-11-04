# kj_pool

定长内存池组件（C99，纯软件，无动态内存分配）。把一块连续存储区切分成固定
大小的条目，通过配置头在“裸机版”和“FreeRTOS 版”两种实现之间选择。

## 用途

- 为固定大小的对象（消息块、缓冲区描述符、节点等）提供 O(1) 的分配/归还。
- 上层代码只依赖 `kj_pool_*` 接口，不关心底层是裸机实现还是 FreeRTOS 实现。
- 池控制块 `kj_pool_t` 和存储区都由调用方提供，组件不做任何内存分配。
- 适合替代频繁的 `malloc/free`，避免堆碎片和不确定的执行时间。

## 接口

契约头：`include/kj_pool.h`

```c
#include "kj_pool.h"

#define ENTRY_SIZE  32u
#define ENTRY_COUNT 8u

static uint8_t pool_mem[ENTRY_SIZE * ENTRY_COUNT];
static kj_pool_t pool;

void init(void)
{
    kj_ret_t ret = kj_pool_init(&pool, pool_mem, ENTRY_SIZE, ENTRY_COUNT);

    if (ret != KJ_OK)
    {
        /* 参数非法或初始化失败，ret 为具体错误码 */
    }
}

void use(void)
{
    void *block = NULL;

    if (kj_pool_get(&pool, &block) == KJ_OK)
    {
        /* 使用 block 指向的 ENTRY_SIZE 字节 */
        (void)kj_pool_put(&pool, block);
    }
}
```

| 接口 | 说明 |
| --- | --- |
| `kj_pool_init(pool, mem, entry_size, entry_count)` | 初始化池，成功后所有条目空闲；返回 `kj_ret_t` |
| `kj_pool_get(pool, entry_out)` | 获取一个空闲条目；成功时通过 `entry_out` 返回地址，池空返回 `KJ_ERR_NO_MEM` |
| `kj_pool_put(pool, entry)` | 归还条目；不属于该池返回 `KJ_ERR_INVALID_PARAM`，重复归还返回 `KJ_ERR_ALREADY_EXISTS` |

接口统一返回 `kj_common` 的 `kj_ret_t`（`KJ_OK` 为 0）。常用错误码：

| 错误码 | 出现场景 |
| --- | --- |
| `KJ_ERR_NULL` | `pool`、`mem`、`entry` 或 `entry_out` 为 `NULL` |
| `KJ_ERR_INVALID_LENGTH` | `entry_size` 为 0、小于 `sizeof(void *)`，或不是 `sizeof(void *)` 的整数倍 |
| `KJ_ERR_INVALID_PARAM` | `entry_count` 为 0；`put` 的条目不属于该池或未按 `entry_size` 对齐 |
| `KJ_ERR_INVALID_ADDR` | `mem` 未按 `sizeof(void *)` 对齐 |
| `KJ_ERR_DATA_SIZE` | `entry_size * entry_count` 超出 `uint32_t` |
| `KJ_ERR_INVALID_STATE` | 池未初始化，或 FreeRTOS 互斥量不可用 |
| `KJ_ERR_NO_MEM` | 池中没有空闲条目；或 FreeRTOS 互斥量创建失败 |
| `KJ_ERR_ALREADY_EXISTS` | 重复归还同一空闲条目 |

`get` 返回 `KJ_ERR_NO_MEM` 是正常的“池已空”结果；无论成功失败，`*entry_out`
在失败时总是 `NULL`。

命名统一使用组件名作为前缀：类型 `kj_pool_t`，函数 `kj_pool_*`。

## 构建与依赖

组件依赖同仓库的 `kj_common`（`KJ_STATIC_ASSERT` 等编译期宏）。组件的
`CMakeLists.txt` 会先检查 `kj_common` target 是否已经存在，不存在时自动从同级
目录引入，因此外部工程只需要引入 `kj_pool` 本身：

```cmake
add_subdirectory(components/kj_pool)
target_link_libraries(your_target PRIVATE kj_pool)
```

`kj_common` 通过 `target_link_libraries(kj_pool PUBLIC kj_common)` 传递，链接
本组件即可获得 `kj_common` 的头文件路径。

## 两种实现

通过 `KJ_POOL_CONFIG_USE_FREERTOS` 选择：

| 值 | 实现 | 说明 |
| --- | --- | --- |
| `0`（默认） | 裸机版 | 无内部锁；可通过配置宏为每个池实例注入临界区 |
| `1` | FreeRTOS 版 | 内部使用静态互斥量，线程安全，任务上下文使用 |

两种实现的函数签名和行为一致。组件没有 `deinit`：池不持有动态资源，
需要重置时重新调用 `kj_pool_init()`。

## 线程安全

- **裸机版默认非线程安全**。`kj_pool_get()`/`kj_pool_put()` 内部用
  `KJ_POOL_CONFIG_LOCK/UNLOCK` 宏包裹整个临界区；默认宏为空。
- 宏参数是当前 `kj_pool_t *`，配合 `kj_pool_t.lock_ctx` 可以为每个池实例
  绑定独立的锁。`lock_ctx` 只在裸机版的 `kj_pool_t` 中存在，是调用方私有
  字段，组件不读不写；`kj_pool_init()` 也不会修改它。

  ```c
  /* 按实例注入（FreeRTOS 互斥量示例） */
  #define KJ_POOL_CONFIG_LOCK(pool) \
      (void)xSemaphoreTake((SemaphoreHandle_t)(pool)->lock_ctx, portMAX_DELAY)
  #define KJ_POOL_CONFIG_UNLOCK(pool) \
      (void)xSemaphoreGive((SemaphoreHandle_t)(pool)->lock_ctx)

  pool.lock_ctx = my_mutex;   /* 在并发访问开始之前设置 */
  ```

  也可以直接使用全局临界区，此时不需要 `lock_ctx`：

  ```c
  #define KJ_POOL_CONFIG_LOCK(pool)   platform_enter_critical()
  #define KJ_POOL_CONFIG_UNLOCK(pool) platform_exit_critical()
  ```

- 加锁范围覆盖空闲链表操作。裸机版的 `get/put` 本身很快；若锁用关中断实现，
  不会造成长时间中断延迟。
- `kj_pool_init()` 不参与加锁，必须在任何并发访问开始之前完成。
- **FreeRTOS 版线程安全**：`get/put` 由池实例内部的静态互斥量保护，可在多个
  任务间并发调用。互斥量等待时间为 `portMAX_DELAY`，接口本身不提供超时参数。
  组件只封装任务上下文 API，不提供 `FromISR` 接口，**中断中不能调用**。
- 两种实现都要求：同一个 `kj_pool_t` 的初始化和其它操作不能并发；初始化完成后
  不要复制 `kj_pool_t`（FreeRTOS 版的句柄指向结构体内部的静态互斥量）。

## 配置

契约头与配置头分离：

```text
include/kj_pool.h                 契约：类型、接口
config/kj_pool_config.h           组件自带默认配置，参与构建与测试
config/kj_pool_config_template.h  模板：复制成你自己的 kj_pool_config.h
```

| 宏 | 默认值 | 说明 |
| --- | --- | --- |
| `KJ_POOL_CONFIG_USE_FREERTOS` | `0` | `0` = 裸机版；`1` = FreeRTOS 版 |
| `KJ_POOL_CONFIG_LOCK(pool)` | 空实现 | 裸机版的加锁钩子 |
| `KJ_POOL_CONFIG_UNLOCK(pool)` | 空实现 | 裸机版的解锁钩子 |
| `KJ_POOL_CONFIG_CHECK_OWNERSHIP` | `1` | `1` = 归还时检查条目属于该池且对齐；`0` = 关闭 |
| `KJ_POOL_CONFIG_CHECK_DOUBLE_PUT` | `1` | `1` = 归还时检查重复归还（O(`entry_count`)）；`0` = 关闭，put 为 O(1) |
| `KJ_POOL_CONFIG_ASSERT(cond)` | 空实现 | 断言钩子；`cond` 为假表示检测到调用方错误 |
| `KJ_POOL_CONFIG_FREERTOS_HEADER` | `"freertos/FreeRTOS.h"` | FreeRTOS 主头文件路径 |
| `KJ_POOL_CONFIG_FREERTOS_SEMAPHORE_HEADER` | `"freertos/semphr.h"` | FreeRTOS 信号量头文件路径 |

`KJ_POOL_CONFIG_ASSERT` 可注入工程自己的断言，例如：

```c
#define KJ_POOL_CONFIG_ASSERT(cond) assert(cond)
```

断言在 `kj_pool_put()` 的临界区内触发，注入的实现不要再次访问同一个池，
也不要依赖可能被该临界区保护的资源（例如用关中断实现锁时，在断言里做
耗时日志输出并不合适）。

两项归还检查默认开启。关闭 `KJ_POOL_CONFIG_CHECK_OWNERSHIP` 后，组件不再
验证条目地址；关闭 `KJ_POOL_CONFIG_CHECK_DOUBLE_PUT` 后，不再遍历空闲链表，
`put` 恢复为 O(1)。关闭检查后，对应的调用方错误不再被检测，必须由调用方
自行保证调用合法。

实际使用时，把 `kj_pool_config_template.h` 复制为 `kj_pool_config.h`，
放到自己的工程中，并保证该目录在 include 路径中优先于组件自带的 `config/`。

**同一次构建中，组件源文件和所有包含 `kj_pool.h` 的文件必须看到同一份配置。**
否则 `kj_pool_t` 的布局会不一致。

FreeRTOS 版要求：

- `configSUPPORT_STATIC_ALLOCATION == 1`，否则编译时直接报错。
- `configUSE_MUTEXES == 1`，否则编译时直接报错。
- 互斥量控制块 `StaticSemaphore_t` 内嵌在 `kj_pool_t` 中，不占用堆。

## 低功耗与 retention

- 组件没有全局或文件级静态变量，所有状态都在调用方提供的 `kj_pool_t` 中。
- 存储区 `mem` 也由调用方提供。
- 因此组件本身不需要 retention 配置宏。`kj_pool_t` 和 `mem` 是否放到
  retention 区域由调用方决定；如果两者在唤醒后丢失内容，需要重新
  `kj_pool_init()`（池内已借出的条目会全部失效）。
- FreeRTOS 版的 `StaticSemaphore_t` 控制块嵌入在 `kj_pool_t` 内，
  其 retention 属性跟随 `kj_pool_t`。

## 限制

- 只支持定长条目，不支持可变大小分配。
- 不管理内存：没有 `deinit`，也不分配/释放存储区；调用方必须保证
  `kj_pool_t` 和 `mem` 在池使用期间有效。
- `mem` 至少需要 `entry_size * entry_count` 字节；组件不检查实际缓冲区大小。
- `mem` 起始地址必须按 `sizeof(void *)` 对齐，且 `entry_size` 必须是
  `sizeof(void *)` 的整数倍。空闲链表节点直接存放在条目内部，这两个条件
  保证链表指针正确对齐；不满足时 `kj_pool_init()` 分别返回
  `KJ_ERR_INVALID_ADDR` 和 `KJ_ERR_INVALID_LENGTH`。
- `entry_size` 至少为 `sizeof(void *)`；`entry_size * entry_count` 必须能
  用 `uint32_t` 表示，否则初始化返回 `KJ_ERR_DATA_SIZE`。
- 归还条目时，条目的前 `sizeof(void *)` 字节会被写成空闲链表指针，原内容
  不再保留。
- 只能归还“由同一个池的 `kj_pool_get()` 返回、且当前未被再次归还”的条目。
  在默认配置下，归还不属于该池的条目（地址越界或未按 `entry_size` 对齐）和
  重复归还会被检测到：触发 `KJ_POOL_CONFIG_ASSERT(cond)`（`cond` 为假），
  断言返回后函数分别返回 `KJ_ERR_INVALID_PARAM`、`KJ_ERR_ALREADY_EXISTS`，
  空闲链表保持不变。这两项检查可分别通过
  `KJ_POOL_CONFIG_CHECK_OWNERSHIP` 和 `KJ_POOL_CONFIG_CHECK_DOUBLE_PUT` 关闭。
- 开启 `KJ_POOL_CONFIG_CHECK_DOUBLE_PUT` 时，归还检查需要遍历空闲链表，
  单次 `kj_pool_put()` 的最坏复杂度为 O(`entry_count`)；池较大且归还频繁时
  可关闭该检查，把 `put` 恢复为 O(1)。
- 关闭 `KJ_POOL_CONFIG_CHECK_OWNERSHIP` 后，组件不再检查条目归属和地址对齐；
  此时调用方只能传入合法的池内条目。未初始化池的 `get`/`put` 始终返回
  `KJ_ERR_INVALID_STATE`，与两项检查开关无关。
- 把仍在使用的条目归还属于调用方错误：地址合法且不在空闲链表中，组件无法
  区分“已借出但他人仍在使用”和“可以归还”，会接受并破坏池的一致性。
- `pool`、`entry` 或 `entry_out` 为 `NULL` 时直接返回 `KJ_ERR_NULL`，
  不触发断言。
- `kj_pool_get()` 返回的条目内容是未初始化的，组件不清零。
- 不提供剩余条目数、最大使用量等统计；需要时由上层自行维护。
- FreeRTOS 版不支持 ISR 上下文，不提供 `FromISR` 接口；互斥量是非递归的，
  不要在同一个池的加锁区间内再次调用该池的接口。
- 不支持运行时改变条目大小或容量。

## 资源占用

裸机版（32 位平台）：

- `kj_pool_t`：20 字节（`mem`、`entry_size`、`entry_count`、`free_list`、
  `lock_ctx` 各 4 字节）。
- 条目存储区：`entry_size * entry_count` 字节，由调用方提供。
- 静态 RAM：0 字节。
- 栈：无递归、无局部数组，单个操作只需少量指针和计数器。
- 代码：主要是空闲链表出栈/入栈和参数校验，体积很小。
- 关闭归还检查后，对应的校验代码不参与编译。
- 加锁宏默认展开为空，不产生额外代码。

FreeRTOS 版：

- `kj_pool_t`：公共字段 + `sizeof(StaticSemaphore_t) + sizeof(SemaphoreHandle_t)`，
  具体大小取决于 FreeRTOS 版本和配置。
- 条目存储区：`entry_size * entry_count` 字节，由调用方提供。
- 静态分配模式下不会从 heap 申请内存。
- 锁和阻塞语义由 FreeRTOS 互斥量提供。

## 测试

```sh
python test_util/kjtest.py run -c kj_pool --report-dir component
```

- 测试报告：`test_report.md`、`test_report.xml`（随组件提交）。
- 共 8 个测试可执行文件、42 个 Unity 用例：
  - `test/test_pool.c`（10 项）：裸机版。初始化参数校验（空指针、零值、
    条目过小、对齐、乘积溢出）并断言具体错误码、每个条目只返回一次且地址
    对齐、池空返回 `KJ_ERR_NO_MEM`、归还后可重新获取、重复归还返回
    `KJ_ERR_ALREADY_EXISTS` 且链表不被破坏、非法地址返回
    `KJ_ERR_INVALID_PARAM`、完整获取/归还循环、多池独立、空池和未初始化池
    的容错。
  - `test/test_pool_freertos.c`（6 项）：FreeRTOS 版。静态互斥量创建、
    非法参数不创建、get/put 加解锁次数与 `portMAX_DELAY` 等待时间、
    非法归还后仍解锁、重复归还被拒绝且仍解锁、未初始化池不触碰互斥量。
    使用 `test/fake/` 下的最小 FreeRTOS 互斥量桩，不依赖真实 RTOS。
  - `test/test_pool_lock.c`（8 项）：锁注入。验证 init 不加锁、成功/失败路径
    都恰好加锁解锁一次、重复归还仍加锁一次、空参数不加锁、两个池实例分别
    使用自己的 `lock_ctx`。
  - `test/test_pool_assert.c`（6 项）：断言注入。验证合法归还不会触发断言；
    越界、未对齐、跨池归还、重复归还都会触发断言（条件为假）并返回对应
    错误码；重复归还后链表仍可完整取空；空参数不触发断言。
  - `test/test_pool_config.c`：归还检查开关，同一份源码编译为 4 个可执行文件，
    每个 3 项：默认配置（两项检查都开）、仅关闭归属检查、仅关闭重复检查、
    两项都关闭。验证关闭后对应的错误不再被拒绝，合法归还始终成功。

FreeRTOS 桩只验证适配层调用和参数映射，不验证真实 FreeRTOS 的调度、
阻塞和优先级继承行为；这部分需要在目标工程中验证。

## 原理说明

空闲链表节点直接复用在空闲条目的存储空间里：

```text
mem: [entry 0][entry 1][...][entry N-1]
free_list -> 第一个空闲条目 -> 下一个空闲条目 -> ... -> NULL
```

初始化时按顺序把全部条目串成链表；`kj_pool_get()` 从链表头摘下一个节点，
`kj_pool_put()` 检查条目归属，并在启用重复归还检查时遍历链表确认该条目不在
空闲链表中，然后把条目压回链表头。`get` 是 O(1)，`put` 最坏为
O(`entry_count`)（关闭重复检查后为 O(1)）。不需要位图或额外内存，代价是
归还时会覆盖条目前 `sizeof(void *)` 字节。

FreeRTOS 版在相同的链表操作外增加一个池实例内部的静态互斥量，进入临界区前
获取、离开后释放；裸机版则展开为可配置的 `KJ_POOL_CONFIG_LOCK/UNLOCK`。

## 编译器支持

组件要求 C99 或更新标准，不使用 GNU 扩展。

| 编译器 | 支持情况 |
| --- | --- |
| GCC / Clang | 支持 |
| ARM Compiler 6（armclang） | 支持 |
| ARM Compiler 5（armcc） | 支持，使用 `--c99`；不需要 `--gnu` |

FreeRTOS 版还需要对应 FreeRTOS 版本支持静态互斥量。

## 版本更新历史

| 版本 | 日期 | 说明 |
| --- | --- | --- |
| 0.1.0 | 2026-11-03 | 初始版本：统一 `kj_pool_*` 接口，裸机版与 FreeRTOS 静态互斥量版两种实现，支持按实例注入锁，无 deinit 和动态内存分配 |
| 0.1.1 | 2026-11-03 | `kj_pool_put()` 增加跨池归还和重复归还检查，检测到后触发可注入的 `KJ_POOL_CONFIG_ASSERT`；两项检查可分别通过 `KJ_POOL_CONFIG_CHECK_OWNERSHIP`、`KJ_POOL_CONFIG_CHECK_DOUBLE_PUT` 关闭 |
| 0.2.0 | 2026-11-04 | 接口返回值统一改用 `kj_common` 的 `kj_ret_t`：init 按原因返回对齐/长度/参数/溢出/内存错误；`kj_pool_get()` 改为通过 `entry_out` 输出条目，池空返回 `KJ_ERR_NO_MEM`；`kj_pool_put()` 对跨池归还有 `KJ_ERR_INVALID_PARAM`、重复归还有 `KJ_ERR_ALREADY_EXISTS`；未初始化池返回 `KJ_ERR_INVALID_STATE` |
