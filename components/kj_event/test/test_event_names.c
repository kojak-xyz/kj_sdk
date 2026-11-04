#include "unity.h"
#include "kj_event.h"

#include <string.h>

#define TEST_TOPIC_A ((kj_event_topic_t)0x0100u)
#define TEST_TOPIC_B ((kj_event_topic_t)0x0101u)

static kj_event_bus_t m_bus;

static const kj_event_topic_name_t m_names[] =
{
    { TEST_TOPIC_A, "topic_a" },
    { TEST_TOPIC_B, "topic_b" },
};

static void init_default(void)
{
    memset(&m_bus, 0, sizeof(m_bus));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_event_init(&m_bus, 0u));
}

void setUp(void)
{
    init_default();
}

void tearDown(void)
{
}

static void test_lookup_before_set_returns_null(void)
{
    TEST_ASSERT_NULL(kj_event_topic_name(&m_bus, TEST_TOPIC_A));
}

static void test_set_and_lookup(void)
{
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_event_topic_names_set(&m_bus, m_names, (uint32_t)(sizeof(m_names) / sizeof(m_names[0]))));

    TEST_ASSERT_EQUAL_STRING("topic_a", kj_event_topic_name(&m_bus, TEST_TOPIC_A));
    TEST_ASSERT_EQUAL_STRING("topic_b", kj_event_topic_name(&m_bus, TEST_TOPIC_B));
    TEST_ASSERT_NULL(kj_event_topic_name(&m_bus, (kj_event_topic_t)0x0200u));
}

static void test_set_rejects_invalid_args(void)
{
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL, kj_event_topic_names_set(NULL, m_names, 1u));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL, kj_event_topic_names_set(&m_bus, NULL, 1u));

    /* count 为 0 时允许空表，相当于清除名称表。 */
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_event_topic_names_set(&m_bus, NULL, 0u));
    TEST_ASSERT_NULL(kj_event_topic_name(&m_bus, TEST_TOPIC_A));
}

static void test_uninitialized_event_is_rejected(void)
{
    kj_event_bus_t bus;

    memset(&bus, 0, sizeof(bus));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_STATE,
        kj_event_topic_names_set(&bus, m_names, 1u));
    TEST_ASSERT_NULL(kj_event_topic_name(&bus, TEST_TOPIC_A));
}

static void test_reinit_clears_names(void)
{
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_event_topic_names_set(&m_bus, m_names, 1u));
    TEST_ASSERT_EQUAL_STRING("topic_a", kj_event_topic_name(&m_bus, TEST_TOPIC_A));

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_event_init(&m_bus, 0u));
    TEST_ASSERT_NULL(kj_event_topic_name(&m_bus, TEST_TOPIC_A));
}

int main(void)
{
    UNITY_BEGIN();

    RUN_TEST(test_lookup_before_set_returns_null);
    RUN_TEST(test_set_and_lookup);
    RUN_TEST(test_set_rejects_invalid_args);
    RUN_TEST(test_uninitialized_event_is_rejected);
    RUN_TEST(test_reinit_clears_names);

    return UNITY_END();
}
