#include "unity.h"

#include "kj_timestamp.h"

#include <stddef.h>

/*
 * 端口注册、计数读取和耗时测量测试。
 */

static uint32_t m_ms_value;
static uint32_t m_us_value;

static uint32_t manual_ms(void *ctx)
{
    (void)ctx;
    return m_ms_value;
}

static uint32_t manual_us(void *ctx)
{
    (void)ctx;
    return m_us_value;
}

static kj_timestamp_port_t make_port(void)
{
    kj_timestamp_port_t port;

    port.ms_tick = manual_ms;
    port.ms_ctx = NULL;
    port.us_tick = manual_us;
    port.us_ctx = NULL;

    return port;
}

void setUp(void)
{
    kj_timestamp_port_t port = make_port();

    m_ms_value = 0u;
    m_us_value = 0u;
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_timestamp_init(&port));
}

void tearDown(void)
{
    kj_timestamp_deinit();
}

static void test_init_rejects_invalid_port(void)
{
    kj_timestamp_port_t port = make_port();

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL, kj_timestamp_init(NULL));

    port.ms_tick = NULL;
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_PARAM, kj_timestamp_init(&port));

    port = make_port();
    port.us_tick = NULL;
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_PARAM, kj_timestamp_init(&port));
}

static void test_failed_init_keeps_previous_port(void)
{
    kj_timestamp_port_t port = make_port();

    m_ms_value = 11u;
    m_us_value = 22u;

    port.us_tick = NULL;
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_PARAM, kj_timestamp_init(&port));

    TEST_ASSERT_EQUAL_UINT32(11u, kj_timestamp_get_ms());
    TEST_ASSERT_EQUAL_UINT32(22u, kj_timestamp_get_us());
}

static void test_get_returns_registered_values(void)
{
    m_ms_value = 1234u;
    m_us_value = 5678u;

    TEST_ASSERT_EQUAL_UINT32(1234u, kj_timestamp_get_ms());
    TEST_ASSERT_EQUAL_UINT32(5678u, kj_timestamp_get_us());
}

static void test_elapsed_handles_wraparound(void)
{
    uint32_t start_ms;
    uint32_t start_us;

    m_ms_value = 0xFFFFFFF0u;
    m_us_value = 0xFFFFFFF0u;

    start_ms = kj_timestamp_get_ms();
    start_us = kj_timestamp_get_us();

    m_ms_value = 0x10u;
    m_us_value = 0x08u;

    TEST_ASSERT_EQUAL_UINT32(0x20u, kj_timestamp_elapsed_ms(start_ms));
    TEST_ASSERT_EQUAL_UINT32(0x18u, kj_timestamp_elapsed_us(start_us));
}

static void test_elapsed_zero_when_time_does_not_change(void)
{
    m_ms_value = 42u;
    m_us_value = 42u;

    TEST_ASSERT_EQUAL_UINT32(0u, kj_timestamp_elapsed_ms(42u));
    TEST_ASSERT_EQUAL_UINT32(0u, kj_timestamp_elapsed_us(42u));
}

typedef struct
{
    uint32_t value;
} tick_ctx_t;

static uint32_t ctx_ms(void *ctx)
{
    const tick_ctx_t *tick_ctx = (const tick_ctx_t *)ctx;

    return tick_ctx->value;
}

static uint32_t ctx_us(void *ctx)
{
    const tick_ctx_t *tick_ctx = (const tick_ctx_t *)ctx;

    return tick_ctx->value;
}

static void test_context_is_passed_to_callbacks(void)
{
    kj_timestamp_port_t port;
    tick_ctx_t ms_ctx = {111u};
    tick_ctx_t us_ctx = {222u};

    port.ms_tick = ctx_ms;
    port.ms_ctx = &ms_ctx;
    port.us_tick = ctx_us;
    port.us_ctx = &us_ctx;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_timestamp_init(&port));
    TEST_ASSERT_EQUAL_UINT32(111u, kj_timestamp_get_ms());
    TEST_ASSERT_EQUAL_UINT32(222u, kj_timestamp_get_us());
}

static void test_reinit_replaces_port(void)
{
    kj_timestamp_port_t port;
    tick_ctx_t first = {10u};
    tick_ctx_t second = {20u};

    port.ms_tick = ctx_ms;
    port.ms_ctx = &first;
    port.us_tick = ctx_us;
    port.us_ctx = &first;
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_timestamp_init(&port));
    TEST_ASSERT_EQUAL_UINT32(10u, kj_timestamp_get_ms());

    port.ms_ctx = &second;
    port.us_ctx = &second;
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_timestamp_init(&port));
    TEST_ASSERT_EQUAL_UINT32(20u, kj_timestamp_get_ms());
    TEST_ASSERT_EQUAL_UINT32(20u, kj_timestamp_get_us());
}

static void test_deinit_clears_port(void)
{
    kj_timestamp_port_t port = make_port();

    m_ms_value = 5u;
    m_us_value = 6u;

    kj_timestamp_deinit();

    TEST_ASSERT_EQUAL_UINT32(0u, kj_timestamp_get_ms());
    TEST_ASSERT_EQUAL_UINT32(0u, kj_timestamp_get_us());
    TEST_ASSERT_EQUAL_UINT32(0u, kj_timestamp_elapsed_ms(1u));
    TEST_ASSERT_EQUAL_UINT32(0u, kj_timestamp_elapsed_us(1u));

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_timestamp_init(&port));
    TEST_ASSERT_EQUAL_UINT32(5u, kj_timestamp_get_ms());
    TEST_ASSERT_EQUAL_UINT32(6u, kj_timestamp_get_us());
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_init_rejects_invalid_port);
    RUN_TEST(test_failed_init_keeps_previous_port);
    RUN_TEST(test_get_returns_registered_values);
    RUN_TEST(test_elapsed_handles_wraparound);
    RUN_TEST(test_elapsed_zero_when_time_does_not_change);
    RUN_TEST(test_context_is_passed_to_callbacks);
    RUN_TEST(test_reinit_replaces_port);
    RUN_TEST(test_deinit_clears_port);
    return UNITY_END();
}
