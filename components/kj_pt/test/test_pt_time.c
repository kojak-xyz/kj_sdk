#include "unity.h"

#include "kj_pt.h"

#include <string.h>

/*
 * 裸机版时间语义测试：零延时、deadline 只记录一次、tick 上下文、
 * 条件等待不参与 tickless 超时计算。
 */

static kj_pt_runner_t m_runner;
static uint64_t m_thread_mem[128];
static uint32_t m_now_ms;

static uint32_t test_tick(void *ctx)
{
    (void)ctx;
    return m_now_ms;
}

static kj_pt_t *add_ok(kj_pt_runner_t *runner,
                       kj_pt_thread_fn_t thread_fn,
                       void *ctx)
{
    kj_pt_t *pt = NULL;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_pt_runner_add(runner, thread_fn, ctx, &pt));
    TEST_ASSERT_NOT_NULL(pt);

    return pt;
}

static bool process_ok(kj_pt_runner_t *runner)
{
    bool non_empty = false;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_pt_runner_process(runner, &non_empty));

    return non_empty;
}

void setUp(void)
{
    memset(&m_runner, 0, sizeof(m_runner));
    m_now_ms = 0u;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_pt_runner_init(&m_runner,
                                                      m_thread_mem,
                                                      (uint32_t)sizeof(m_thread_mem),
                                                      test_tick,
                                                      NULL));
}

void tearDown(void)
{
}

static int m_zero_stage;

static char zero_sleep_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    m_zero_stage = 1;
    KJ_PT_SLEEP_MS(pt, 0u);
    m_zero_stage = 2;
    KJ_PT_END(pt);
}

static void test_sleep_zero_does_not_yield(void)
{
    m_zero_stage = 0;
    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, zero_sleep_thread, NULL));

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(2, m_zero_stage);
    TEST_ASSERT_EQUAL_UINT32(KJ_PT_NO_TIMEOUT, kj_pt_runner_next_timeout_ms(&m_runner));
}

static int m_deadline_done;

static char deadline_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    KJ_PT_SLEEP_MS(pt, 100u);
    m_deadline_done++;
    KJ_PT_END(pt);
}

static void test_sleep_deadline_recorded_once(void)
{
    m_deadline_done = 0;
    m_now_ms = 10u;

    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, deadline_thread, NULL));

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(0, m_deadline_done);
    TEST_ASSERT_EQUAL_UINT32(100u, kj_pt_runner_next_timeout_ms(&m_runner));

    m_now_ms = 60u;
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(0, m_deadline_done);
    TEST_ASSERT_EQUAL_UINT32(50u, kj_pt_runner_next_timeout_ms(&m_runner));

    m_now_ms = 110u;
    TEST_ASSERT_EQUAL_UINT32(0u, kj_pt_runner_next_timeout_ms(&m_runner));
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_deadline_done);
    TEST_ASSERT_EQUAL_UINT32(KJ_PT_NO_TIMEOUT, kj_pt_runner_next_timeout_ms(&m_runner));
}

typedef struct
{
    uint32_t now;
    int calls;
} tick_ctx_t;

static uint32_t tick_with_ctx(void *ctx)
{
    tick_ctx_t *tick_ctx = (tick_ctx_t *)ctx;

    tick_ctx->calls++;
    return tick_ctx->now;
}

static int m_ctx_done;

static char ctx_sleep_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    KJ_PT_SLEEP_MS(pt, 10u);
    m_ctx_done++;
    KJ_PT_END(pt);
}

static void test_tick_context_is_passed(void)
{
    kj_pt_runner_t runner;
    uint64_t mem[64];
    tick_ctx_t tick_ctx;

    memset(&runner, 0, sizeof(runner));
    tick_ctx.now = 0u;
    tick_ctx.calls = 0;
    m_ctx_done = 0;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_pt_runner_init(&runner,
                                                      mem,
                                                      (uint32_t)sizeof(mem),
                                                      tick_with_ctx,
                                                      &tick_ctx));
    TEST_ASSERT_NOT_NULL(add_ok(&runner, ctx_sleep_thread, NULL));

    TEST_ASSERT_TRUE(process_ok(&runner));
    TEST_ASSERT_TRUE(tick_ctx.calls > 0);
    TEST_ASSERT_EQUAL_INT(0, m_ctx_done);

    tick_ctx.now = 10u;
    TEST_ASSERT_TRUE(process_ok(&runner));
    TEST_ASSERT_EQUAL_INT(1, m_ctx_done);
}

static bool m_condition;
static int m_condition_done;
static int m_sleeper_done;

static char condition_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    KJ_PT_WAIT_UNTIL(pt, m_condition);
    m_condition_done++;
    KJ_PT_END(pt);
}

static char sleeper_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    KJ_PT_SLEEP_MS(pt, 100u);
    m_sleeper_done++;
    KJ_PT_END(pt);
}

static void test_condition_wait_does_not_affect_timeout(void)
{
    m_condition = false;
    m_condition_done = 0;
    m_sleeper_done = 0;

    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, condition_thread, NULL));
    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, sleeper_thread, NULL));

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(0, m_condition_done);
    TEST_ASSERT_EQUAL_INT(0, m_sleeper_done);

    /* 只有 sleeper 的定时等待参与超时计算。 */
    TEST_ASSERT_EQUAL_UINT32(100u, kj_pt_runner_next_timeout_ms(&m_runner));

    m_condition = true;
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_condition_done);
    TEST_ASSERT_EQUAL_INT(0, m_sleeper_done);
    TEST_ASSERT_EQUAL_UINT32(100u, kj_pt_runner_next_timeout_ms(&m_runner));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_sleep_zero_does_not_yield);
    RUN_TEST(test_sleep_deadline_recorded_once);
    RUN_TEST(test_tick_context_is_passed);
    RUN_TEST(test_condition_wait_does_not_affect_timeout);
    return UNITY_END();
}
