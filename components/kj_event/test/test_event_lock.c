#include "unity.h"

#include <string.h>

/*
 * 锁注入测试。
 *
 * 直接包含实现源文件，以便把 KJ_EVENT_CONFIG_LOCK/UNLOCK 替换成测试用的
 * 计数器。组件的正常构建不会这样做。
 */

static int m_lock_count;
static int m_unlock_count;
static int m_lock_depth;
static int m_depth_in_callback;

static void test_lock(void *bus)
{
    (void)bus;
    m_lock_count++;
    m_lock_depth++;
}

static void test_unlock(void *bus)
{
    (void)bus;
    m_unlock_count++;
    m_lock_depth--;
}

#define KJ_EVENT_CONFIG_LOCK(bus) test_lock(bus)
#define KJ_EVENT_CONFIG_UNLOCK(bus) test_unlock(bus)

#include "../src/kj_event.c"

#define TEST_TOPIC_A ((kj_event_topic_t)0x0100u)
#define TEST_ID_0    ((int8_t)0)

static kj_event_bus_t m_bus;

static void reset_counters(void)
{
    m_lock_count = 0;
    m_unlock_count = 0;
    m_lock_depth = 0;
    m_depth_in_callback = -1;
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

    m_depth_in_callback = m_lock_depth;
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

    if (m_depth_in_callback < 0)
    {
        m_depth_in_callback = 0;
    }

    TEST_ASSERT_EQUAL_INT(0, m_lock_depth);
}

void setUp(void)
{
    memset(&m_bus, 0, sizeof(m_bus));
    reset_counters();
}

void tearDown(void)
{
}

static void init_bus(void)
{
    reset_counters();
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_event_init(&m_bus, 0u));
    TEST_ASSERT_EQUAL_INT(0, m_lock_count);
    TEST_ASSERT_EQUAL_INT(0, m_unlock_count);
}

static void test_init_does_not_lock(void)
{
    init_bus();
}

static void test_subscribe_locks_once(void)
{
    init_bus();

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_subscribe(&m_bus, 0u, TEST_TOPIC_A, TEST_ID_0, handler_a, NULL));
    TEST_ASSERT_EQUAL_INT(1, m_lock_count);
    TEST_ASSERT_EQUAL_INT(1, m_unlock_count);
    TEST_ASSERT_EQUAL_INT(0, m_lock_depth);
}

static void test_duplicate_subscribe_locks_once(void)
{
    init_bus();

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_subscribe(&m_bus, 0u, TEST_TOPIC_A, TEST_ID_0, handler_a, NULL));
    reset_counters();

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_ALREADY_EXISTS,
        kj_event_subscribe(&m_bus, 0u, TEST_TOPIC_A, TEST_ID_0, handler_a, NULL));
    TEST_ASSERT_EQUAL_INT(1, m_lock_count);
    TEST_ASSERT_EQUAL_INT(1, m_unlock_count);
}

static void test_unsubscribe_locks_once(void)
{
    init_bus();

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_subscribe(&m_bus, 0u, TEST_TOPIC_A, TEST_ID_0, handler_a, NULL));

    reset_counters();
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_unsubscribe(&m_bus, 0u, TEST_TOPIC_A, TEST_ID_0, handler_a, NULL));
    TEST_ASSERT_EQUAL_INT(1, m_lock_count);
    TEST_ASSERT_EQUAL_INT(1, m_unlock_count);

    reset_counters();
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NOT_FOUND,
        kj_event_unsubscribe(&m_bus, 0u, TEST_TOPIC_A, TEST_ID_0, handler_a, NULL));
    TEST_ASSERT_EQUAL_INT(1, m_lock_count);
    TEST_ASSERT_EQUAL_INT(1, m_unlock_count);
}

static void test_post_does_not_take_event_lock(void)
{
    init_bus();

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_post(&m_bus, TEST_TOPIC_A, TEST_ID_0, NULL, 0u, KJ_EVENT_NO_WAIT));
    TEST_ASSERT_EQUAL_INT(0, m_lock_count);
    TEST_ASSERT_EQUAL_INT(0, m_unlock_count);
}

static void test_process_empty_does_not_lock(void)
{
    init_bus();

    TEST_ASSERT_FALSE(kj_event_process(&m_bus, KJ_EVENT_NO_WAIT));
    TEST_ASSERT_EQUAL_INT(0, m_lock_count);
    TEST_ASSERT_EQUAL_INT(0, m_unlock_count);
}

static void test_process_locks_once_with_multiple_subscribers(void)
{
    init_bus();

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_subscribe(&m_bus, 0u, TEST_TOPIC_A, TEST_ID_0, handler_a, NULL));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_subscribe(&m_bus, 0u, TEST_TOPIC_A, TEST_ID_0, handler_b, NULL));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_post(&m_bus, TEST_TOPIC_A, TEST_ID_0, NULL, 0u, KJ_EVENT_NO_WAIT));

    reset_counters();
    TEST_ASSERT_TRUE(kj_event_process(&m_bus, KJ_EVENT_NO_WAIT));

    TEST_ASSERT_EQUAL_INT(1, m_lock_count);
    TEST_ASSERT_EQUAL_INT(1, m_unlock_count);
    TEST_ASSERT_EQUAL_INT(0, m_lock_depth);
}

static void test_callback_runs_with_lock_released(void)
{
    init_bus();

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_subscribe(&m_bus, 0u, TEST_TOPIC_A, TEST_ID_0, handler_a, NULL));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_post(&m_bus, TEST_TOPIC_A, TEST_ID_0, NULL, 0u, KJ_EVENT_NO_WAIT));

    TEST_ASSERT_TRUE(kj_event_process(&m_bus, KJ_EVENT_NO_WAIT));
    TEST_ASSERT_EQUAL_INT(0, m_depth_in_callback);
}

static void test_invalid_args_do_not_lock(void)
{
    init_bus();

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL,
        kj_event_subscribe(&m_bus, 0u, TEST_TOPIC_A, TEST_ID_0, NULL, NULL));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_PARAM,
        kj_event_subscribe(&m_bus, 0u, KJ_EVENT_TOPIC_NONE, TEST_ID_0, handler_a, NULL));
    TEST_ASSERT_FALSE(kj_event_process(NULL, KJ_EVENT_NO_WAIT));
    TEST_ASSERT_EQUAL_INT(0, m_lock_count);
    TEST_ASSERT_EQUAL_INT(0, m_unlock_count);
}

int main(void)
{
    UNITY_BEGIN();

    RUN_TEST(test_init_does_not_lock);
    RUN_TEST(test_subscribe_locks_once);
    RUN_TEST(test_duplicate_subscribe_locks_once);
    RUN_TEST(test_unsubscribe_locks_once);
    RUN_TEST(test_post_does_not_take_event_lock);
    RUN_TEST(test_process_empty_does_not_lock);
    RUN_TEST(test_process_locks_once_with_multiple_subscribers);
    RUN_TEST(test_callback_runs_with_lock_released);
    RUN_TEST(test_invalid_args_do_not_lock);

    return UNITY_END();
}
