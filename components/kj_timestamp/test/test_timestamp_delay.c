#include "unity.h"

#include "kj_timestamp.h"

/*
 * 软延时测试：忙等逻辑、回绕、零延时和未初始化行为。
 *
 * 计时器桩每被调用一次就前进 m_ms_step/m_us_step，用来模拟真实计数器
 * 在等待期间持续推进。
 */

static uint32_t m_ms_now;
static uint32_t m_us_now;
static uint32_t m_ms_step;
static uint32_t m_us_step;
static uint32_t m_ms_calls;
static uint32_t m_us_calls;

static uint32_t advancing_ms(void *ctx)
{
    (void)ctx;
    m_ms_calls++;
    m_ms_now += m_ms_step;
    return m_ms_now;
}

static uint32_t advancing_us(void *ctx)
{
    (void)ctx;
    m_us_calls++;
    m_us_now += m_us_step;
    return m_us_now;
}

static kj_timestamp_port_t make_port(void)
{
    kj_timestamp_port_t port;

    port.ms_tick = advancing_ms;
    port.ms_ctx = NULL;
    port.us_tick = advancing_us;
    port.us_ctx = NULL;

    return port;
}

void setUp(void)
{
    kj_timestamp_port_t port = make_port();

    m_ms_now = 0u;
    m_us_now = 0u;
    m_ms_step = 1u;
    m_us_step = 1u;
    m_ms_calls = 0u;
    m_us_calls = 0u;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_timestamp_init(&port));
}

void tearDown(void)
{
    kj_timestamp_deinit();
}

static void test_delay_ms_uses_ms_counter(void)
{
    kj_timestamp_delay_ms(5u);

    TEST_ASSERT_EQUAL_UINT32(0u, m_us_calls);
    TEST_ASSERT_EQUAL_UINT32(6u, m_ms_calls);
    TEST_ASSERT_EQUAL_UINT32(6u, m_ms_now);
}

static void test_delay_us_uses_us_counter(void)
{
    kj_timestamp_delay_us(5u);

    TEST_ASSERT_EQUAL_UINT32(0u, m_ms_calls);
    TEST_ASSERT_EQUAL_UINT32(6u, m_us_calls);
    TEST_ASSERT_EQUAL_UINT32(6u, m_us_now);
}

static void test_delay_zero_does_not_read_counter(void)
{
    kj_timestamp_delay_ms(0u);
    kj_timestamp_delay_us(0u);

    TEST_ASSERT_EQUAL_UINT32(0u, m_ms_calls);
    TEST_ASSERT_EQUAL_UINT32(0u, m_us_calls);
}

static void test_delay_handles_counter_wraparound(void)
{
    m_ms_now = 0xFFFFFFFEu;

    kj_timestamp_delay_ms(5u);

    TEST_ASSERT_EQUAL_UINT32(6u, m_ms_calls);
    TEST_ASSERT_EQUAL_UINT32(4u, m_ms_now);
}

static void test_delay_tolerates_coarse_steps(void)
{
    m_ms_step = 3u;

    kj_timestamp_delay_ms(10u);

    /* start=3，之后 6/9/12/15，15-3=12 首次不小于 10。 */
    TEST_ASSERT_EQUAL_UINT32(5u, m_ms_calls);
    TEST_ASSERT_EQUAL_UINT32(15u, m_ms_now);
}

static void test_delay_returns_when_not_initialized(void)
{
    kj_timestamp_deinit();

    kj_timestamp_delay_ms(10u);
    kj_timestamp_delay_us(10u);

    TEST_ASSERT_EQUAL_UINT32(0u, m_ms_calls);
    TEST_ASSERT_EQUAL_UINT32(0u, m_us_calls);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_delay_ms_uses_ms_counter);
    RUN_TEST(test_delay_us_uses_us_counter);
    RUN_TEST(test_delay_zero_does_not_read_counter);
    RUN_TEST(test_delay_handles_counter_wraparound);
    RUN_TEST(test_delay_tolerates_coarse_steps);
    RUN_TEST(test_delay_returns_when_not_initialized);
    return UNITY_END();
}
