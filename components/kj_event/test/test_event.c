#include "unity.h"
#include "kj_event.h"

#include <string.h>

#define TEST_TOPIC_A ((kj_event_topic_t)0x0100u)
#define TEST_TOPIC_B ((kj_event_topic_t)0x0101u)
#define TEST_ID_0    ((int8_t)0)
#define TEST_ID_1    ((int8_t)1)
#define TEST_ID_2    ((int8_t)2)

typedef struct
{
    int calls;
    kj_event_bus_t *bus;
    uint8_t src_addr;
    kj_event_topic_t topic;
    int8_t evt_id;
    uint32_t size;
    const void *data_ptr;
    uint8_t data[16];
    void *user_ctx;
} call_record_t;

static kj_event_bus_t m_bus;
static call_record_t m_record;

static int m_handler_a_calls;
static int m_handler_b_calls;

static int m_release_calls;
static void *m_release_data;
static uint32_t m_release_size;
static void *m_release_ctx;

static char m_order[8];
static uint32_t m_order_count;

static void reset_records(void)
{
    memset(&m_record, 0, sizeof(m_record));
    m_handler_a_calls = 0;
    m_handler_b_calls = 0;
    m_release_calls = 0;
    m_release_data = NULL;
    m_release_size = 0u;
    m_release_ctx = NULL;
    memset(m_order, 0, sizeof(m_order));
    m_order_count = 0u;
}

static void record_handler(kj_event_bus_t *bus,
                           uint8_t src_addr,
                           kj_event_topic_t topic,
                           int8_t evt_id,
                           const void *data,
                           uint32_t size,
                           void *user_ctx)
{
    m_record.calls++;
    m_record.bus = bus;
    m_record.src_addr = src_addr;
    m_record.topic = topic;
    m_record.evt_id = evt_id;
    m_record.size = size;
    m_record.data_ptr = data;
    m_record.user_ctx = user_ctx;

    if ((size > 0u) && (size <= (uint32_t)sizeof(m_record.data)))
    {
        memcpy(m_record.data, data, (size_t)size);
    }
}

static void handler_a(kj_event_bus_t *bus,
                      uint8_t src_addr,
                      kj_event_topic_t topic,
                      int8_t evt_id,
                      const void *data,
                      uint32_t size,
                      void *user_ctx)
{
    (void)bus;
    (void)src_addr;
    (void)topic;
    (void)evt_id;
    (void)data;
    (void)size;
    (void)user_ctx;

    m_handler_a_calls++;
    m_order[m_order_count++] = 'A';
}

static void handler_b(kj_event_bus_t *bus,
                      uint8_t src_addr,
                      kj_event_topic_t topic,
                      int8_t evt_id,
                      const void *data,
                      uint32_t size,
                      void *user_ctx)
{
    (void)bus;
    (void)src_addr;
    (void)topic;
    (void)evt_id;
    (void)data;
    (void)size;
    (void)user_ctx;

    m_handler_b_calls++;
    m_order[m_order_count++] = 'B';
}

static void on_release(void *data, uint32_t size, void *user_ctx)
{
    m_release_calls++;
    m_release_data = data;
    m_release_size = size;
    m_release_ctx = user_ctx;
    m_order[m_order_count++] = 'R';
}

static void init_default(void)
{
    memset(&m_bus, 0, sizeof(m_bus));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_event_init(&m_bus, 0u));
}

void setUp(void)
{
    reset_records();
    init_default();
}

void tearDown(void)
{
}

static void test_init_rejects_null(void)
{
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL, kj_event_init(NULL, 0u));
}

static void test_init_ignores_local_addr_when_remote_disabled(void)
{
    kj_event_bus_t bus;

    memset(&bus, 0, sizeof(bus));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_event_init(&bus, 7u));
    TEST_ASSERT_EQUAL_UINT8(0u, bus.local_addr);
}

static void test_operations_before_init_fail(void)
{
    kj_event_bus_t bus;
    uint32_t value = 0u;

    memset(&bus, 0, sizeof(bus));

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_STATE,
        kj_event_subscribe(&bus, 0u, TEST_TOPIC_A, TEST_ID_0, record_handler, NULL));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_STATE,
        kj_event_unsubscribe(&bus, 0u, TEST_TOPIC_A, TEST_ID_0, record_handler, NULL));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_STATE,
        kj_event_post(&bus, TEST_TOPIC_A, TEST_ID_0, &value, sizeof(value), KJ_EVENT_NO_WAIT));
    TEST_ASSERT_FALSE(kj_event_process(&bus, KJ_EVENT_NO_WAIT));
}

static void test_null_event_is_rejected(void)
{
    uint32_t value = 0u;

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL,
        kj_event_subscribe(NULL, 0u, TEST_TOPIC_A, TEST_ID_0, record_handler, NULL));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL,
        kj_event_post(NULL, TEST_TOPIC_A, TEST_ID_0, &value, sizeof(value), KJ_EVENT_NO_WAIT));
    TEST_ASSERT_FALSE(kj_event_process(NULL, KJ_EVENT_NO_WAIT));
}

static void test_subscribe_rejects_null_handler(void)
{
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL,
        kj_event_subscribe(&m_bus, 0u, TEST_TOPIC_A, TEST_ID_0, NULL, NULL));
}

static void test_post_inline_value_is_delivered(void)
{
    uint32_t value = 0x12345678u;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_subscribe(&m_bus, 0u, TEST_TOPIC_A, TEST_ID_0, record_handler, (void *)0x55u));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_post(&m_bus, TEST_TOPIC_A, TEST_ID_0, &value, sizeof(value), KJ_EVENT_NO_WAIT));

    TEST_ASSERT_TRUE(kj_event_process(&m_bus, KJ_EVENT_NO_WAIT));

    TEST_ASSERT_EQUAL_INT(1, m_record.calls);
    TEST_ASSERT_EQUAL_PTR(&m_bus, m_record.bus);
    TEST_ASSERT_EQUAL_UINT8(0u, m_record.src_addr);
    TEST_ASSERT_EQUAL_UINT16(TEST_TOPIC_A, m_record.topic);
    TEST_ASSERT_EQUAL_INT8(TEST_ID_0, m_record.evt_id);
    TEST_ASSERT_EQUAL_UINT32(sizeof(value), m_record.size);
    TEST_ASSERT_EQUAL_MEMORY(&value, m_record.data, sizeof(value));
    TEST_ASSERT_EQUAL_PTR((void *)0x55u, m_record.user_ctx);
}

static void test_post_zero_length_data(void)
{
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_subscribe(&m_bus, 0u, TEST_TOPIC_A, TEST_ID_0, record_handler, NULL));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_post(&m_bus, TEST_TOPIC_A, TEST_ID_0, NULL, 0u, KJ_EVENT_NO_WAIT));

    TEST_ASSERT_TRUE(kj_event_process(&m_bus, KJ_EVENT_NO_WAIT));
    TEST_ASSERT_EQUAL_INT(1, m_record.calls);
    TEST_ASSERT_EQUAL_UINT32(0u, m_record.size);
}

static void test_post_rejects_bad_arguments(void)
{
    uint32_t value = 0u;

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_PARAM,
        kj_event_post(&m_bus, KJ_EVENT_TOPIC_NONE, TEST_ID_0, &value, sizeof(value), KJ_EVENT_NO_WAIT));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_FORBIDDEN,
        kj_event_post(&m_bus, KJ_EVENT_TOPIC_ANY, TEST_ID_0, &value, sizeof(value), KJ_EVENT_NO_WAIT));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL,
        kj_event_post(&m_bus, TEST_TOPIC_A, TEST_ID_0, NULL, sizeof(value), KJ_EVENT_NO_WAIT));

    TEST_ASSERT_FALSE(kj_event_process(&m_bus, KJ_EVENT_NO_WAIT));
}

static void test_post_rejects_data_larger_than_inline(void)
{
    uint8_t buffer[sizeof(void *) + 1u] = { 0 };

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_DATA_SIZE,
        kj_event_post(&m_bus,
                      TEST_TOPIC_A,
                      TEST_ID_0,
                      buffer,
                      (uint32_t)sizeof(buffer),
                      KJ_EVENT_NO_WAIT));

    /* 不应残留任何事件。 */
    TEST_ASSERT_FALSE(kj_event_process(&m_bus, KJ_EVENT_NO_WAIT));

    /* 用引用模式则允许。 */
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_post_ref(&m_bus,
                          TEST_TOPIC_A,
                          TEST_ID_0,
                          buffer,
                          (uint32_t)sizeof(buffer),
                          NULL,
                          NULL,
                          KJ_EVENT_NO_WAIT));
}

static void test_queue_full_returns_no_mem(void)
{
    uint32_t value = 0u;
    uint32_t i;

    for (i = 0u; i < (uint32_t)KJ_EVENT_CONFIG_QUEUE_ITEM_MAX; ++i)
    {
        TEST_ASSERT_EQUAL_UINT32(KJ_OK,
            kj_event_post(&m_bus, TEST_TOPIC_A, TEST_ID_0, &value, sizeof(value), KJ_EVENT_NO_WAIT));
    }

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NO_MEM,
        kj_event_post(&m_bus, TEST_TOPIC_A, TEST_ID_0, &value, sizeof(value), KJ_EVENT_NO_WAIT));
}

static void test_any_topic_and_any_id_matches_everything(void)
{
    uint32_t value = 1u;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_subscribe(&m_bus,
                           KJ_EVENT_SRC_ANY,
                           KJ_EVENT_TOPIC_ANY,
                           KJ_EVENT_ID_ANY,
                           record_handler,
                           NULL));

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_post(&m_bus, TEST_TOPIC_B, TEST_ID_2, &value, sizeof(value), KJ_EVENT_NO_WAIT));
    TEST_ASSERT_TRUE(kj_event_process(&m_bus, KJ_EVENT_NO_WAIT));

    TEST_ASSERT_EQUAL_INT(1, m_record.calls);
    TEST_ASSERT_EQUAL_UINT16(TEST_TOPIC_B, m_record.topic);
    TEST_ASSERT_EQUAL_INT8(TEST_ID_2, m_record.evt_id);
}

static void test_any_topic_requires_any_id(void)
{
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_FORBIDDEN,
        kj_event_subscribe(&m_bus,
                           0u,
                           KJ_EVENT_TOPIC_ANY,
                           TEST_ID_0,
                           record_handler,
                           NULL));
}

static void test_any_id_matches_only_its_topic(void)
{
    uint32_t value = 0u;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_subscribe(&m_bus, 0u, TEST_TOPIC_A, KJ_EVENT_ID_ANY, record_handler, NULL));

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_post(&m_bus, TEST_TOPIC_B, TEST_ID_0, &value, sizeof(value), KJ_EVENT_NO_WAIT));
    TEST_ASSERT_TRUE(kj_event_process(&m_bus, KJ_EVENT_NO_WAIT));
    TEST_ASSERT_EQUAL_INT(0, m_record.calls);

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_post(&m_bus, TEST_TOPIC_A, TEST_ID_1, &value, sizeof(value), KJ_EVENT_NO_WAIT));
    TEST_ASSERT_TRUE(kj_event_process(&m_bus, KJ_EVENT_NO_WAIT));
    TEST_ASSERT_EQUAL_INT(1, m_record.calls);
    TEST_ASSERT_EQUAL_INT8(TEST_ID_1, m_record.evt_id);
}

static void test_duplicate_subscribe_is_rejected(void)
{
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_subscribe(&m_bus, 0u, TEST_TOPIC_A, TEST_ID_0, record_handler, (void *)0x1u));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_ALREADY_EXISTS,
        kj_event_subscribe(&m_bus, 0u, TEST_TOPIC_A, TEST_ID_0, record_handler, (void *)0x1u));

    /* 相同回调但不同上下文不算重复。 */
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_subscribe(&m_bus, 0u, TEST_TOPIC_A, TEST_ID_0, record_handler, (void *)0x2u));
}

static void test_subscriber_table_full(void)
{
    uint32_t i;

    for (i = 0u; i < (uint32_t)KJ_EVENT_CONFIG_SUBSCRIBER_MAX; ++i)
    {
        TEST_ASSERT_EQUAL_UINT32(KJ_OK,
            kj_event_subscribe(&m_bus,
                               0u,
                               TEST_TOPIC_A,
                               TEST_ID_0,
                               record_handler,
                               (void *)(uintptr_t)(i + 1u)));
    }

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NO_MEM,
        kj_event_subscribe(&m_bus,
                           0u,
                           TEST_TOPIC_A,
                           TEST_ID_0,
                           record_handler,
                           (void *)(uintptr_t)(KJ_EVENT_CONFIG_SUBSCRIBER_MAX + 1u)));
}

static void test_source_address_must_be_local_without_remote(void)
{
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_ADDR,
        kj_event_subscribe(&m_bus, 3u, TEST_TOPIC_A, TEST_ID_0, record_handler, NULL));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_ADDR,
        kj_event_subscribe(&m_bus,
                           KJ_EVENT_SRC_ANY_REMOTE,
                           TEST_TOPIC_A,
                           TEST_ID_0,
                           record_handler,
                           NULL));
}

static void test_unsubscribe(void)
{
    uint32_t value = 0u;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_subscribe(&m_bus, 0u, TEST_TOPIC_A, TEST_ID_0, record_handler, (void *)0x1u));

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NOT_FOUND,
        kj_event_unsubscribe(&m_bus, 0u, TEST_TOPIC_A, TEST_ID_0, record_handler, (void *)0x2u));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_unsubscribe(&m_bus, 0u, TEST_TOPIC_A, TEST_ID_0, record_handler, (void *)0x1u));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NOT_FOUND,
        kj_event_unsubscribe(&m_bus, 0u, TEST_TOPIC_A, TEST_ID_0, record_handler, (void *)0x1u));

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_post(&m_bus, TEST_TOPIC_A, TEST_ID_0, &value, sizeof(value), KJ_EVENT_NO_WAIT));
    TEST_ASSERT_TRUE(kj_event_process(&m_bus, KJ_EVENT_NO_WAIT));
    TEST_ASSERT_EQUAL_INT(0, m_record.calls);
}

static void test_event_without_subscriber_is_consumed(void)
{
    uint32_t value = 0u;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_subscribe(&m_bus, 0u, TEST_TOPIC_B, TEST_ID_0, record_handler, NULL));

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_post(&m_bus, TEST_TOPIC_A, TEST_ID_0, &value, sizeof(value), KJ_EVENT_NO_WAIT));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_post(&m_bus, TEST_TOPIC_B, TEST_ID_0, &value, sizeof(value), KJ_EVENT_NO_WAIT));

    TEST_ASSERT_TRUE(kj_event_process(&m_bus, KJ_EVENT_NO_WAIT));
    TEST_ASSERT_EQUAL_INT(0, m_record.calls);
    TEST_ASSERT_TRUE(kj_event_process(&m_bus, KJ_EVENT_NO_WAIT));
    TEST_ASSERT_EQUAL_INT(1, m_record.calls);
    TEST_ASSERT_FALSE(kj_event_process(&m_bus, KJ_EVENT_NO_WAIT));
}

static void test_post_ref_delivers_pointer_and_releases_after_dispatch(void)
{
    uint8_t buffer[32];
    uint32_t i;

    for (i = 0u; i < (uint32_t)sizeof(buffer); ++i)
    {
        buffer[i] = (uint8_t)i;
    }

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_subscribe(&m_bus, 0u, TEST_TOPIC_A, TEST_ID_0, record_handler, NULL));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_post_ref(&m_bus,
                          TEST_TOPIC_A,
                          TEST_ID_0,
                          buffer,
                          (uint32_t)sizeof(buffer),
                          on_release,
                          (void *)0x77u,
                          KJ_EVENT_NO_WAIT));

    TEST_ASSERT_EQUAL_INT(0, m_release_calls);

    TEST_ASSERT_TRUE(kj_event_process(&m_bus, KJ_EVENT_NO_WAIT));

    TEST_ASSERT_EQUAL_INT(1, m_record.calls);
    TEST_ASSERT_EQUAL_UINT32(sizeof(buffer), m_record.size);
    TEST_ASSERT_EQUAL_PTR(buffer, m_record.data_ptr);
    TEST_ASSERT_EQUAL_INT(1, m_release_calls);
    TEST_ASSERT_EQUAL_PTR(buffer, m_release_data);
    TEST_ASSERT_EQUAL_UINT32(sizeof(buffer), m_release_size);
    TEST_ASSERT_EQUAL_PTR((void *)0x77u, m_release_ctx);
}

static void test_release_runs_after_all_handlers(void)
{
    uint8_t buffer[8] = { 1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u };

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_subscribe(&m_bus, 0u, TEST_TOPIC_A, TEST_ID_0, handler_a, NULL));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_subscribe(&m_bus, 0u, TEST_TOPIC_A, TEST_ID_0, handler_b, NULL));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_post_ref(&m_bus,
                          TEST_TOPIC_A,
                          TEST_ID_0,
                          buffer,
                          (uint32_t)sizeof(buffer),
                          on_release,
                          NULL,
                          KJ_EVENT_NO_WAIT));

    TEST_ASSERT_TRUE(kj_event_process(&m_bus, KJ_EVENT_NO_WAIT));

    TEST_ASSERT_EQUAL_INT(1, m_handler_a_calls);
    TEST_ASSERT_EQUAL_INT(1, m_handler_b_calls);
    TEST_ASSERT_EQUAL_INT(1, m_release_calls);
    TEST_ASSERT_EQUAL_UINT32(3u, m_order_count);
    TEST_ASSERT_EQUAL_CHAR('A', m_order[0]);
    TEST_ASSERT_EQUAL_CHAR('B', m_order[1]);
    TEST_ASSERT_EQUAL_CHAR('R', m_order[2]);
}

static void test_release_runs_even_without_subscriber(void)
{
    uint8_t buffer[8] = { 0 };

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_post_ref(&m_bus,
                          TEST_TOPIC_A,
                          TEST_ID_0,
                          buffer,
                          (uint32_t)sizeof(buffer),
                          on_release,
                          NULL,
                          KJ_EVENT_NO_WAIT));

    TEST_ASSERT_TRUE(kj_event_process(&m_bus, KJ_EVENT_NO_WAIT));
    TEST_ASSERT_EQUAL_INT(1, m_release_calls);
}

static void test_post_ref_queue_full_does_not_release(void)
{
    uint8_t buffer[8] = { 0 };
    uint32_t i;

    for (i = 0u; i < (uint32_t)KJ_EVENT_CONFIG_QUEUE_ITEM_MAX; ++i)
    {
        TEST_ASSERT_EQUAL_UINT32(KJ_OK,
            kj_event_post(&m_bus, TEST_TOPIC_A, TEST_ID_0, NULL, 0u, KJ_EVENT_NO_WAIT));
    }

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NO_MEM,
        kj_event_post_ref(&m_bus,
                          TEST_TOPIC_A,
                          TEST_ID_0,
                          buffer,
                          (uint32_t)sizeof(buffer),
                          on_release,
                          NULL,
                          KJ_EVENT_NO_WAIT));
    TEST_ASSERT_EQUAL_INT(0, m_release_calls);
}

static bool m_post_second;
static bool m_second_posted;

static void posting_handler(kj_event_bus_t *bus,
                            uint8_t src_addr,
                            kj_event_topic_t topic,
                            int8_t evt_id,
                            const void *data,
                            uint32_t size,
                            void *user_ctx)
{
    (void)src_addr;
    (void)data;
    (void)size;
    (void)user_ctx;

    m_handler_a_calls++;
    m_order[m_order_count++] = 'A';

    if ((topic == TEST_TOPIC_A) && (evt_id == TEST_ID_0) && (!m_second_posted) && m_post_second)
    {
        m_second_posted = true;
        (void)kj_event_post(bus, TEST_TOPIC_B, TEST_ID_1, NULL, 0u, KJ_EVENT_NO_WAIT);
    }
}

static void test_handler_can_post_from_callback(void)
{
    m_post_second = true;
    m_second_posted = false;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_subscribe(&m_bus, 0u, TEST_TOPIC_A, TEST_ID_0, posting_handler, NULL));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_subscribe(&m_bus, 0u, TEST_TOPIC_B, TEST_ID_1, handler_b, NULL));

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_post(&m_bus, TEST_TOPIC_A, TEST_ID_0, NULL, 0u, KJ_EVENT_NO_WAIT));

    TEST_ASSERT_TRUE(kj_event_process(&m_bus, KJ_EVENT_NO_WAIT));
    TEST_ASSERT_EQUAL_INT(1, m_handler_a_calls);
    TEST_ASSERT_EQUAL_INT(0, m_handler_b_calls);

    TEST_ASSERT_TRUE(kj_event_process(&m_bus, KJ_EVENT_NO_WAIT));
    TEST_ASSERT_EQUAL_INT(1, m_handler_b_calls);
}

static void subscribing_handler(kj_event_bus_t *bus,
                                uint8_t src_addr,
                                kj_event_topic_t topic,
                                int8_t evt_id,
                                const void *data,
                                uint32_t size,
                                void *user_ctx)
{
    (void)src_addr;
    (void)topic;
    (void)evt_id;
    (void)data;
    (void)size;
    (void)user_ctx;

    m_handler_a_calls++;
    m_order[m_order_count++] = 'A';
    (void)kj_event_subscribe(bus, 0u, TEST_TOPIC_B, TEST_ID_0, handler_b, NULL);
}

static void test_handler_can_subscribe_from_callback(void)
{
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_subscribe(&m_bus, 0u, TEST_TOPIC_A, TEST_ID_0, subscribing_handler, NULL));

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_post(&m_bus, TEST_TOPIC_A, TEST_ID_0, NULL, 0u, KJ_EVENT_NO_WAIT));
    TEST_ASSERT_TRUE(kj_event_process(&m_bus, KJ_EVENT_NO_WAIT));
    TEST_ASSERT_EQUAL_INT(1, m_handler_a_calls);
    TEST_ASSERT_EQUAL_INT(0, m_handler_b_calls);

    /* 新订阅从下一个事件开始生效。 */
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_post(&m_bus, TEST_TOPIC_B, TEST_ID_0, NULL, 0u, KJ_EVENT_NO_WAIT));
    TEST_ASSERT_TRUE(kj_event_process(&m_bus, KJ_EVENT_NO_WAIT));
    TEST_ASSERT_EQUAL_INT(1, m_handler_b_calls);
}

static void test_reinit_clears_subscribers_and_queue(void)
{
    uint32_t value = 0u;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_subscribe(&m_bus, 0u, TEST_TOPIC_A, TEST_ID_0, record_handler, NULL));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_post(&m_bus, TEST_TOPIC_A, TEST_ID_0, &value, sizeof(value), KJ_EVENT_NO_WAIT));

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_event_init(&m_bus, 0u));

    TEST_ASSERT_FALSE(kj_event_process(&m_bus, KJ_EVENT_NO_WAIT));

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_post(&m_bus, TEST_TOPIC_A, TEST_ID_0, &value, sizeof(value), KJ_EVENT_NO_WAIT));
    TEST_ASSERT_TRUE(kj_event_process(&m_bus, KJ_EVENT_NO_WAIT));
    TEST_ASSERT_EQUAL_INT(0, m_record.calls);
}

static void test_reinit_releases_pending_ref_events(void)
{
    uint8_t buffer[8] = { 0 };

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_post_ref(&m_bus,
                          TEST_TOPIC_A,
                          TEST_ID_0,
                          buffer,
                          (uint32_t)sizeof(buffer),
                          on_release,
                          (void *)0x31u,
                          KJ_EVENT_NO_WAIT));
    TEST_ASSERT_EQUAL_INT(0, m_release_calls);

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_event_init(&m_bus, 0u));

    TEST_ASSERT_EQUAL_INT(1, m_release_calls);
    TEST_ASSERT_EQUAL_PTR(buffer, m_release_data);
    TEST_ASSERT_EQUAL_UINT32(sizeof(buffer), m_release_size);
    TEST_ASSERT_EQUAL_PTR((void *)0x31u, m_release_ctx);
}

int main(void)
{
    UNITY_BEGIN();

    RUN_TEST(test_init_rejects_null);
    RUN_TEST(test_init_ignores_local_addr_when_remote_disabled);
    RUN_TEST(test_operations_before_init_fail);
    RUN_TEST(test_null_event_is_rejected);
    RUN_TEST(test_subscribe_rejects_null_handler);
    RUN_TEST(test_post_inline_value_is_delivered);
    RUN_TEST(test_post_zero_length_data);
    RUN_TEST(test_post_rejects_bad_arguments);
    RUN_TEST(test_post_rejects_data_larger_than_inline);
    RUN_TEST(test_queue_full_returns_no_mem);
    RUN_TEST(test_any_topic_and_any_id_matches_everything);
    RUN_TEST(test_any_topic_requires_any_id);
    RUN_TEST(test_any_id_matches_only_its_topic);
    RUN_TEST(test_duplicate_subscribe_is_rejected);
    RUN_TEST(test_subscriber_table_full);
    RUN_TEST(test_source_address_must_be_local_without_remote);
    RUN_TEST(test_unsubscribe);
    RUN_TEST(test_event_without_subscriber_is_consumed);
    RUN_TEST(test_post_ref_delivers_pointer_and_releases_after_dispatch);
    RUN_TEST(test_release_runs_after_all_handlers);
    RUN_TEST(test_release_runs_even_without_subscriber);
    RUN_TEST(test_post_ref_queue_full_does_not_release);
    RUN_TEST(test_handler_can_post_from_callback);
    RUN_TEST(test_handler_can_subscribe_from_callback);
    RUN_TEST(test_reinit_clears_subscribers_and_queue);
    RUN_TEST(test_reinit_releases_pending_ref_events);

    return UNITY_END();
}
