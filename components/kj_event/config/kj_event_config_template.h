#ifndef KJ_EVENT_CONFIG_H
#define KJ_EVENT_CONFIG_H

/*
 * kj_event 配置头模板。
 *
 * 使用方法：把本文件复制为 kj_event_config.h，放到你的工程中，并按需
 * 修改下面的宏。组件自带的 config/kj_event_config.h 是组件测试使用的
 * 默认配置，修改模板不会影响组件本身。
 */

/* --------------------------------------------------------------------------
 * 跨板能力
 *
 * 0 = 关闭（默认）。所有事件都来自本机，来源地址固定为 0。
 * 1 = 打开。提供发送回调注入、远端订阅和接收注入接口。
 *
 * 打开后组件只负责事件的序列化/反序列化，具体链路由调用方实现。
 * -------------------------------------------------------------------------- */
#ifndef KJ_EVENT_CONFIG_SUPPORT_REMOTE
#define KJ_EVENT_CONFIG_SUPPORT_REMOTE 0
#endif

/* --------------------------------------------------------------------------
 * 容量
 *
 * 两个存储区都随 kj_event_bus_t 实例一起分配，不产生独立的静态变量。
 * 队列深度和订阅项数量都必须大于 0。
 * -------------------------------------------------------------------------- */
#ifndef KJ_EVENT_CONFIG_QUEUE_ITEM_MAX
#define KJ_EVENT_CONFIG_QUEUE_ITEM_MAX 10
#endif

#ifndef KJ_EVENT_CONFIG_SUBSCRIBER_MAX
#define KJ_EVENT_CONFIG_SUBSCRIBER_MAX 10
#endif

/* --------------------------------------------------------------------------
 * 主题名称表
 *
 * 0 = 关闭（默认），不占用额外 RAM。
 * 1 = 打开，可使用 kj_event_topic_names_set()/kj_event_topic_name()。
 *     名称表本身由调用方提供，组件只保存指针，不拷贝。
 * -------------------------------------------------------------------------- */
#ifndef KJ_EVENT_CONFIG_ENABLE_TOPIC_NAME
#define KJ_EVENT_CONFIG_ENABLE_TOPIC_NAME 0
#endif

/* --------------------------------------------------------------------------
 * 订阅表临界区注入
 *
 * 默认展开为空，即 subscribe/unsubscribe 与 process 之间不保证互斥。
 * 需要运行时从一个任务订阅、另一个任务分发时，定义为自己的锁操作：
 *
 *   #define KJ_EVENT_CONFIG_LOCK(bus)   my_event_lock(bus)
 *   #define KJ_EVENT_CONFIG_UNLOCK(bus) my_event_unlock(bus)
 *
 * process 在锁内复制匹配项，释放锁后再回调，回调里可以再次调用组件接口。
 * 这里只保护订阅表；事件队列的线程安全由 kj_queue 的配置决定。
 * -------------------------------------------------------------------------- */
/*
#ifndef KJ_EVENT_CONFIG_LOCK
#define KJ_EVENT_CONFIG_LOCK(bus)   my_event_lock(bus)
#endif

#ifndef KJ_EVENT_CONFIG_UNLOCK
#define KJ_EVENT_CONFIG_UNLOCK(bus) my_event_unlock(bus)
#endif
*/

/* --------------------------------------------------------------------------
 * 低功耗 retention
 *
 * 本组件没有全局或文件级静态变量，所有状态都在调用方提供的 kj_event_bus_t
 * 实例里。是否需要把实例放到 retention 区域，由调用方用 KJ_RETENTION 决定。
 * -------------------------------------------------------------------------- */

#endif /* KJ_EVENT_CONFIG_H */
