#include "kj_event.h"

#include <stddef.h>
#include <string.h>

KJ_STATIC_ASSERT(KJ_EVENT_CONFIG_QUEUE_ITEM_MAX > 0);
KJ_STATIC_ASSERT(KJ_EVENT_CONFIG_SUBSCRIBER_MAX > 0);
KJ_STATIC_ASSERT(KJ_EVENT_WIRE_HEADER_SIZE == 5u);

#define KJ_EVENT_SUBSCRIBER_KIND_LOCAL  0u
#define KJ_EVENT_SUBSCRIBER_KIND_REMOTE 1u

static bool bus_is_ready(const kj_event_bus_t *bus)
{
    return (bus != NULL) && (bus->initialized == 1u);
}

static kj_ret_t check_publish_topic(kj_event_topic_t topic)
{
    if (topic == KJ_EVENT_TOPIC_NONE)
    {
        return KJ_ERR_INVALID_PARAM;
    }

    if (topic == KJ_EVENT_TOPIC_ANY)
    {
        /* 通配主题只用于订阅，不能作为发布目标。 */
        return KJ_ERR_FORBIDDEN;
    }

    return KJ_OK;
}

static kj_ret_t check_subscribe_args(uint8_t src_addr,
                                     kj_event_topic_t topic,
                                     int8_t evt_id,
                                     kj_event_handler_t handler)
{
    if (handler == NULL)
    {
        return KJ_ERR_NULL;
    }

    if (topic == KJ_EVENT_TOPIC_NONE)
    {
        return KJ_ERR_INVALID_PARAM;
    }

    if ((topic == KJ_EVENT_TOPIC_ANY) && (evt_id != KJ_EVENT_ID_ANY))
    {
        return KJ_ERR_FORBIDDEN;
    }

#if !KJ_EVENT_CONFIG_SUPPORT_REMOTE
    /*
     * 关闭跨板时所有事件都来自本机。只接受 0 和任意来源；任何具体的外部
     * 地址都不会有事件匹配，直接拒绝，避免写出永远不生效的订阅。
     */
    if ((src_addr != KJ_EVENT_SRC_LOCAL) && (src_addr != KJ_EVENT_SRC_ANY))
    {
        return KJ_ERR_INVALID_ADDR;
    }
#else
    (void)src_addr;
#endif

    return KJ_OK;
}

static bool subscriber_is_duplicated(const kj_event_subscriber_t *subscribers,
                                     uint8_t src_addr,
                                     kj_event_topic_t topic,
                                     int8_t evt_id,
                                     kj_event_handler_t handler,
                                     void *user_ctx)
{
    uint32_t i;

    for (i = 0u; i < (uint32_t)KJ_EVENT_CONFIG_SUBSCRIBER_MAX; ++i)
    {
        const kj_event_subscriber_t *entry = &subscribers[i];

        if (entry->handler == NULL)
        {
            continue;
        }

        if ((entry->src_addr == src_addr) && (entry->topic == topic) &&
            (entry->evt_id == evt_id) && (entry->handler == handler) &&
            (entry->user_ctx == user_ctx))
        {
            return true;
        }
    }

    return false;
}

static kj_event_subscriber_t *subscriber_find_free(kj_event_bus_t *bus)
{
    uint32_t i;

    for (i = 0u; i < (uint32_t)KJ_EVENT_CONFIG_SUBSCRIBER_MAX; ++i)
    {
        if (bus->subscribers[i].handler == NULL)
        {
            return &bus->subscribers[i];
        }
    }

    return NULL;
}

static bool subscriber_matches(const kj_event_bus_t *bus,
                               const kj_event_subscriber_t *subscriber,
                               const kj_event_slot_t *slot)
{
    bool topic_ok;
    bool id_ok;
    bool src_ok;

    topic_ok = (subscriber->topic == slot->topic) ||
               (subscriber->topic == KJ_EVENT_TOPIC_ANY);

    id_ok = (subscriber->evt_id == slot->evt_id) ||
            (subscriber->evt_id == KJ_EVENT_ID_ANY);

    /*
     * KJ_EVENT_SRC_LOCAL 是语义上的“本机”，匹配实例的 local_addr，
     * 而不是固定匹配地址 0。关闭跨板时 local_addr 就是 0。
     */
    src_ok = (subscriber->src_addr == slot->src_addr) ||
             (subscriber->src_addr == KJ_EVENT_SRC_ANY) ||
             ((subscriber->src_addr == KJ_EVENT_SRC_LOCAL) &&
              (slot->src_addr == bus->local_addr)) ||
             ((subscriber->src_addr == KJ_EVENT_SRC_ANY_REMOTE) &&
              (slot->src_addr != bus->local_addr));

    return topic_ok && id_ok && src_ok;
}

static kj_ret_t queue_slot(kj_event_bus_t *bus, const kj_event_slot_t *slot, uint32_t timeout_ticks)
{
    if (kj_queue_enqueue(&bus->queue, slot, timeout_ticks) != KJ_OK)
    {
        return KJ_ERR_NO_MEM;
    }

    return KJ_OK;
}

/*
 * 丢弃队列中尚未处理的事件。引用模式的事件仍然调用 release，避免重新
 * 初始化时丢失调用方已经移交所有权的数据。
 */
static void drain_queue(kj_event_bus_t *bus)
{
    kj_event_slot_t slot;

    while (kj_queue_dequeue(&bus->queue, &slot, KJ_EVENT_NO_WAIT) == KJ_OK)
    {
        if ((slot.is_ref != 0u) && (slot.data.ref.release != NULL))
        {
            slot.data.ref.release(slot.data.ref.ptr, slot.size, slot.data.ref.release_ctx);
        }
    }
}

kj_ret_t kj_event_init(kj_event_bus_t *bus, uint8_t local_addr)
{
    if (bus == NULL)
    {
        return KJ_ERR_NULL;
    }

#if KJ_EVENT_CONFIG_SUPPORT_REMOTE
    /*
     * 打开跨板时，0 保留给“本机”语义（KJ_EVENT_SRC_LOCAL），0xFE/0xFF 是
     * 通配符，都不能作为真实板地址。参数非法时保持实例原状。
     */
    if ((local_addr == KJ_EVENT_SRC_LOCAL) ||
        (local_addr == KJ_EVENT_SRC_ANY_REMOTE) ||
        (local_addr == KJ_EVENT_SRC_ANY))
    {
        return KJ_ERR_INVALID_ADDR;
    }
#endif

    if (bus->initialized == 1u)
    {
        drain_queue(bus);
    }

    /* 初始化失败或未完成时禁止其它接口使用该实例。 */
    bus->initialized = 0u;

#if KJ_EVENT_CONFIG_SUPPORT_REMOTE
    bus->local_addr = local_addr;
    bus->remote_send = NULL;
    bus->remote_send_ctx = NULL;
#else
    (void)local_addr;
    bus->local_addr = KJ_EVENT_SRC_LOCAL;
#endif

    memset(bus->subscribers, 0, sizeof(bus->subscribers));

#if KJ_EVENT_CONFIG_ENABLE_TOPIC_NAME
    bus->topic_names = NULL;
    bus->topic_name_count = 0u;
#endif

    if (kj_queue_init(&bus->queue,
                      (uint32_t)sizeof(kj_event_slot_t),
                      (uint32_t)KJ_EVENT_CONFIG_QUEUE_ITEM_MAX,
                      bus->queue_mem.bytes) != KJ_OK)
    {
        return KJ_ERR_INTERNAL;
    }

    bus->initialized = 1u;

    return KJ_OK;
}

kj_ret_t kj_event_subscribe(kj_event_bus_t *bus,
                            uint8_t src_addr,
                            kj_event_topic_t topic,
                            int8_t evt_id,
                            kj_event_handler_t handler,
                            void *user_ctx)
{
    kj_ret_t ret;
    kj_event_subscriber_t *entry;

    if (!bus_is_ready(bus))
    {
        return (bus == NULL) ? KJ_ERR_NULL : KJ_ERR_INVALID_STATE;
    }

    ret = check_subscribe_args(src_addr, topic, evt_id, handler);
    if (ret != KJ_OK)
    {
        return ret;
    }

    KJ_EVENT_CONFIG_LOCK(bus);

    if (subscriber_is_duplicated(bus->subscribers, src_addr, topic, evt_id, handler, user_ctx))
    {
        ret = KJ_ERR_ALREADY_EXISTS;
    }
    else
    {
        entry = subscriber_find_free(bus);
        if (entry == NULL)
        {
            ret = KJ_ERR_NO_MEM;
        }
        else
        {
            entry->handler = handler;
            entry->user_ctx = user_ctx;
            entry->topic = topic;
            entry->src_addr = src_addr;
            entry->evt_id = evt_id;
            entry->kind = KJ_EVENT_SUBSCRIBER_KIND_LOCAL;
            entry->remote_addr = 0u;
            ret = KJ_OK;
        }
    }

    KJ_EVENT_CONFIG_UNLOCK(bus);

    return ret;
}

kj_ret_t kj_event_unsubscribe(kj_event_bus_t *bus,
                              uint8_t src_addr,
                              kj_event_topic_t topic,
                              int8_t evt_id,
                              kj_event_handler_t handler,
                              void *user_ctx)
{
    kj_ret_t ret;
    uint32_t i;

    if (!bus_is_ready(bus))
    {
        return (bus == NULL) ? KJ_ERR_NULL : KJ_ERR_INVALID_STATE;
    }

    ret = check_subscribe_args(src_addr, topic, evt_id, handler);
    if (ret != KJ_OK)
    {
        return ret;
    }

    ret = KJ_ERR_NOT_FOUND;

    KJ_EVENT_CONFIG_LOCK(bus);

    for (i = 0u; i < (uint32_t)KJ_EVENT_CONFIG_SUBSCRIBER_MAX; ++i)
    {
        kj_event_subscriber_t *entry = &bus->subscribers[i];

        if ((entry->handler == handler) && (entry->src_addr == src_addr) &&
            (entry->topic == topic) && (entry->evt_id == evt_id) &&
            (entry->user_ctx == user_ctx))
        {
            memset(entry, 0, sizeof(*entry));
            ret = KJ_OK;
            break;
        }
    }

    KJ_EVENT_CONFIG_UNLOCK(bus);

    return ret;
}

kj_ret_t kj_event_post(kj_event_bus_t *bus,
                       kj_event_topic_t topic,
                       int8_t evt_id,
                       const void *data,
                       uint32_t size,
                       uint32_t timeout_ticks)
{
    kj_event_slot_t slot;
    kj_ret_t ret;

    if (!bus_is_ready(bus))
    {
        return (bus == NULL) ? KJ_ERR_NULL : KJ_ERR_INVALID_STATE;
    }

    ret = check_publish_topic(topic);
    if (ret != KJ_OK)
    {
        return ret;
    }

    if ((size > 0u) && (data == NULL))
    {
        return KJ_ERR_NULL;
    }

    if (size > (uint32_t)sizeof(void *))
    {
        return KJ_ERR_DATA_SIZE;
    }

    memset(&slot, 0, sizeof(slot));
    slot.size = size;
    slot.topic = topic;
    slot.src_addr = bus->local_addr;
    slot.evt_id = evt_id;
    slot.is_ref = 0u;

    if (size > 0u)
    {
        memcpy(&slot.data.word, data, (size_t)size);
    }

    return queue_slot(bus, &slot, timeout_ticks);
}

kj_ret_t kj_event_post_ref(kj_event_bus_t *bus,
                           kj_event_topic_t topic,
                           int8_t evt_id,
                           void *data,
                           uint32_t size,
                           kj_event_release_fn_t release,
                           void *release_ctx,
                           uint32_t timeout_ticks)
{
    kj_event_slot_t slot;
    kj_ret_t ret;

    if (!bus_is_ready(bus))
    {
        return (bus == NULL) ? KJ_ERR_NULL : KJ_ERR_INVALID_STATE;
    }

    ret = check_publish_topic(topic);
    if (ret != KJ_OK)
    {
        return ret;
    }

    if ((size > 0u) && (data == NULL))
    {
        return KJ_ERR_NULL;
    }

    memset(&slot, 0, sizeof(slot));
    slot.size = size;
    slot.topic = topic;
    slot.src_addr = bus->local_addr;
    slot.evt_id = evt_id;
    slot.is_ref = 1u;
    slot.data.ref.ptr = data;
    slot.data.ref.release = release;
    slot.data.ref.release_ctx = release_ctx;

    return queue_slot(bus, &slot, timeout_ticks);
}

bool kj_event_process(kj_event_bus_t *bus, uint32_t timeout_ticks)
{
    kj_event_slot_t slot;
    kj_event_subscriber_t matched[KJ_EVENT_CONFIG_SUBSCRIBER_MAX];
    uint32_t matched_count = 0u;
    uint32_t i;
    const void *data;

    if (!bus_is_ready(bus))
    {
        return false;
    }

    if (kj_queue_dequeue(&bus->queue, &slot, timeout_ticks) != KJ_OK)
    {
        return false;
    }

    if (slot.size == 0u)
    {
        data = NULL;
    }
    else if (slot.is_ref != 0u)
    {
        data = slot.data.ref.ptr;
    }
    else
    {
        data = &slot.data.word;
    }

    /*
     * 在锁内只做匹配和复制，回调在锁外执行。这样回调里可以安全地发布事件、
     * 订阅或退订，也为后续在锁内做更多检查留出空间。
     */
    KJ_EVENT_CONFIG_LOCK(bus);
    for (i = 0u; i < (uint32_t)KJ_EVENT_CONFIG_SUBSCRIBER_MAX; ++i)
    {
        if ((bus->subscribers[i].handler != NULL) &&
            subscriber_matches(bus, &bus->subscribers[i], &slot))
        {
            matched[matched_count] = bus->subscribers[i];
            matched_count++;
        }
    }
    KJ_EVENT_CONFIG_UNLOCK(bus);

    for (i = 0u; i < matched_count; ++i)
    {
        matched[i].handler(bus,
                           slot.src_addr,
                           slot.topic,
                           slot.evt_id,
                           data,
                           slot.size,
                           matched[i].user_ctx);
    }

    if ((slot.is_ref != 0u) && (slot.data.ref.release != NULL))
    {
        slot.data.ref.release(slot.data.ref.ptr, slot.size, slot.data.ref.release_ctx);
    }

    return true;
}

#if KJ_EVENT_CONFIG_SUPPORT_REMOTE

/*
 * 远端转发订阅的回调。user_ctx 存放目标板地址，以整数形式保存，避免为每个
 * 订阅项再分配一块上下文内存。只在 16/32/64 位平坦地址空间的平台上使用。
 */
static void remote_forward_handler(kj_event_bus_t *bus,
                                   uint8_t src_addr,
                                   kj_event_topic_t topic,
                                   int8_t evt_id,
                                   const void *data,
                                   uint32_t size,
                                   void *user_ctx)
{
    uint8_t header[KJ_EVENT_WIRE_HEADER_SIZE];
    uint8_t remote_addr = (uint8_t)(uintptr_t)user_ctx;

    /* 只转发本机产生的事件，防止板间循环。 */
    if (src_addr != bus->local_addr)
    {
        return;
    }

    if (bus->remote_send == NULL)
    {
        return;
    }

    /* 线格式的数据长度只有 16 位。 */
    if (size > (uint32_t)UINT16_MAX)
    {
        return;
    }

    header[0] = (uint8_t)evt_id;
    header[1] = (uint8_t)(topic & 0xFFu);
    header[2] = (uint8_t)(topic >> 8);
    header[3] = (uint8_t)(size & 0xFFu);
    header[4] = (uint8_t)(size >> 8);

    (void)bus->remote_send(remote_addr,
                             header,
                             (uint32_t)KJ_EVENT_WIRE_HEADER_SIZE,
                             data,
                             size,
                             bus->remote_send_ctx);
}

kj_ret_t kj_event_remote_send_set(kj_event_bus_t *bus,
                                  kj_event_remote_send_fn_t send,
                                  void *user_ctx)
{
    if (!bus_is_ready(bus))
    {
        return (bus == NULL) ? KJ_ERR_NULL : KJ_ERR_INVALID_STATE;
    }

    bus->remote_send = send;
    bus->remote_send_ctx = (send != NULL) ? user_ctx : NULL;

    return KJ_OK;
}

kj_ret_t kj_event_subscribe_remote(kj_event_bus_t *bus,
                                   uint8_t remote_addr,
                                   kj_event_topic_t topic,
                                   int8_t evt_id)
{
    kj_event_subscriber_t *entry;
    uint32_t i;
    kj_ret_t ret;

    if (!bus_is_ready(bus))
    {
        return (bus == NULL) ? KJ_ERR_NULL : KJ_ERR_INVALID_STATE;
    }

    if ((remote_addr == KJ_EVENT_SRC_LOCAL) || (remote_addr == KJ_EVENT_SRC_ANY) ||
        (remote_addr == KJ_EVENT_SRC_ANY_REMOTE) || (remote_addr == bus->local_addr))
    {
        return KJ_ERR_INVALID_ADDR;
    }

    if (topic == KJ_EVENT_TOPIC_NONE)
    {
        return KJ_ERR_INVALID_PARAM;
    }

    if ((topic == KJ_EVENT_TOPIC_ANY) && (evt_id != KJ_EVENT_ID_ANY))
    {
        return KJ_ERR_FORBIDDEN;
    }

    ret = KJ_OK;

    KJ_EVENT_CONFIG_LOCK(bus);

    for (i = 0u; i < (uint32_t)KJ_EVENT_CONFIG_SUBSCRIBER_MAX; ++i)
    {
        entry = &bus->subscribers[i];

        if ((entry->handler == remote_forward_handler) &&
            (entry->kind == KJ_EVENT_SUBSCRIBER_KIND_REMOTE) &&
            (entry->remote_addr == remote_addr) && (entry->topic == topic) &&
            (entry->evt_id == evt_id))
        {
            ret = KJ_ERR_ALREADY_EXISTS;
            break;
        }
    }

    if (ret == KJ_OK)
    {
        entry = subscriber_find_free(bus);
        if (entry == NULL)
        {
            ret = KJ_ERR_NO_MEM;
        }
        else
        {
            entry->handler = remote_forward_handler;
            /* 来源过滤设为本地地址：只匹配本机事件，不转发外部事件。 */
            entry->src_addr = bus->local_addr;
            entry->topic = topic;
            entry->evt_id = evt_id;
            entry->kind = KJ_EVENT_SUBSCRIBER_KIND_REMOTE;
            entry->remote_addr = remote_addr;
            /* NOLINTNEXTLINE(performance-no-int-to-ptr): user_ctx 按约定保存地址值。 */
            entry->user_ctx = (void *)(uintptr_t)remote_addr;
        }
    }

    KJ_EVENT_CONFIG_UNLOCK(bus);

    return ret;
}

kj_ret_t kj_event_unsubscribe_remote(kj_event_bus_t *bus,
                                     uint8_t remote_addr,
                                     kj_event_topic_t topic,
                                     int8_t evt_id)
{
    uint32_t i;
    kj_ret_t ret;

    if (!bus_is_ready(bus))
    {
        return (bus == NULL) ? KJ_ERR_NULL : KJ_ERR_INVALID_STATE;
    }

    if (topic == KJ_EVENT_TOPIC_NONE)
    {
        return KJ_ERR_INVALID_PARAM;
    }

    ret = KJ_ERR_NOT_FOUND;

    KJ_EVENT_CONFIG_LOCK(bus);

    for (i = 0u; i < (uint32_t)KJ_EVENT_CONFIG_SUBSCRIBER_MAX; ++i)
    {
        kj_event_subscriber_t *entry = &bus->subscribers[i];

        if ((entry->handler == remote_forward_handler) &&
            (entry->kind == KJ_EVENT_SUBSCRIBER_KIND_REMOTE) &&
            (entry->remote_addr == remote_addr) && (entry->topic == topic) &&
            (entry->evt_id == evt_id))
        {
            memset(entry, 0, sizeof(*entry));
            ret = KJ_OK;
            break;
        }
    }

    KJ_EVENT_CONFIG_UNLOCK(bus);

    return ret;
}

kj_ret_t kj_event_remote_rx(kj_event_bus_t *bus,
                            uint8_t src_addr,
                            void *frame,
                            uint32_t frame_size,
                            kj_event_release_fn_t release,
                            void *release_ctx)
{
    const uint8_t *bytes = (const uint8_t *)frame;
    kj_event_slot_t slot;
    uint32_t data_size;

    if (!bus_is_ready(bus))
    {
        return (bus == NULL) ? KJ_ERR_NULL : KJ_ERR_INVALID_STATE;
    }

    if (frame == NULL)
    {
        return KJ_ERR_NULL;
    }

    if ((src_addr == KJ_EVENT_SRC_LOCAL) || (src_addr == KJ_EVENT_SRC_ANY) ||
        (src_addr == KJ_EVENT_SRC_ANY_REMOTE) || (src_addr == bus->local_addr))
    {
        return KJ_ERR_INVALID_ADDR;
    }

    if (frame_size < (uint32_t)KJ_EVENT_WIRE_HEADER_SIZE)
    {
        return KJ_ERR_INVALID_LENGTH;
    }

    data_size = (uint32_t)bytes[3] | ((uint32_t)bytes[4] << 8);
    if ((frame_size - (uint32_t)KJ_EVENT_WIRE_HEADER_SIZE) != data_size)
    {
        return KJ_ERR_INVALID_LENGTH;
    }

    memset(&slot, 0, sizeof(slot));
    slot.size = data_size;
    slot.topic = (kj_event_topic_t)((uint16_t)bytes[1] | ((uint16_t)bytes[2] << 8));
    slot.src_addr = src_addr;
    slot.evt_id = (int8_t)bytes[0];
    slot.is_ref = 1u;

    if ((slot.topic == KJ_EVENT_TOPIC_NONE) || (slot.topic == KJ_EVENT_TOPIC_ANY))
    {
        return KJ_ERR_INVALID_DATA;
    }

    slot.data.ref.ptr = (uint8_t *)frame + KJ_EVENT_WIRE_HEADER_SIZE;
    slot.data.ref.release = release;
    slot.data.ref.release_ctx = release_ctx;

    return queue_slot(bus, &slot, KJ_EVENT_NO_WAIT);
}

#endif /* KJ_EVENT_CONFIG_SUPPORT_REMOTE */

#if KJ_EVENT_CONFIG_ENABLE_TOPIC_NAME

kj_ret_t kj_event_topic_names_set(kj_event_bus_t *bus,
                                  const kj_event_topic_name_t *table,
                                  uint32_t count)
{
    if (!bus_is_ready(bus))
    {
        return (bus == NULL) ? KJ_ERR_NULL : KJ_ERR_INVALID_STATE;
    }

    if ((count > 0u) && (table == NULL))
    {
        return KJ_ERR_NULL;
    }

    bus->topic_names = table;
    bus->topic_name_count = count;

    return KJ_OK;
}

const char *kj_event_topic_name(const kj_event_bus_t *bus, kj_event_topic_t topic)
{
    uint32_t i;

    if (!bus_is_ready(bus))
    {
        return NULL;
    }

    for (i = 0u; i < bus->topic_name_count; ++i)
    {
        if (bus->topic_names[i].topic == topic)
        {
            return bus->topic_names[i].name;
        }
    }

    return NULL;
}

#endif /* KJ_EVENT_CONFIG_ENABLE_TOPIC_NAME */
