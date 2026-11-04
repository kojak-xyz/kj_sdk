#ifndef KJ_EVENT_H
#define KJ_EVENT_H

#include <stdbool.h>
#include <stdint.h>

#include "kj_common.h"
#include "kj_event_config.h"
#include "kj_queue.h"

#ifdef __cplusplus
extern "C"
{
#endif

/*
 * kj_event - 事件总线组件（要求 C99 或更新标准）。
 *
 * 按“主题 + 事件号”发布事件，订阅者按 (来源地址, 主题, 事件号) 匹配后，
 * 在调用 kj_event_process() 的任务上下文中被回调。事件先进入实例内部队列，
 * 发布与处理解耦。组件不分配任何内存：kj_event_bus_t 实例和事件数据都由
 * 调用方提供。
 *
 * 事件数据有两种传递方式：
 * - 值语义 kj_event_post()：数据不超过 sizeof(void *) 时拷贝进队列槽位，
 *   发布返回后调用方可以立即复用原缓冲区。
 * - 引用语义 kj_event_post_ref()：不拷贝数据，只保存指针。数据必须在事件被
 *   process 处理完之前保持有效；可选的 release 回调在分发结束后调用，
 *   用于把内存归还给调用方自己的池或缓冲区。
 *
 * 跨板能力由 KJ_EVENT_CONFIG_SUPPORT_REMOTE 控制，默认关闭：
 * - 关闭时所有事件都来自本机，来源地址固定为 0。订阅时 src_addr 传 0
 *   （或 KJ_EVENT_SRC_ANY），init 的 local_addr 参数被忽略。
 * - 打开时组件不实现任何链路：发送通过 kj_event_remote_send_set() 注入的
 *   回调完成，接收由调用方拿到链路数据后调用 kj_event_remote_rx() 注入。
 *   线上格式见 Readme.md。
 *
 * 线程安全：
 * - kj_event_post()/kj_event_post_ref() 可从任意任务调用，前提是内部
 *   kj_queue 的实现本身线程安全（FreeRTOS 实现），或在裸机实现下通过
 *   KJ_QUEUE_CONFIG_LOCK/UNLOCK 注入了临界区。kj_queue 的 FreeRTOS 实现
 *   不提供 FromISR 接口，因此本组件同样不支持在中断中发布。
 * - kj_event_process() 只能由一个任务调用，不能并发调用。
 * - subscribe/unsubscribe 与 process 之间默认不保证互斥。需要运行时动态
 *   订阅时，在配置头中定义 KJ_EVENT_CONFIG_LOCK/UNLOCK。process 在锁内
 *   复制匹配的订阅项，释放锁之后才回调，因此回调里可以安全地发布事件或
 *   修改订阅；订阅变化从下一个事件开始生效。
 * - init 不能与任何其它操作并发。
 *
 * 回调约束：事件数据指针只在回调执行期间有效，回调不得保存该指针。
 */

/* 事件主题（分组）编号。0 保留为非法值。 */
typedef uint16_t kj_event_topic_t;

#define KJ_EVENT_TOPIC_NONE ((kj_event_topic_t)0u)
#define KJ_EVENT_TOPIC_ANY  ((kj_event_topic_t)0xFFFFu)

/* 通配事件号。只能与 KJ_EVENT_TOPIC_ANY 搭配订阅。 */
#define KJ_EVENT_ID_ANY ((int8_t)-1)

/*
 * 来源地址。
 * KJ_EVENT_SRC_LOCAL 是语义上的“本机”：匹配实例自己的 local_addr，而不是
 * 固定匹配数值 0。关闭跨板时 local_addr 固定为 0，所以它等价于 0。
 * 0xFE 和 0xFF 是通配符；打开跨板时真实板地址只能是 0x01 - 0xFD。
 */
#define KJ_EVENT_SRC_LOCAL      ((uint8_t)0x00u) /* 本机 */
#define KJ_EVENT_SRC_ANY_REMOTE ((uint8_t)0xFEu) /* 任意外部来源 */
#define KJ_EVENT_SRC_ANY        ((uint8_t)0xFFu) /* 任意来源，含本机 */

/*
 * 跨板线格式的头部长度（字节）。格式定义：
 *   [0]    事件号（按 uint8_t 传输）
 *   [1..2] 主题，小端
 *   [3..4] 数据长度，小端
 *   之后紧跟 data_size 字节的数据。
 * 来源地址不在线格式中：接收端的链路层知道自己收到的是哪块板的数据，
 * 由 kj_event_remote_rx() 的 src_addr 参数给出。
 */
#define KJ_EVENT_WIRE_HEADER_SIZE 5u

/* 超时参数，语义与 kj_queue 相同。 */
#define KJ_EVENT_NO_WAIT      KJ_QUEUE_NO_WAIT
#define KJ_EVENT_WAIT_FOREVER KJ_QUEUE_WAIT_FOREVER

struct kj_event_bus;
typedef struct kj_event_bus kj_event_bus_t;

/*
 * 事件回调。
 *
 * bus：触发回调的总线实例，可用于在回调里发布后续事件。
 * src_addr：事件来源地址。关闭跨板时固定为 0。
 * topic/evt_id：发布时给出的主题和事件号。
 * data/size：事件数据。size 为 0 时 data 为 NULL；否则 data 只在回调期间有效。
 * user_ctx：订阅时给出的用户上下文。
 */
typedef void (*kj_event_handler_t)(kj_event_bus_t *bus,
                                   uint8_t src_addr,
                                   kj_event_topic_t topic,
                                   int8_t evt_id,
                                   const void *data,
                                   uint32_t size,
                                   void *user_ctx);

/*
 * 引用数据的释放回调。
 *
 * 在事件分发结束（所有匹配的订阅者都返回）之后调用一次。即使没有任何
 * 订阅者匹配，也会调用。data/size 是发布时传入的指针和长度；
 * user_ctx 是发布时传入的 release_ctx。
 */
typedef void (*kj_event_release_fn_t)(void *data, uint32_t size, void *user_ctx);

/*
 * 队列槽位。内部类型，调用方不要直接访问；放在头文件里是因为
 * kj_event_bus_t 由调用方分配。
 */
typedef struct
{
    uint32_t size;
    union
    {
        void *word; /* size <= sizeof(void *) 时按字节内联存放 */
        struct
        {
            void *ptr; /* 引用模式的数据指针 */
            kj_event_release_fn_t release;
            void *release_ctx;
        } ref;
    } data;
    kj_event_topic_t topic;
    uint8_t src_addr;
    int8_t evt_id;
    uint8_t is_ref;
} kj_event_slot_t;

/*
 * 订阅项。内部类型，调用方不要直接访问。
 */
typedef struct
{
    kj_event_handler_t handler; /* NULL 表示空槽 */
    void *user_ctx;
    kj_event_topic_t topic;
    uint8_t src_addr;
    int8_t evt_id;
    uint8_t kind;        /* 0 = 本地订阅，1 = 远端转发订阅 */
    uint8_t remote_addr; /* kind == 1 时的目标板地址 */
} kj_event_subscriber_t;

#if KJ_EVENT_CONFIG_SUPPORT_REMOTE
/*
 * 跨板发送回调。
 *
 * dst_addr：目标板地址，来自 kj_event_subscribe_remote()。
 * header/header_size：KJ_EVENT_WIRE_HEADER_SIZE 字节的线格式头部。
 * data/data_size：事件数据，可以为 NULL/0。
 * user_ctx：kj_event_remote_send_set() 给出的上下文。
 *
 * 回调需要把 header 和 data 依次发出去。返回 KJ_OK 表示已交给链路；
 * 其它值表示失败。组件不做重试，也不保存失败的事件。header 和 data 只在
 * 回调执行期间有效，回调不得保存指针。
 *
 * 该回调在调用 kj_event_process() 的任务上下文中执行。
 */
typedef kj_ret_t (*kj_event_remote_send_fn_t)(uint8_t dst_addr,
                                              const void *header,
                                              uint32_t header_size,
                                              const void *data,
                                              uint32_t data_size,
                                              void *user_ctx);
#endif

#if KJ_EVENT_CONFIG_ENABLE_TOPIC_NAME
/* 主题名称表项。表由调用方提供，生命周期必须覆盖总线实例。 */
typedef struct
{
    kj_event_topic_t topic;
    const char *name;
} kj_event_topic_name_t;
#endif

/*
 * 事件队列存储区。使用联合体保证满足 FreeRTOS 静态队列的对齐要求。
 * 该类型是内部实现细节，随 kj_event_bus_t 一起由调用方分配。
 */
typedef union kj_event_queue_storage
{
    uint8_t bytes[KJ_EVENT_CONFIG_QUEUE_ITEM_MAX * sizeof(kj_event_slot_t)];
    uint64_t align_u64;
    void *align_ptr;
    long double align_long_double;
} kj_event_queue_storage_t;

/*
 * 事件总线实例。调用方分配，通常是一个静态变量。
 * 内部字段不要直接访问。
 */
struct kj_event_bus
{
    kj_queue_t queue;

    kj_event_subscriber_t subscribers[KJ_EVENT_CONFIG_SUBSCRIBER_MAX];

    kj_event_queue_storage_t queue_mem;

    uint8_t local_addr;  /* 关闭跨板时固定为 0 */
    uint8_t initialized;

#if KJ_EVENT_CONFIG_ENABLE_TOPIC_NAME
    const kj_event_topic_name_t *topic_names;
    uint32_t topic_name_count;
#endif

#if KJ_EVENT_CONFIG_SUPPORT_REMOTE
    kj_event_remote_send_fn_t remote_send;
    void *remote_send_ctx;
#endif
};

/*
 * 初始化总线实例：清空订阅表、清空事件队列。
 *
 * local_addr：本机板地址。关闭跨板时忽略，内部固定为 0；打开跨板时必须是
 *             真实地址 0x01 - 0xFD（0、0xFE、0xFF 分别保留给“本机”语义和
 *             两个通配符）。
 *
 * 返回 KJ_OK 表示成功；bus 为 NULL 返回 KJ_ERR_NULL；地址非法返回
 * KJ_ERR_INVALID_ADDR；内部队列初始化失败返回 KJ_ERR_INTERNAL。
 *
 * 重复调用 init 会丢弃队列中尚未处理的事件并清空所有订阅；其中引用模式的
 * 事件会先调用一次 release，调用方不会因为重新初始化而丢失已移交的内存。
 * 不能与其它操作并发调用。
 */
kj_ret_t kj_event_init(kj_event_bus_t *bus, uint8_t local_addr);

/*
 * 订阅事件。
 *
 * src_addr：只接收来自该地址的事件。KJ_EVENT_SRC_LOCAL 匹配本机，
 *           KJ_EVENT_SRC_ANY 匹配所有来源，KJ_EVENT_SRC_ANY_REMOTE 只匹配
 *           外部来源。关闭跨板时只接受 KJ_EVENT_SRC_LOCAL 和
 *           KJ_EVENT_SRC_ANY。
 * topic：KJ_EVENT_TOPIC_ANY 表示任意主题，此时 evt_id 必须是 KJ_EVENT_ID_ANY。
 * evt_id：KJ_EVENT_ID_ANY 表示该主题下的任意事件。
 * handler：非空回调。
 * user_ctx：原样传给回调。
 *
 * 相同的 (src_addr, topic, evt_id, handler, user_ctx) 重复订阅会被拒绝。
 *
 * 返回 KJ_OK；参数为空返回 KJ_ERR_NULL；主题为 0 返回 KJ_ERR_INVALID_PARAM；
 * KJ_EVENT_TOPIC_ANY 搭配非通配事件号返回 KJ_ERR_FORBIDDEN；来源地址非法
 * 返回 KJ_ERR_INVALID_ADDR；重复订阅返回 KJ_ERR_ALREADY_EXISTS；订阅表满
 * 返回 KJ_ERR_NO_MEM；未初始化返回 KJ_ERR_INVALID_STATE。
 */
kj_ret_t kj_event_subscribe(kj_event_bus_t *bus,
                            uint8_t src_addr,
                            kj_event_topic_t topic,
                            int8_t evt_id,
                            kj_event_handler_t handler,
                            void *user_ctx);

/*
 * 退订事件。参数必须与订阅时完全一致。
 *
 * 返回 KJ_OK；未找到返回 KJ_ERR_NOT_FOUND；其余错误码同 kj_event_subscribe()。
 * 已经复制到本次分发快照里的订阅项仍可能被本次事件调用。
 */
kj_ret_t kj_event_unsubscribe(kj_event_bus_t *bus,
                              uint8_t src_addr,
                              kj_event_topic_t topic,
                              int8_t evt_id,
                              kj_event_handler_t handler,
                              void *user_ctx);

/*
 * 发布事件（值语义）。
 *
 * data/size：事件数据。size 不能超过 sizeof(void *)，超过时请使用
 *            kj_event_post_ref()，组件不会隐式降级。
 * timeout_ticks：队列满时的等待时间。裸机队列忽略该参数。
 *
 * 事件来源地址自动使用本机地址（关闭跨板时为 0）。
 *
 * 返回 KJ_OK；参数错误见各错误码；队列满返回 KJ_ERR_NO_MEM；
 * 数据超过内联长度返回 KJ_ERR_DATA_SIZE。
 */
kj_ret_t kj_event_post(kj_event_bus_t *bus,
                       kj_event_topic_t topic,
                       int8_t evt_id,
                       const void *data,
                       uint32_t size,
                       uint32_t timeout_ticks);

/*
 * 发布事件（引用语义，不拷贝数据）。
 *
 * data 必须在事件被 process 处理完之前保持有效。release 可以为 NULL：
 * 此时调用方保留所有权，需要自己保证数据生命周期；非 NULL 时，组件在
 * 分发结束（无论是否有订阅者）后调用一次 release，把所有权交还调用方。
 *
 * 入队失败时不会调用 release，数据仍归调用方所有，可以重试。
 * 发布成功后调用方不得再修改或释放 data。
 *
 * 其余参数和返回值同 kj_event_post()。
 */
kj_ret_t kj_event_post_ref(kj_event_bus_t *bus,
                           kj_event_topic_t topic,
                           int8_t evt_id,
                           void *data,
                           uint32_t size,
                           kj_event_release_fn_t release,
                           void *release_ctx,
                           uint32_t timeout_ticks);

/*
 * 从队列取一个事件并分发给所有匹配的订阅者。
 *
 * 返回 true 表示取到了一个事件并完成分发（即使没有任何订阅者匹配）；
 * 返回 false 表示实例无效、队列为空或等待超时。
 *
 * 事件数据只在回调期间有效。分发使用订阅表快照：回调里修改订阅不会影响
 * 当前事件。
 */
bool kj_event_process(kj_event_bus_t *bus, uint32_t timeout_ticks);

#if KJ_EVENT_CONFIG_SUPPORT_REMOTE

/*
 * 设置跨板发送回调。send 为 NULL 表示清除。
 *
 * 转发订阅产生的发送请求会调用该回调。未设置回调时，转发订阅仍然可以
 * 注册，但匹配的事件不会被转发（不做缓存、不做重试）。
 *
 * 返回 KJ_OK；参数为空返回 KJ_ERR_NULL；未初始化返回 KJ_ERR_INVALID_STATE。
 */
kj_ret_t kj_event_remote_send_set(kj_event_bus_t *bus,
                                  kj_event_remote_send_fn_t send,
                                  void *user_ctx);

/*
 * 注册远端转发订阅：本机发生 (topic, evt_id) 事件时，转发给 remote_addr。
 *
 * remote_addr 必须是真实板地址 0x01 - 0xFD（不能是 0、通配符，也不能是
 * 本机地址）。
 * 远端转发订阅只匹配本机产生的事件，不会转发从其它板收到的事件，
 * 因此不会形成板间循环。
 *
 * 返回 KJ_OK；参数错误见各错误码；重复订阅返回 KJ_ERR_ALREADY_EXISTS。
 */
kj_ret_t kj_event_subscribe_remote(kj_event_bus_t *bus,
                                   uint8_t remote_addr,
                                   kj_event_topic_t topic,
                                   int8_t evt_id);

/*
 * 取消远端转发订阅。参数必须与注册时完全一致。
 * 返回 KJ_OK 或 KJ_ERR_NOT_FOUND。
 */
kj_ret_t kj_event_unsubscribe_remote(kj_event_bus_t *bus,
                                     uint8_t remote_addr,
                                     kj_event_topic_t topic,
                                     int8_t evt_id);

/*
 * 注入一帧从链路收到的跨板事件。frame 是线格式的头部和数据，连续存放。
 *
 * src_addr：链路层提供的数据来源板地址，必须是真实地址 0x01 - 0xFD，
 *           不能是 0、本机地址或通配符。
 * frame_size：必须等于 KJ_EVENT_WIRE_HEADER_SIZE + 头部中的数据长度。
 * release：可以为 NULL。非 NULL 时在事件分发结束后调用一次，参数中的
 *          data 是 frame 内部的数据指针（frame + KJ_EVENT_WIRE_HEADER_SIZE），
 *          size 是数据长度。把 frame 或它所在的池块放进 release_ctx，
 *          即可在回调里归还整帧内存。
 *
 * frame 在事件被 process 处理完之前必须保持有效（release 非 NULL 时，
 * 也可以在 release 里释放）。入队失败时不调用 release，调用方保留所有权。
 *
 * 返回 KJ_OK；frame 为空返回 KJ_ERR_NULL；长度不符返回 KJ_ERR_INVALID_LENGTH；
 * 主题非法返回 KJ_ERR_INVALID_DATA；来源地址非法返回 KJ_ERR_INVALID_ADDR；
 * 队列满返回 KJ_ERR_NO_MEM。
 *
 * 本函数不等待队列空位。
 */
kj_ret_t kj_event_remote_rx(kj_event_bus_t *bus,
                            uint8_t src_addr,
                            void *frame,
                            uint32_t frame_size,
                            kj_event_release_fn_t release,
                            void *release_ctx);

#endif /* KJ_EVENT_CONFIG_SUPPORT_REMOTE */

#if KJ_EVENT_CONFIG_ENABLE_TOPIC_NAME

/*
 * 设置主题名称表。组件只保存指针，不拷贝内容；表必须一直有效到实例
 * 重新 init 或被新的表替换。count 为 0 时允许 table 为 NULL。
 *
 * 返回 KJ_OK；参数非法返回 KJ_ERR_NULL；未初始化返回 KJ_ERR_INVALID_STATE。
 */
kj_ret_t kj_event_topic_names_set(kj_event_bus_t *bus,
                                  const kj_event_topic_name_t *table,
                                  uint32_t count);

/*
 * 查找主题名称。未找到或未启用名称表时返回 NULL。
 */
const char *kj_event_topic_name(const kj_event_bus_t *bus, kj_event_topic_t topic);

#endif /* KJ_EVENT_CONFIG_ENABLE_TOPIC_NAME */

#ifdef __cplusplus
}
#endif

#endif /* KJ_EVENT_H */
