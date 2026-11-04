# kj_event

事件总线组件（C99，零动态内存）。按“主题 + 事件号”发布事件，订阅者按
(来源地址, 主题, 事件号) 匹配后，在调用 `kj_event_process()` 的任务上下文
中被回调。可选打开跨板能力，把本机事件转发到其它板并接收对端事件。

## 用途

- 在模块之间传递状态变化，避免模块直接互相调用。
- 事件先进入实例内部队列，发布与处理解耦；发布者不关心谁订阅。
- 数据量小时按值拷贝进队列槽位；数据量大时只传指针，并可把释放动作交回
  调用方自己的内存池，全程不依赖 malloc/free。
- 跨板能力默认关闭。打开后组件只负责事件帧的序列化和反序列化，具体链路
  （CAN、UART、无线等）由调用方通过注入接口实现。
- 依赖 `kj_common`（统一错误码）和 `kj_queue`（事件队列），依赖由组件
  自己的 `CMakeLists.txt` 处理。外部工程只需要
  `add_subdirectory(components/kj_event)`。

## 接口

契约头：`include/kj_event.h`

```c
#include "kj_event.h"

#define TOPIC_SENSOR ((kj_event_topic_t)0x0100u)
enum { EVT_SENSOR_READY = 0 };

static kj_event_bus_t g_event;

static void on_sensor_ready(kj_event_bus_t *bus, uint8_t src_addr,
                            kj_event_topic_t topic, int8_t evt_id,
                            const void *data, uint32_t size, void *user_ctx)
{
    (void)bus; (void)src_addr; (void)topic; (void)evt_id; (void)user_ctx;
    /* data 只在回调期间有效，size 为 0 时 data 为 NULL */
}

void app_init(void)
{
    (void)kj_event_init(&g_event, 0u);   /* 关闭跨板时 local_addr 被忽略 */
    (void)kj_event_subscribe(&g_event, KJ_EVENT_SRC_LOCAL,
                             TOPIC_SENSOR, EVT_SENSOR_READY,
                             on_sensor_ready, NULL);
}

void app_loop(void)
{
    while (kj_event_process(&g_event, KJ_EVENT_NO_WAIT))
    {
    }
}

void sensor_ready(const uint32_t *value)
{
    (void)kj_event_post(&g_event, TOPIC_SENSOR, EVT_SENSOR_READY,
                        value, sizeof(*value), KJ_EVENT_NO_WAIT);
}
```

| 接口 | 说明 |
| --- | --- |
| `kj_event_init(bus, local_addr)` | 初始化实例，清空队列和订阅表；可重复调用 |
| `kj_event_subscribe(bus, src, topic, id, handler, ctx)` | 订阅；重复订阅返回 `KJ_ERR_ALREADY_EXISTS` |
| `kj_event_unsubscribe(bus, src, topic, id, handler, ctx)` | 退订；参数必须与订阅时完全一致 |
| `kj_event_post(bus, topic, id, data, size, timeout)` | 发布，`size <= sizeof(void *)` |
| `kj_event_post_ref(bus, topic, id, data, size, release, ctx, timeout)` | 发布，引用数据，不拷贝 |
| `kj_event_process(bus, timeout)` | 取一个事件并分发；返回是否取到事件 |
| `kj_event_remote_send_set(bus, send, ctx)` | （跨板）设置发送回调 |
| `kj_event_subscribe_remote(bus, remote_addr, topic, id)` | （跨板）注册远端转发订阅 |
| `kj_event_unsubscribe_remote(bus, remote_addr, topic, id)` | （跨板）取消远端转发订阅 |
| `kj_event_remote_rx(bus, src, frame, size, release, ctx)` | （跨板）注入一帧接收到的数据 |
| `kj_event_topic_names_set(bus, table, count)` | （可选）设置主题名称表 |
| `kj_event_topic_name(bus, topic)` | （可选）查找主题名称 |

命名统一使用组件名作为前缀：类型 `kj_event_*_t`，函数 `kj_event_*`，
宏 `KJ_EVENT_*`。

## 主题与事件号

主题是显式的 16 位编号，**编号本身就是跨板协议的一部分**，由调用方在
自己的头文件里分配，不依赖字符串或哈希：

```c
enum
{
    KJ_EVT_TOPIC_CAN    = 0x0100,
    KJ_EVT_TOPIC_BLE    = 0x0101,
    KJ_EVT_TOPIC_SYSTEM = 0x0102,
};
```

| 常量 | 含义 |
| --- | --- |
| `KJ_EVENT_TOPIC_NONE` (0) | 保留，不能发布也不能订阅 |
| `KJ_EVENT_TOPIC_ANY` (0xFFFF) | 仅用于订阅，且事件号必须是 `KJ_EVENT_ID_ANY` |
| `KJ_EVENT_ID_ANY` (-1) | 匹配该主题下的任意事件号 |
| `KJ_EVENT_SRC_LOCAL` (0) | 语义上的“本机”，匹配实例的 `local_addr` |
| `KJ_EVENT_SRC_ANY_REMOTE` (0xFE) | 任意外部来源 |
| `KJ_EVENT_SRC_ANY` (0xFF) | 任意来源，含本机 |

关闭跨板时 `local_addr` 固定为 0，所以 `KJ_EVENT_SRC_LOCAL` 就是 0；
订阅来源只接受 `KJ_EVENT_SRC_LOCAL` 和 `KJ_EVENT_SRC_ANY`。打开跨板时
真实板地址只能是 0x01 - 0xFD。

## 事件数据传递

字段 | 值语义 `kj_event_post()` | 引用语义 `kj_event_post_ref()`
| --- | --- | --- |
| 数据长度上限 | `sizeof(void *)` | 不限（跨板转发时限 65535） |
| 是否拷贝 | 是，拷入队列槽位 | 否，只保存指针 |
| 发布返回后调用方能否复用缓冲区 | 可以 | 不可以，直到事件处理完 |
| `release` 回调 | 无 | 分发结束后调用一次，可传 NULL |

引用模式的所有权规则：

- `release` 非空：数据所有权移交给组件。分发结束（无论是否有订阅者命中）
  后调用一次 `release(data, size, release_ctx)`，调用方可以在这里把内存
  还回自己的池。
- `release` 为空：调用方保留所有权，必须自己保证数据在被 `process`
  处理之前一直有效。
- 入队失败（队列满、参数非法）：不调用 `release`，所有权仍在调用方，
  可以重试。
- `kj_event_post()` 遇到 `size > sizeof(void *)` 返回 `KJ_ERR_DATA_SIZE`，
  **不会**隐式降级成引用模式。

内联数据按 `sizeof(void *)` 对齐。需要 `uint64_t`、`double` 等更强对齐的
类型，或者结构体大于一个指针时，请使用引用模式。

## 跨板能力

通过 `KJ_EVENT_CONFIG_SUPPORT_REMOTE` 打开，默认关闭。

### 发送

调用方注册发送回调，远端转发订阅命中本机事件时调用：

```c
static kj_ret_t link_send(uint8_t dst_addr,
                          const void *header, uint32_t header_size,
                          const void *data, uint32_t data_size,
                          void *user_ctx)
{
    return my_link_send_frame(dst_addr, header, header_size,
                              data, data_size) ? KJ_OK : KJ_ERR_INTERNAL;
}

(void)kj_event_remote_send_set(&g_event, link_send, my_link_ctx);
(void)kj_event_subscribe_remote(&g_event, 2u, KJ_EVT_TOPIC_CAN, 3);
```

`header` 是 `KJ_EVENT_WIRE_HEADER_SIZE`（5）字节，`data` 紧跟其后。回调
只需按顺序把两者发出去；需要连续缓冲区时由链路自己在帧缓冲里拼接。

### 线格式

| 偏移 | 长度 | 内容 |
| --- | --- | --- |
| 0 | 1 | 事件号（int8 按 uint8 传输） |
| 1 | 2 | 主题，小端 |
| 3 | 2 | 数据长度，小端 |
| 5 | N | 数据 |

字节序在代码里显式处理，不依赖板子的端序。来源地址不在线格式中，由接收
端的链路层提供给 `kj_event_remote_rx()`。线上数据长度只有 16 位，超过
65535 字节的事件不会被转发（本机分发不受影响）。

### 接收

```c
/* 链路层收到一帧后 */
kj_ret_t ret = kj_event_remote_rx(&g_event, src_board_addr,
                                  frame, frame_size, NULL, NULL);
```

`frame` 必须是“头部 + 数据”连续存放。组件不拷贝数据，所以 `frame` 在
对应事件被处理完之前必须保持有效；如果链路缓冲会被立刻复用，请在
`release` 里归还整帧内存，并把帧地址放进 `release_ctx`：

```c
kj_event_remote_rx(&g_event, src, frame, frame_size, frame_release, frame);
/* 回调：frame_release(data, size, ctx) 中 data 指向 frame 内的数据区，
   ctx 就是整帧地址。 */
```

远端转发订阅只匹配本机事件，不会转发从其它板收到的事件，因此不会形成
板间循环；也不支持多跳转发。

## 配置项

配置头模板：`config/kj_event_config_template.h`

| 宏 | 默认值 | 说明 |
| --- | --- | --- |
| `KJ_EVENT_CONFIG_SUPPORT_REMOTE` | 0 | 打开跨板能力 |
| `KJ_EVENT_CONFIG_QUEUE_ITEM_MAX` | 10 | 事件队列深度，必须大于 0 |
| `KJ_EVENT_CONFIG_SUBSCRIBER_MAX` | 10 | 订阅项上限，必须大于 0 |
| `KJ_EVENT_CONFIG_ENABLE_TOPIC_NAME` | 0 | 提供主题名称表和查找接口 |
| `KJ_EVENT_CONFIG_LOCK(bus)` | 空 | 订阅表临界区注入 |
| `KJ_EVENT_CONFIG_UNLOCK(bus)` | 空 | 订阅表临界区注入 |

本组件没有全局或文件级静态变量，因此没有 retention 配置宏；实例
`kj_event_bus_t` 由调用方分配，是否放到 retention 区域由调用方决定。

## 线程安全

- `kj_event_post()`/`kj_event_post_ref()` 可从任意任务调用，前提是内部
  `kj_queue` 的实现线程安全（`KJ_QUEUE_CONFIG_USE_FREERTOS == 1`），或在
  裸机实现下给 `kj_queue` 注入了 `KJ_QUEUE_CONFIG_LOCK/UNLOCK`。
- `kj_event_process()` 只能由一个任务调用，不能并发调用。
- `subscribe/unsubscribe` 与 `process` 之间默认不保证互斥。需要运行时从
  其它任务修改订阅时，定义 `KJ_EVENT_CONFIG_LOCK/UNLOCK`。
- `process` 在锁内复制匹配的订阅项，释放锁之后才执行回调。因此回调里可以
  安全地发布事件、订阅或退订；订阅变化从下一个事件开始生效，退订不会影响
  已经进入本次分发快照的订阅项。
- `init` 不能与其它操作并发。
- 回调中的数据指针只在回调期间有效，回调不得保存。
- 组件不提供 FromISR 接口。`kj_queue` 的 FreeRTOS 实现本身不支持中断
  上下文，因此本组件同样不支持在中断里发布事件。

## 资源占用

32 位 ARM（Cortex-M4，`-Os`，默认配置）：

| 项 | 大小 |
| --- | --- |
| `sizeof(kj_event_bus_t)` | 432 字节 |
| 每个队列槽位 `sizeof(kj_event_slot_t)` | 24 字节 |
| 每个订阅项 `sizeof(kj_event_subscriber_t)` | 16 字节 |
| `.text` | 976 字节 |
| `.data` / `.bss` | 0 / 0 |

打开跨板或主题名称表后实例为 440 字节；跨板和名称表同时打开时 `.text`
为 1624 字节。实例大小随 `KJ_EVENT_CONFIG_QUEUE_ITEM_MAX` 和
`KJ_EVENT_CONFIG_SUBSCRIBER_MAX` 线性增长。`kj_event_process()` 还会在
栈上分配一个 `KJ_EVENT_CONFIG_SUBSCRIBER_MAX` 项的订阅快照数组（默认
160 字节），配置较大时请预留相应栈空间。若 `kj_queue` 选择 FreeRTOS
实现，`kj_event_bus_t` 中的队列控制块会变大。

## 注意事项与未覆盖情况

- 关闭跨板时，`src_addr` 只接受 `KJ_EVENT_SRC_LOCAL`(0) 和
  `KJ_EVENT_SRC_ANY`；传入具体外部地址会返回 `KJ_ERR_INVALID_ADDR`，
  避免写出永远不生效的订阅。
- 远端转发订阅不会缓存事件：没有设置发送回调、链路返回失败、数据超过
  65535 字节时，该次转发被丢弃，没有重试。
- 不提供动态远端订阅协议（例如由对端请求订阅）。订阅拓扑由调用方在
  本机注册。
- 不支持接收事件的多跳转发。
- 主题名称表只保存指针，不拷贝内容；表必须比实例活得久，或者重新 init。
- 重复 init 会清空队列。队列里的引用事件会先调用 `release`，不会丢失
  调用方已经移交的内存。
- `evt_id` 是 `int8_t`，`-1` 被用作通配值；发布时请使用 0 - 127。

## 测试

| 可执行测试 | 用例数 | 覆盖内容 |
| --- | --- | --- |
| `kj_event/test_event` | 26 | 发布/订阅/退订、通配匹配、内联与引用语义、release 时机、队列满、回调内发布与订阅、重新初始化 |
| `kj_event/test_event_remote` | 15 | 线格式、远端订阅转发、接收注入、循环防护、非法帧、release、超长数据 |
| `kj_event/test_event_names` | 5 | 主题名称表设置、查找、清除和重新初始化 |
| `kj_event/test_event_lock` | 9 | 锁注入次数、空队列不加锁、回调执行时锁已释放 |

测试结果见同目录的 `test_report.md` / `test_report.xml`。

## 版本历史

### 0.1.0（2026-11-04）

- 初始版本：事件总线、主题编号、订阅/退订、值/引用两种数据传递方式。
- 跨板能力可选，只提供发送和接收注入接口，不包含具体链路。
- 主题名称表可选，默认关闭。
- 统一使用 `kj_common` 错误码。
