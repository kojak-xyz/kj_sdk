# kj_dlink

侵入式双向循环链表组件，纯头文件实现，无动态内存分配，可在 host 测试与目标板上使用。

## 用途

- 在结构体中嵌入 `kj_dlink_t` 节点，把同一类型的对象组织成双向链表。
- 提供 O(1) 的头部/尾部插入、节点摘除、节点移动和链表拼接。
- 提供按节点遍历、按外层结构体类型遍历、遍历中安全删除的迭代宏。
- 适合任务队列、就绪链表、定时器链表、内存块管理等嵌入式常见场景。

## 接口

契约头：`include/kj_dlink.h`

```c
#include "kj_dlink.h"

typedef struct
{
    int id;
    kj_dlink_t node;   /* 嵌入的链表节点 */
} my_item_t;

kj_dlink_t head;
kj_dlink_init(&head);

my_item_t item = { .id = 1 };
kj_dlink_add_tail(&item.node, &head);

my_item_t *pos;
kj_dlink_for_each_entry(pos, &head, node)
{
    /* 使用 pos->id */
}

my_item_t *first = kj_dlink_entry(head.next, my_item_t, node);
```

### 节点与初始化

| 接口 | 说明 |
| --- | --- |
| `kj_dlink_t` | 链表节点/链表头类型，包含 `next`、`prev` 两个指针 |
| `kj_dlink_init(head)` | 运行时把 head 初始化为空链表 |
| `KJ_DLINK_HEAD(name)` | 静态定义并初始化一个空链表头（用于文件/全局作用域） |
| `KJ_DLINK_HEAD_INIT(name)` | 仅生成初始化表达式，用于结构体成员初始化 |
| `kj_dlink_empty(head)` | 判断链表是否为空，返回 `1`/`0` |

### 插入与删除

| 接口 | 说明 | 复杂度 |
| --- | --- | --- |
| `kj_dlink_add(node, head)` | 插入到 head 之后（头部），适合栈 | O(1) |
| `kj_dlink_add_tail(node, head)` | 插入到 head 之前（尾部），适合队列 | O(1) |
| `kj_dlink_del(entry)` | 从链表摘除节点 | O(1) |
| `kj_dlink_del_init(entry)` | 摘除节点并把节点自身变成空链表头 | O(1) |
| `kj_dlink_move(list, head)` | 把节点移动到目标链表头部 | O(1) |
| `kj_dlink_move_tail(list, head)` | 把节点移动到目标链表尾部 | O(1) |
| `kj_dlink_splice(list, head)` | 把源链表全部节点拼接到目标头部 | O(1) |
| `kj_dlink_splice_init(list, head)` | 同上，并把源链表清空 | O(1) |

### 遍历

| 接口 | 说明 |
| --- | --- |
| `kj_dlink_for_each(pos, head)` | 按节点正向遍历 |
| `kj_dlink_for_each_prev(pos, head)` | 按节点反向遍历 |
| `kj_dlink_for_each_safe(pos, n, head)` | 按节点正向遍历，允许删除当前节点 |
| `kj_dlink_for_each_entry(pos, head, member)` | 按外层结构体类型正向遍历（依赖 `__typeof__`） |
| `kj_dlink_for_each_entry_safe(pos, n, head, member)` | 按类型正向遍历，允许删除当前节点（依赖 `__typeof__`） |
| `kj_dlink_for_each_entry_continue(pos, head, member)` | 从 `pos` 的下一个元素继续遍历（依赖 `__typeof__`） |
| `kj_dlink_for_each_entry_type(type, pos, head, member)` | 显式指定外层类型，不依赖 `__typeof__` |
| `kj_dlink_for_each_entry_safe_type(type, pos, n, head, member)` | 显式类型的遍历中删除 |
| `kj_dlink_for_each_entry_continue_type(type, pos, head, member)` | 显式类型的继续遍历 |

纯节点操作和 `*_type` 宏只依赖 C99；不带 `_type` 的便捷遍历宏还需要 `__typeof__`。

## 构建与依赖

组件依赖同仓库的 `kj_common`（`KJ_STATIC_ASSERT` 等编译期宏）。组件的
`CMakeLists.txt` 会先检查 `kj_common` target 是否已经存在，不存在时自动从同级
目录引入，因此外部工程只需要引入 `kj_dlink` 本身：

```cmake
add_subdirectory(components/kj_dlink)
target_link_libraries(your_target PRIVATE kj_dlink)
```

`kj_common` 通过 `target_link_libraries(kj_dlink INTERFACE kj_common)` 传递，
链接本组件即可获得 `kj_common` 的头文件路径。

## 线程安全

- **非线程安全**。所有函数和宏都不加锁、不做原子操作，链表没有内部同步机制。
- 同一个链表上的并发修改，或“一个线程遍历、另一个线程修改”，必须由调用方用锁、
  临界区或关中断保护。
- 遍历期间不允许任何写操作（`for_each_safe` 只允许删除当前节点）。
- 不同链表（且没有节点被多个链表共享）上的操作互不影响。

## 配置

契约头与配置头分离：

```text
include/kj_dlink.h                 契约：类型、接口、宏
config/kj_dlink_config.h           组件自带默认配置，参与构建与测试
config/kj_dlink_config_template.h  模板：复制成你自己的 kj_dlink_config.h
```

| 宏 | 默认值 | 说明 |
| --- | --- | --- |
| `KJ_DLINK_CONFIG_ASSERT(cond)` | 空实现 | 内部参数断言钩子，可定义为工程自己的断言 |
| `KJ_DLINK_CONFIG_POISON_NODES` | `1` | `1` = 删除节点后把其 `next`/`prev` 置 `NULL`；`0` = 不清理，省两次写 |

实际使用时，把 `kj_dlink_config_template.h` 复制为 `kj_dlink_config.h` 放到自己的工程中，
并保证该目录在 include 路径中优先于组件自带的 `config/`。组件测试使用组件自带的默认配置。

## 低功耗与 retention

本组件没有任何全局或文件级静态变量，所有函数均为 `static inline`，因此：

- 不需要配置组件内部的 retention 属性，也不存在“唤醒后组件状态丢失”的问题。
- 链表节点由调用方分配和持有。节点放在普通 RAM 还是 retention RAM，由调用方按业务决定；
  若节点需要跨低功耗保持，请把节点所在结构体放到 retention 区域。
- 唤醒后是否重新初始化链表头，取决于链表头本身所在的内存区域。

## 编译器支持

组件要求 C99 或更新标准。

| 编译器 | 节点接口 | 便捷遍历宏（`*_entry`） |
| --- | --- | --- |
| GCC / Clang | 支持（C99） | 支持 |
| ARM Compiler 6（armclang） | 支持（默认 `gnu11`） | 支持（`__typeof__` 在所有模式可用） |
| ARM Compiler 5（armcc） | 支持（需 `--c99`） | 需要 `--gnu`；否则使用 `*_type` 宏 |
| 其它 C99 编译器 | 支持 | 取决于是否支持 `__typeof__`；不支持时使用 `*_type` 宏 |

ARM Compiler 5 注意事项：

- 必须使用 `--c99`：组件使用 C99 的 `static inline`。
- 使用 `kj_dlink_for_each_entry()` 等便捷宏时，还需要开启 GNU 扩展（命令行 `--gnu`，
  或在 Keil 的 C/C++ 选项中勾选 GNU extensions），因为 `__typeof__` 是 GNU 扩展。
- 不想开启 GNU 扩展时，改用显式类型形式，例如：

  ```c
  kj_dlink_for_each_entry_type(my_item_t, pos, &head, node)
  {
      /* ... */
  }
  ```

- `offsetof` 为标准库内容，ARMCC 5/6 均直接支持。

## 限制

- 侵入式设计：每个链表成员关系需要一个 `kj_dlink_t` 节点；同一对象要同时属于多个链表时，
  需要在结构体中嵌入多个节点成员。
- 不管理内存：组件不分配、不释放节点，节点生命周期由调用方负责。
- 不做类型检查：`kj_dlink_for_each_entry` 等宏依赖调用方传入正确的成员名。
- 不做完整性校验：`KJ_DLINK_CONFIG_ASSERT` 默认只用于 NULL 参数检查；
  重复插入同一节点、重复删除、访问已删除节点都会破坏链表。
- `kj_dlink_splice()` 拼接后源链表处于未定义状态，必须重新初始化或丢弃；
  若希望自动清空源链表，使用 `kj_dlink_splice_init()`。
- `kj_dlink_del()` 之后节点不可再用，除非用 `kj_dlink_del_init()` 或重新初始化。
- 便捷类型化遍历宏需要 `__typeof__`（GCC/Clang、armcc `--gnu`）；不支持时使用
  `*_type` 版本。纯节点接口和 `*_type` 宏要求 C99。
- 不支持多线程并发访问（见“线程安全”）。

## 资源占用

- 静态 RAM：**0 字节**（无全局/文件级静态变量）。
- 每个节点（含链表头）：2 个指针，32 位平台 8 字节，64 位平台 16 字节。
- 代码：所有接口为 `static inline`，只把实际调用到的函数编译进目标文件；
  单个插入/删除/移动操作通常为十几到几十字节指令（取决于工具链优化）。
- 栈：无递归、无局部数组，单个操作通常只使用少量寄存器或 1–3 个指针大小的栈空间。
- `KJ_DLINK_CONFIG_POISON_NODES = 1` 时，每次 `kj_dlink_del()` 多两次指针写入。

## 测试

```sh
python test_util/kjtest.py run -c kj_dlink --report-dir component
```

- 测试源码：`test/test_dlink.c`
- 测试报告：`test_report.md`、`test_report.xml`（随组件提交）
- 共 25 个 Unity 测试用例，按 test_util 约定编译为 1 个测试可执行文件
  （CTest/报告计为 1 项），覆盖：
  - 空链表初始化、静态链表头宏
  - 头部/尾部插入顺序、空链表插入
  - 中间节点删除、节点删除后置空、`del_init`
  - 删除全部节点
  - 节点移动到头部/尾部
  - `splice` / `splice_init` / 空源链表拼接
  - 正向/反向/安全遍历、按类型遍历、遍历中删除、继续遍历
  - 显式类型遍历宏（`*_type`，不依赖 `__typeof__` 的 C99 路径）
  - `kj_dlink_entry` 指针换算

## 原理说明

链表头与普通节点使用同一类型 `kj_dlink_t`。空链表的 `next` 和 `prev` 都指向自己，
因此不需要额外的空判断或哨兵节点：

```text
空链表：       head -> head
非空链表：     head <-> node1 <-> node2 <-> head
```

插入和删除只修改相邻节点的 `next`/`prev` 指针，所以都是 O(1)。
`kj_dlink_entry` 通过 `offsetof(type, member)` 从节点地址反推出外层结构体地址；
该宏不访问内存，只做指针运算。

## 版本更新历史

| 版本 | 日期 | 说明 |
| --- | --- | --- |
| 0.1.0 | 2026-11-03 | 初始版本：纯头文件双向循环链表组件，要求 C99，提供 `*_type` 显式类型遍历宏、配置头与 25 项测试 |
