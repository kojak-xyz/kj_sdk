#ifndef KJ_EVENT_CONFIG_H
#define KJ_EVENT_CONFIG_H

/*
 * kj_event 组件配置。
 *
 * 本文件是组件自带的默认配置，参与构建与测试。实际使用时请把
 * kj_event_config_template.h 复制为 kj_event_config.h 放到自己的工程中，
 * 并保证该目录在 include 路径中优先于本组件目录。
 */

/*
 * 跨板事件能力：
 * 0 = 关闭（默认）。所有事件都来自本机，来源地址固定为 0。
 * 1 = 打开。提供发送回调注入、远端订阅和接收注入接口。
 *
 * 打开后组件只负责事件的序列化/反序列化，不包含任何具体链路实现。
 */
#ifndef KJ_EVENT_CONFIG_SUPPORT_REMOTE
#define KJ_EVENT_CONFIG_SUPPORT_REMOTE 0
#endif

#if (KJ_EVENT_CONFIG_SUPPORT_REMOTE != 0) && (KJ_EVENT_CONFIG_SUPPORT_REMOTE != 1)
#error "KJ_EVENT_CONFIG_SUPPORT_REMOTE must be 0 or 1"
#endif

/*
 * 事件队列深度。每个槽位保存一个事件（固定大小），必须大于 0。
 *
 * 队列存储区随 kj_event_bus_t 实例一起分配，实例大小约为
 *   sizeof(kj_event_bus_t) = 队列控制块 + SUBSCRIBER_MAX * 16
 *                        + QUEUE_ITEM_MAX * sizeof(kj_event_slot_t)
 * 具体数值可用 host 编译后打印 sizeof(kj_event_bus_t) 获得。
 */
#ifndef KJ_EVENT_CONFIG_QUEUE_ITEM_MAX
#define KJ_EVENT_CONFIG_QUEUE_ITEM_MAX 10
#endif

/*
 * 订阅项上限，必须大于 0。订阅表随 kj_event_bus_t 实例一起分配。
 * 远端转发订阅与本地订阅共用这些槽位。
 */
#ifndef KJ_EVENT_CONFIG_SUBSCRIBER_MAX
#define KJ_EVENT_CONFIG_SUBSCRIBER_MAX 10
#endif

/*
 * 主题名称表：
 * 0 = 关闭（默认），组件不保存主题名称，日志由调用方自己打印编号。
 * 1 = 打开，额外提供 kj_event_topic_names_set()/kj_event_topic_name()。
 */
#ifndef KJ_EVENT_CONFIG_ENABLE_TOPIC_NAME
#define KJ_EVENT_CONFIG_ENABLE_TOPIC_NAME 0
#endif

#if (KJ_EVENT_CONFIG_ENABLE_TOPIC_NAME != 0) && \
    (KJ_EVENT_CONFIG_ENABLE_TOPIC_NAME != 1)
#error "KJ_EVENT_CONFIG_ENABLE_TOPIC_NAME must be 0 or 1"
#endif

/*
 * 订阅表临界区注入，默认展开为空（非线程安全）。
 *
 * 需要在运行时从其它任务订阅/退订时，定义为工程自己的加锁/解锁操作：
 *   #define KJ_EVENT_CONFIG_LOCK(bus)   my_event_enter_critical()
 *   #define KJ_EVENT_CONFIG_UNLOCK(bus) my_event_exit_critical()
 *
 * 宏参数是当前 kj_event_bus_t 指针。process 在锁内复制匹配的订阅项，释放锁之后
 * 才调用用户回调，因此回调里可以再次调用组件的订阅/发布接口。
 *
 * 注意：这里的锁只保护订阅表。事件队列的线程安全由 kj_queue 自己的配置决定。
 */
#ifndef KJ_EVENT_CONFIG_LOCK
#define KJ_EVENT_CONFIG_LOCK(bus) ((void)(bus))
#endif

#ifndef KJ_EVENT_CONFIG_UNLOCK
#define KJ_EVENT_CONFIG_UNLOCK(bus) ((void)(bus))
#endif

/*
 * 低功耗 retention：本组件没有全局或文件级静态变量。所有状态都在调用方
 * 提供的 kj_event_bus_t 实例中，是否放到 retention 区域由调用方决定。
 */

#endif /* KJ_EVENT_CONFIG_H */
