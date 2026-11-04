#include "unity.h"
#include "kj_event.h"

#include <string.h>

#define TEST_LOCAL_ADDR ((uint8_t)1u)
#define TEST_PEER_ADDR  ((uint8_t)2u)
#define TEST_OTHER_ADDR ((uint8_t)3u)

#define TEST_TOPIC_A ((kj_event_topic_t)0x0100u)
#define TEST_TOPIC_B ((kj_event_topic_t)0x0234u)
#define TEST_ID_0    ((int8_t)0)
#define TEST_ID_1    ((int8_t)1)

typedef struct
{
    int calls;
    uint8_t src_addr;
    kj_event_topic_t topic;
    int8_t evt_id;
    uint32_t size;
    const void *data_ptr;
    uint8_t data[32];
} call_record_t;

static kj_event_bus_t m_bus;
static call_record_t m_record;

static int m_send_calls;
static uint8_t m_send_dst;
static uint8_t m_send_header[8];
static uint32_t m_send_header_size;
static uint8_t m_send_data[64];
static uint32_t m_send_data_size;
static void *m_send_ctx;

static int m_release_calls;
static void *m_release_data;
static uint32_t m_release_size;
static void *m_release_ctx;

static uint8_t m_big_payload[70000];

static void reset_records(void)
{
    memset(&m_record, 0, sizeof(m_record));
    m_send_calls = 0;
    m_send_dst = 0u;
    memset(m_send_header, 0, sizeof(m_send_header));
    m_send_header_size = 0u;
    memset(m_send_data, 0, sizeof(m_send_data));
    m_send_data_size = 0u;
    m_send_ctx = NULL;
    m_release_calls = 0;
    m_release_data = NULL;
    m_release_size = 0u;
    m_release_ctx = NULL;
}

static kj_ret_t send_stub(uint8_t dst_addr,
                          const void *header,
                          uint32_t header_size,
                          const void *data,
                          uint32_t data_size,
                          void *user_ctx)
{
    m_send_calls++;
    m_send_dst = dst_addr;
    m_send_header_size = header_size;
    m_send_data_size = data_size;
    m_send_ctx = user_ctx;

    if (header_size <= sizeof(m_send_header))
    {
        memcpy(m_send_header, header, (size_t)header_size);
    }

    if ((data != NULL) && (data_size <= sizeof(m_send_data)))
    {
        memcpy(m_send_data, data, (size_t)data_size);
    }

    return KJ_OK;
}

static void record_handler(kj_event_bus_t *bus,
                           uint8_t src_addr,
                           kj_event_topic_t topic,
                           int8_t evt_id,
                           const void *data,
                           uint32_t size,
                           void *user_ctx)
{
    (void)bus;
    (void)user_ctx;

    m_record.calls++;
    m_record.src_addr = src_addr;
    m_record.topic = topic;
    m_record.evt_id = evt_id;
    m_record.size = size;
    m_record.data_ptr = data;

    if ((size > 0u) && (size <= (uint32_t)sizeof(m_record.data)))
    {
        memcpy(m_record.data, data, (size_t)size);
    }
}

static void on_release(void *data, uint32_t size, void *user_ctx)
{
    m_release_calls++;
    m_release_data = data;
    m_release_size = size;
    m_release_ctx = user_ctx;
}

static void init_bus(uint8_t local_addr)
{
    memset(&m_bus, 0, sizeof(m_bus));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_event_init(&m_bus, local_addr));
}

static uint32_t make_frame(uint8_t *frame,
                           int8_t evt_id,
                           kj_event_topic_t topic,
                           const void *data,
                           uint32_t size)
{
    frame[0] = (uint8_t)evt_id;
    frame[1] = (uint8_t)(topic & 0xFFu);
    frame[2] = (uint8_t)(topic >> 8);
    frame[3] = (uint8_t)(size & 0xFFu);
    frame[4] = (uint8_t)(size >> 8);

    if ((size > 0u) && (data != NULL))
    {
        memcpy(&frame[KJ_EVENT_WIRE_HEADER_SIZE], data, (size_t)size);
    }

    return (uint32_t)KJ_EVENT_WIRE_HEADER_SIZE + size;
}

void setUp(void)
{
    reset_records();
    init_bus(TEST_LOCAL_ADDR);
}

void tearDown(void)
{
}

static void test_init_rejects_wildcard_addresses(void)
{
    kj_event_bus_t bus;

    memset(&bus, 0, sizeof(bus));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_ADDR, kj_event_init(&bus, KJ_EVENT_SRC_ANY));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_ADDR, kj_event_init(&bus, KJ_EVENT_SRC_ANY_REMOTE));
}

static void test_init_accepts_real_addresses(void)
{
    kj_event_bus_t bus;

    /* 0 保留给“本机”语义，不能作为真实板地址。 */
    memset(&bus, 0, sizeof(bus));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_ADDR, kj_event_init(&bus, 0u));

    memset(&bus, 0, sizeof(bus));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_event_init(&bus, 1u));
    TEST_ASSERT_EQUAL_UINT8(1u, bus.local_addr);

    memset(&bus, 0, sizeof(bus));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_event_init(&bus, 0xFDu));
    TEST_ASSERT_EQUAL_UINT8(0xFDu, bus.local_addr);
}

static void test_subscribe_remote_forwards_local_event(void)
{
    uint32_t value = 0x11223344u;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_event_remote_send_set(&m_bus, send_stub, (void *)0x99u));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_subscribe_remote(&m_bus, TEST_PEER_ADDR, TEST_TOPIC_B, TEST_ID_1));

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_post(&m_bus, TEST_TOPIC_B, TEST_ID_1, &value, sizeof(value), KJ_EVENT_NO_WAIT));
    TEST_ASSERT_TRUE(kj_event_process(&m_bus, KJ_EVENT_NO_WAIT));

    TEST_ASSERT_EQUAL_INT(1, m_send_calls);
    TEST_ASSERT_EQUAL_UINT8(TEST_PEER_ADDR, m_send_dst);
    TEST_ASSERT_EQUAL_UINT32(KJ_EVENT_WIRE_HEADER_SIZE, m_send_header_size);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)TEST_ID_1, m_send_header[0]);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)(TEST_TOPIC_B & 0xFFu), m_send_header[1]);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)(TEST_TOPIC_B >> 8), m_send_header[2]);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)sizeof(value), m_send_header[3]);
    TEST_ASSERT_EQUAL_UINT8(0u, m_send_header[4]);
    TEST_ASSERT_EQUAL_UINT32(sizeof(value), m_send_data_size);
    TEST_ASSERT_EQUAL_MEMORY(&value, m_send_data, sizeof(value));
    TEST_ASSERT_EQUAL_PTR((void *)0x99u, m_send_ctx);
}

static void test_remote_subscription_does_not_forward_remote_events(void)
{
    uint8_t frame[16];
    uint8_t payload[4] = { 1u, 2u, 3u, 4u };
    uint32_t frame_size;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_event_remote_send_set(&m_bus, send_stub, NULL));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_subscribe_remote(&m_bus, TEST_PEER_ADDR, TEST_TOPIC_A, TEST_ID_0));

    frame_size = make_frame(frame, TEST_ID_0, TEST_TOPIC_A, payload, (uint32_t)sizeof(payload));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_remote_rx(&m_bus, TEST_OTHER_ADDR, frame, frame_size, NULL, NULL));

    TEST_ASSERT_TRUE(kj_event_process(&m_bus, KJ_EVENT_NO_WAIT));
    TEST_ASSERT_EQUAL_INT(0, m_send_calls);
}

static void test_remote_rx_delivers_with_source_address(void)
{
    uint8_t frame[16];
    uint8_t payload[3] = { 0xAAu, 0xBBu, 0xCCu };
    uint32_t frame_size;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_subscribe(&m_bus, TEST_OTHER_ADDR, TEST_TOPIC_A, TEST_ID_0, record_handler, NULL));

    frame_size = make_frame(frame, TEST_ID_0, TEST_TOPIC_A, payload, (uint32_t)sizeof(payload));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_remote_rx(&m_bus, TEST_OTHER_ADDR, frame, frame_size, NULL, NULL));

    TEST_ASSERT_TRUE(kj_event_process(&m_bus, KJ_EVENT_NO_WAIT));
    TEST_ASSERT_EQUAL_INT(1, m_record.calls);
    TEST_ASSERT_EQUAL_UINT8(TEST_OTHER_ADDR, m_record.src_addr);
    TEST_ASSERT_EQUAL_UINT16(TEST_TOPIC_A, m_record.topic);
    TEST_ASSERT_EQUAL_INT8(TEST_ID_0, m_record.evt_id);
    TEST_ASSERT_EQUAL_UINT32(sizeof(payload), m_record.size);
    TEST_ASSERT_EQUAL_MEMORY(payload, m_record.data, sizeof(payload));
}

static void test_remote_rx_releases_after_dispatch(void)
{
    uint8_t frame[16];
    uint8_t payload[4] = { 9u, 8u, 7u, 6u };
    uint32_t frame_size;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_subscribe(&m_bus, TEST_OTHER_ADDR, TEST_TOPIC_A, TEST_ID_0, record_handler, NULL));

    frame_size = make_frame(frame, TEST_ID_0, TEST_TOPIC_A, payload, (uint32_t)sizeof(payload));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_remote_rx(&m_bus,
                           TEST_OTHER_ADDR,
                           frame,
                           frame_size,
                           on_release,
                           (void *)0x1234u));

    TEST_ASSERT_EQUAL_INT(0, m_release_calls);
    TEST_ASSERT_TRUE(kj_event_process(&m_bus, KJ_EVENT_NO_WAIT));

    TEST_ASSERT_EQUAL_INT(1, m_record.calls);
    TEST_ASSERT_EQUAL_INT(1, m_release_calls);
    TEST_ASSERT_EQUAL_PTR(&frame[KJ_EVENT_WIRE_HEADER_SIZE], m_release_data);
    TEST_ASSERT_EQUAL_UINT32(sizeof(payload), m_release_size);
    TEST_ASSERT_EQUAL_PTR((void *)0x1234u, m_release_ctx);
}

static void test_remote_rx_zero_payload(void)
{
    uint8_t frame[KJ_EVENT_WIRE_HEADER_SIZE];
    uint32_t frame_size;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_subscribe(&m_bus, TEST_OTHER_ADDR, TEST_TOPIC_A, TEST_ID_0, record_handler, NULL));

    frame_size = make_frame(frame, TEST_ID_0, TEST_TOPIC_A, NULL, 0u);
    TEST_ASSERT_EQUAL_UINT32(frame_size, (uint32_t)KJ_EVENT_WIRE_HEADER_SIZE);
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_remote_rx(&m_bus, TEST_OTHER_ADDR, frame, frame_size, NULL, NULL));

    TEST_ASSERT_TRUE(kj_event_process(&m_bus, KJ_EVENT_NO_WAIT));
    TEST_ASSERT_EQUAL_INT(1, m_record.calls);
    TEST_ASSERT_EQUAL_UINT32(0u, m_record.size);
    TEST_ASSERT_NULL(m_record.data_ptr);
}

static void test_remote_rx_rejects_malformed_frames(void)
{
    uint8_t frame[16];
    uint8_t payload[4] = { 0 };

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL,
        kj_event_remote_rx(&m_bus, TEST_OTHER_ADDR, NULL, 0u, NULL, NULL));

    (void)make_frame(frame, TEST_ID_0, TEST_TOPIC_A, payload, (uint32_t)sizeof(payload));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_LENGTH,
        kj_event_remote_rx(&m_bus, TEST_OTHER_ADDR, frame, 4u, NULL, NULL));

    /* 头部声明的长度比实际帧大。 */
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_LENGTH,
        kj_event_remote_rx(&m_bus, TEST_OTHER_ADDR, frame, 8u, NULL, NULL));

    /* 主题 0 和通配主题都不能从线上注入。 */
    (void)make_frame(frame, TEST_ID_0, KJ_EVENT_TOPIC_NONE, NULL, 0u);
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_DATA,
        kj_event_remote_rx(&m_bus, TEST_OTHER_ADDR, frame, KJ_EVENT_WIRE_HEADER_SIZE, NULL, NULL));

    (void)make_frame(frame, TEST_ID_0, KJ_EVENT_TOPIC_ANY, NULL, 0u);
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_DATA,
        kj_event_remote_rx(&m_bus, TEST_OTHER_ADDR, frame, KJ_EVENT_WIRE_HEADER_SIZE, NULL, NULL));

    /* 来源地址非法：0、本机、通配符。 */
    (void)make_frame(frame, TEST_ID_0, TEST_TOPIC_A, NULL, 0u);
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_ADDR,
        kj_event_remote_rx(&m_bus, KJ_EVENT_SRC_LOCAL, frame, KJ_EVENT_WIRE_HEADER_SIZE, NULL, NULL));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_ADDR,
        kj_event_remote_rx(&m_bus, TEST_LOCAL_ADDR, frame, KJ_EVENT_WIRE_HEADER_SIZE, NULL, NULL));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_ADDR,
        kj_event_remote_rx(&m_bus, KJ_EVENT_SRC_ANY, frame, KJ_EVENT_WIRE_HEADER_SIZE, NULL, NULL));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_ADDR,
        kj_event_remote_rx(&m_bus, KJ_EVENT_SRC_ANY_REMOTE, frame, KJ_EVENT_WIRE_HEADER_SIZE, NULL, NULL));

    TEST_ASSERT_FALSE(kj_event_process(&m_bus, KJ_EVENT_NO_WAIT));
}

static void test_remote_rx_queue_full_does_not_release(void)
{
    uint8_t frame[16];
    uint8_t payload[4] = { 0 };
    uint32_t frame_size;
    uint32_t i;

    frame_size = make_frame(frame, TEST_ID_0, TEST_TOPIC_A, payload, (uint32_t)sizeof(payload));

    for (i = 0u; i < (uint32_t)KJ_EVENT_CONFIG_QUEUE_ITEM_MAX; ++i)
    {
        TEST_ASSERT_EQUAL_UINT32(KJ_OK,
            kj_event_post(&m_bus, TEST_TOPIC_A, TEST_ID_0, NULL, 0u, KJ_EVENT_NO_WAIT));
    }

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NO_MEM,
        kj_event_remote_rx(&m_bus,
                           TEST_OTHER_ADDR,
                           frame,
                           frame_size,
                           on_release,
                           NULL));
    TEST_ASSERT_EQUAL_INT(0, m_release_calls);
}

static void test_forward_without_send_callback_is_ignored(void)
{
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_subscribe_remote(&m_bus, TEST_PEER_ADDR, TEST_TOPIC_A, TEST_ID_0));

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_post(&m_bus, TEST_TOPIC_A, TEST_ID_0, NULL, 0u, KJ_EVENT_NO_WAIT));
    TEST_ASSERT_TRUE(kj_event_process(&m_bus, KJ_EVENT_NO_WAIT));
    TEST_ASSERT_EQUAL_INT(0, m_send_calls);
}

static void test_subscribe_remote_rejects_invalid_addresses(void)
{
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_ADDR,
        kj_event_subscribe_remote(&m_bus, KJ_EVENT_SRC_LOCAL, TEST_TOPIC_A, TEST_ID_0));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_ADDR,
        kj_event_subscribe_remote(&m_bus, KJ_EVENT_SRC_ANY, TEST_TOPIC_A, TEST_ID_0));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_ADDR,
        kj_event_subscribe_remote(&m_bus, KJ_EVENT_SRC_ANY_REMOTE, TEST_TOPIC_A, TEST_ID_0));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_ADDR,
        kj_event_subscribe_remote(&m_bus, TEST_LOCAL_ADDR, TEST_TOPIC_A, TEST_ID_0));
}

static void test_subscribe_remote_duplicate_and_unsubscribe(void)
{
    uint32_t value = 0u;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_event_remote_send_set(&m_bus, send_stub, NULL));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_subscribe_remote(&m_bus, TEST_PEER_ADDR, TEST_TOPIC_A, TEST_ID_0));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_ALREADY_EXISTS,
        kj_event_subscribe_remote(&m_bus, TEST_PEER_ADDR, TEST_TOPIC_A, TEST_ID_0));

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NOT_FOUND,
        kj_event_unsubscribe_remote(&m_bus, TEST_PEER_ADDR, TEST_TOPIC_A, TEST_ID_1));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_unsubscribe_remote(&m_bus, TEST_PEER_ADDR, TEST_TOPIC_A, TEST_ID_0));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NOT_FOUND,
        kj_event_unsubscribe_remote(&m_bus, TEST_PEER_ADDR, TEST_TOPIC_A, TEST_ID_0));

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_post(&m_bus, TEST_TOPIC_A, TEST_ID_0, &value, sizeof(value), KJ_EVENT_NO_WAIT));
    TEST_ASSERT_TRUE(kj_event_process(&m_bus, KJ_EVENT_NO_WAIT));
    TEST_ASSERT_EQUAL_INT(0, m_send_calls);
}

static void test_forward_skips_payload_larger_than_wire_limit(void)
{
    uint32_t big_size = (uint32_t)sizeof(m_big_payload);

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_event_remote_send_set(&m_bus, send_stub, NULL));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_subscribe_remote(&m_bus, TEST_PEER_ADDR, TEST_TOPIC_A, TEST_ID_0));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_post_ref(&m_bus,
                          TEST_TOPIC_A,
                          TEST_ID_0,
                          m_big_payload,
                          big_size,
                          NULL,
                          NULL,
                          KJ_EVENT_NO_WAIT));

    TEST_ASSERT_TRUE(kj_event_process(&m_bus, KJ_EVENT_NO_WAIT));
    TEST_ASSERT_EQUAL_INT(0, m_send_calls);
}

static void test_local_source_constant_matches_local_events_only(void)
{
    uint8_t frame[16];
    uint8_t payload[2] = { 1u, 2u };
    uint32_t frame_size;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_subscribe(&m_bus,
                           KJ_EVENT_SRC_LOCAL,
                           TEST_TOPIC_A,
                           TEST_ID_0,
                           record_handler,
                           NULL));

    /* KJ_EVENT_SRC_LOCAL 匹配实例的 local_addr，而不是固定数值 0。 */
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_post(&m_bus, TEST_TOPIC_A, TEST_ID_0, NULL, 0u, KJ_EVENT_NO_WAIT));
    TEST_ASSERT_TRUE(kj_event_process(&m_bus, KJ_EVENT_NO_WAIT));
    TEST_ASSERT_EQUAL_INT(1, m_record.calls);
    TEST_ASSERT_EQUAL_UINT8(TEST_LOCAL_ADDR, m_record.src_addr);

    /* 外部事件不应匹配。 */
    frame_size = make_frame(frame, TEST_ID_0, TEST_TOPIC_A, payload, (uint32_t)sizeof(payload));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_remote_rx(&m_bus, TEST_OTHER_ADDR, frame, frame_size, NULL, NULL));
    TEST_ASSERT_TRUE(kj_event_process(&m_bus, KJ_EVENT_NO_WAIT));
    TEST_ASSERT_EQUAL_INT(1, m_record.calls);
}

static void test_remote_send_set_rejects_bad_args(void)
{
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL, kj_event_remote_send_set(NULL, send_stub, NULL));

    {
        kj_event_bus_t bus;
        memset(&bus, 0, sizeof(bus));
        TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_STATE,
            kj_event_remote_send_set(&bus, send_stub, NULL));
    }
}

int main(void)
{
    UNITY_BEGIN();

    RUN_TEST(test_init_rejects_wildcard_addresses);
    RUN_TEST(test_init_accepts_real_addresses);
    RUN_TEST(test_subscribe_remote_forwards_local_event);
    RUN_TEST(test_remote_subscription_does_not_forward_remote_events);
    RUN_TEST(test_remote_rx_delivers_with_source_address);
    RUN_TEST(test_remote_rx_releases_after_dispatch);
    RUN_TEST(test_remote_rx_zero_payload);
    RUN_TEST(test_remote_rx_rejects_malformed_frames);
    RUN_TEST(test_remote_rx_queue_full_does_not_release);
    RUN_TEST(test_forward_without_send_callback_is_ignored);
    RUN_TEST(test_subscribe_remote_rejects_invalid_addresses);
    RUN_TEST(test_subscribe_remote_duplicate_and_unsubscribe);
    RUN_TEST(test_forward_skips_payload_larger_than_wire_limit);
    RUN_TEST(test_local_source_constant_matches_local_events_only);
    RUN_TEST(test_remote_send_set_rejects_bad_args);

    return UNITY_END();
}
