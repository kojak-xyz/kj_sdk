#include "unity.h"

#include "kj_pt.h"

#include <string.h>

/*
 * 裸机版核心测试：调度、等待宏、嵌套 add/remove、tickless 超时计算。
 */

#define TEST_MEM_WORDS 512u

static kj_pt_runner_t m_runner;
static uint64_t m_thread_mem[TEST_MEM_WORDS];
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

/* ------------------------------------------------------------------------- */
/* 时间等待                                                                  */
/* ------------------------------------------------------------------------- */

static int m_sleep_events;
static uint32_t m_sleep_at[8];

static char sleep_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    m_sleep_at[m_sleep_events] = m_now_ms;
    m_sleep_events++;
    KJ_PT_SLEEP_MS(pt, 100u);
    m_sleep_at[m_sleep_events] = m_now_ms;
    m_sleep_events++;
    KJ_PT_END(pt);
}

static void test_sleep_ms_and_tickless_timeout(void)
{
    m_sleep_events = 0;

    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, sleep_thread, NULL));

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_sleep_events);
    TEST_ASSERT_EQUAL_UINT32(0u, m_sleep_at[0]);
    TEST_ASSERT_EQUAL_UINT32(100u, kj_pt_runner_next_timeout_ms(&m_runner));

    m_now_ms = 99u;
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_sleep_events);
    TEST_ASSERT_EQUAL_UINT32(1u, kj_pt_runner_next_timeout_ms(&m_runner));

    m_now_ms = 100u;
    TEST_ASSERT_EQUAL_UINT32(0u, kj_pt_runner_next_timeout_ms(&m_runner));
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(2, m_sleep_events);
    TEST_ASSERT_EQUAL_UINT32(100u, m_sleep_at[1]);
    TEST_ASSERT_EQUAL_UINT32(KJ_PT_NO_TIMEOUT, kj_pt_runner_next_timeout_ms(&m_runner));

    /* 到达 END 后不会自动删除，下一次 process 从函数开头重新执行。 */
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(3, m_sleep_events);
    TEST_ASSERT_EQUAL_UINT32(100u, m_sleep_at[2]);
}

static bool m_cond;
static int m_cond_progress;

static char cond_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    m_cond_progress = 1;
    KJ_PT_WAIT_UNTIL(pt, m_cond);
    m_cond_progress = 2;
    KJ_PT_END(pt);
}

static void test_wait_until_condition(void)
{
    m_cond = false;
    m_cond_progress = 0;

    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, cond_thread, NULL));

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_cond_progress);
    TEST_ASSERT_EQUAL_UINT32(KJ_PT_NO_TIMEOUT, kj_pt_runner_next_timeout_ms(&m_runner));

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_cond_progress);

    m_cond = true;
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(2, m_cond_progress);
}

static bool m_to_cond;
static bool m_to_result;
static int m_to_done;
static uint32_t m_to_timeout_ms;

static char timeout_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    m_to_result = false;
    KJ_PT_WAIT_UNTIL_TIMEOUT(pt, m_to_cond, m_to_timeout_ms, &m_to_result);
    m_to_done++;
    KJ_PT_END(pt);
}

static void reset_timeout_test(bool cond, uint32_t timeout_ms)
{
    m_to_cond = cond;
    m_to_result = false;
    m_to_done = 0;
    m_to_timeout_ms = timeout_ms;
}

static void test_wait_until_timeout_expires(void)
{
    reset_timeout_test(false, 50u);
    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, timeout_thread, NULL));

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(0, m_to_done);
    TEST_ASSERT_EQUAL_UINT32(50u, kj_pt_runner_next_timeout_ms(&m_runner));

    m_now_ms = 49u;
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(0, m_to_done);
    TEST_ASSERT_EQUAL_UINT32(1u, kj_pt_runner_next_timeout_ms(&m_runner));

    m_now_ms = 50u;
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_to_done);
    TEST_ASSERT_TRUE(m_to_result);
    TEST_ASSERT_EQUAL_UINT32(KJ_PT_NO_TIMEOUT, kj_pt_runner_next_timeout_ms(&m_runner));
}

static void test_wait_until_condition_wins_over_timeout(void)
{
    reset_timeout_test(false, 50u);
    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, timeout_thread, NULL));

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(0, m_to_done);

    m_now_ms = 50u;
    m_to_cond = true;
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_to_done);
    TEST_ASSERT_FALSE(m_to_result);
}

static void test_wait_until_condition_already_true(void)
{
    reset_timeout_test(true, 50u);
    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, timeout_thread, NULL));

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_to_done);
    TEST_ASSERT_FALSE(m_to_result);
    TEST_ASSERT_EQUAL_UINT32(KJ_PT_NO_TIMEOUT, kj_pt_runner_next_timeout_ms(&m_runner));
}

static void test_wait_until_timeout_zero(void)
{
    reset_timeout_test(false, 0u);
    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, timeout_thread, NULL));

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_to_done);
    TEST_ASSERT_TRUE(m_to_result);
}

static int m_null_done;
static bool m_null_cond;

static char timeout_null_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    KJ_PT_WAIT_UNTIL_TIMEOUT(pt, m_null_cond, 10u, NULL);
    m_null_done++;
    KJ_PT_END(pt);
}

static void test_wait_until_timeout_null_result(void)
{
    m_null_done = 0;
    m_null_cond = false;

    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, timeout_null_thread, NULL));

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(0, m_null_done);

    m_now_ms = 10u;
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_null_done);
}

/* ------------------------------------------------------------------------- */
/* 嵌套操作                                                                  */
/* ------------------------------------------------------------------------- */

static int m_self_steps;

static char self_remove_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    m_self_steps = 1;
    (void)kj_pt_remove(pt);
    m_self_steps = 2;
    KJ_PT_WAIT_UNTIL(pt, false);
    KJ_PT_END(pt);
}

static void test_remove_current_coroutine(void)
{
    m_self_steps = 0;
    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, self_remove_thread, NULL));

    /* 删除请求在本次 process 结束时生效。 */
    TEST_ASSERT_FALSE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(2, m_self_steps);

    /* 条目已经归还，再次 add 应成功。 */
    m_self_steps = 0;
    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, self_remove_thread, NULL));
    TEST_ASSERT_FALSE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(2, m_self_steps);
}

static int m_a_cycles;
static int m_b_cycles;
static bool m_remove_other_ok;
static kj_pt_t *m_b_pt;

static char remove_a_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    for (;;)
    {
        m_a_cycles++;
        if (m_b_pt != NULL)
        {
            m_remove_other_ok = (kj_pt_runner_remove(pt->runner, m_b_pt) == KJ_OK);
            m_b_pt = NULL;
        }
        KJ_PT_SLEEP_MS(pt, 1u);
    }
    KJ_PT_END(pt);
}

static char remove_b_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    m_b_cycles++;
    KJ_PT_WAIT_UNTIL(pt, false);
    KJ_PT_END(pt);
}

static void test_remove_other_coroutine(void)
{
    m_a_cycles = 0;
    m_b_cycles = 0;
    m_remove_other_ok = false;
    m_b_pt = NULL;

    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, remove_a_thread, NULL));
    m_b_pt = add_ok(&m_runner, remove_b_thread, NULL);
    TEST_ASSERT_NOT_NULL(m_b_pt);

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_TRUE(m_remove_other_ok);
    TEST_ASSERT_EQUAL_INT(1, m_a_cycles);
    /* 删除在周期末尾生效，因此同一周期内 B 仍会执行一次。 */
    TEST_ASSERT_EQUAL_INT(1, m_b_cycles);

    m_now_ms = 1u;
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(2, m_a_cycles);
    TEST_ASSERT_EQUAL_INT(1, m_b_cycles);
}

static int m_child_runs;
static bool m_child_added;

static char child_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    m_child_runs++;
    KJ_PT_WAIT_UNTIL(pt, false);
    KJ_PT_END(pt);
}

static char adder_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    if (!m_child_added)
    {
        kj_pt_t *child = NULL;

        m_child_added = (kj_pt_runner_add(pt->runner, child_thread, NULL, &child) == KJ_OK);
    }
    KJ_PT_SLEEP_MS(pt, 1u);
    KJ_PT_END(pt);
}

static void test_add_coroutine_from_coroutine(void)
{
    m_child_runs = 0;
    m_child_added = false;

    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, adder_thread, NULL));

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_TRUE(m_child_added);
    TEST_ASSERT_EQUAL_INT(0, m_child_runs);

    m_now_ms = 1u;
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_child_runs);
}

static bool m_reentry_called;
static kj_ret_t m_reentry_ret;

static char reentry_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    m_reentry_ret = kj_pt_runner_process(pt->runner, NULL);
    m_reentry_called = true;
    KJ_PT_WAIT_UNTIL(pt, false);
    KJ_PT_END(pt);
}

static void test_process_reentry_rejected(void)
{
    m_reentry_called = false;
    m_reentry_ret = KJ_OK;

    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, reentry_thread, NULL));
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_TRUE(m_reentry_called);
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_BUSY, m_reentry_ret);
}

/* ------------------------------------------------------------------------- */
/* 生命周期与资源上限                                                        */
/* ------------------------------------------------------------------------- */

static int m_restarts;

static char restart_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    m_restarts++;
    KJ_PT_END(pt);
}

static void test_restart_after_end(void)
{
    m_restarts = 0;
    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, restart_thread, NULL));

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(3, m_restarts);
}

typedef struct
{
    int count;
} counter_ctx_t;

static char counter_thread(kj_pt_t *pt, void *ctx)
{
    counter_ctx_t *counter = (counter_ctx_t *)ctx;

    KJ_PT_BEGIN(pt);
    counter->count++;
    KJ_PT_WAIT_UNTIL(pt, false);
    KJ_PT_END(pt);
}

static void test_same_function_multiple_instances(void)
{
    counter_ctx_t first;
    counter_ctx_t second;
    kj_pt_t *first_pt;
    kj_pt_t *second_pt;

    first.count = 0;
    second.count = 0;

    first_pt = add_ok(&m_runner, counter_thread, &first);
    second_pt = add_ok(&m_runner, counter_thread, &second);
    TEST_ASSERT_NOT_NULL(first_pt);
    TEST_ASSERT_NOT_NULL(second_pt);
    TEST_ASSERT_TRUE(first_pt != second_pt);

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, first.count);
    TEST_ASSERT_EQUAL_INT(1, second.count);
}

static int m_pending_runs;

static char pending_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    m_pending_runs++;
    KJ_PT_WAIT_UNTIL(pt, false);
    KJ_PT_END(pt);
}

static void test_remove_before_add_takes_effect(void)
{
    kj_pt_t *pt;

    m_pending_runs = 0;
    pt = add_ok(&m_runner, pending_thread, NULL);
    TEST_ASSERT_NOT_NULL(pt);

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_pt_runner_remove(&m_runner, pt));
    /* 同一周期内 add 先入链表、remove 再摘除，协程不会运行。 */
    TEST_ASSERT_FALSE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(0, m_pending_runs);
}

static char idle_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    KJ_PT_WAIT_UNTIL(pt, false);
    KJ_PT_END(pt);
}

static void test_add_queue_depth(void)
{
    kj_pt_t *pts[KJ_PT_CONFIG_ADD_QUEUE_DEPTH];
    kj_pt_t *overflow = NULL;
    int index;

    for (index = 0; index < (int)KJ_PT_CONFIG_ADD_QUEUE_DEPTH; index++)
    {
        pts[index] = add_ok(&m_runner, idle_thread, NULL);
        TEST_ASSERT_NOT_NULL(pts[index]);
    }

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_BUSY,
        kj_pt_runner_add(&m_runner, idle_thread, NULL, &overflow));
    TEST_ASSERT_NULL(overflow);

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, idle_thread, NULL));
}

static void test_pool_exhaustion(void)
{
    kj_pt_runner_t runner;
    uint64_t mem[64];
    uint32_t entry_size = kj_pt_thread_entry_size();
    kj_pt_t *first;
    kj_pt_t *second;
    kj_pt_t *overflow = NULL;

    memset(&runner, 0, sizeof(runner));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_pt_runner_init(&runner,
                                                      mem,
                                                      entry_size * 2u,
                                                      test_tick,
                                                      NULL));

    first = add_ok(&runner, idle_thread, NULL);
    second = add_ok(&runner, idle_thread, NULL);
    TEST_ASSERT_NOT_NULL(first);
    TEST_ASSERT_NOT_NULL(second);
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NO_MEM,
        kj_pt_runner_add(&runner, idle_thread, NULL, &overflow));
    TEST_ASSERT_NULL(overflow);

    TEST_ASSERT_TRUE(process_ok(&runner));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_pt_runner_remove(&runner, first));
    TEST_ASSERT_TRUE(process_ok(&runner));
    TEST_ASSERT_NOT_NULL(add_ok(&runner, idle_thread, NULL));
}

static char unused_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    KJ_PT_END(pt);
}

static void test_invalid_parameters(void)
{
    kj_pt_runner_t runner;
    uint64_t mem[64];
    uint8_t misaligned[(sizeof(uint64_t) * 4u) + 1u];
    uint32_t entry_size = kj_pt_thread_entry_size();
    kj_pt_t *pt = NULL;

    memset(&runner, 0, sizeof(runner));

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL,
        kj_pt_runner_init(NULL, mem, (uint32_t)sizeof(mem), test_tick, NULL));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL,
        kj_pt_runner_init(&runner, NULL, (uint32_t)sizeof(mem), test_tick, NULL));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL,
        kj_pt_runner_init(&runner, mem, (uint32_t)sizeof(mem), NULL, NULL));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_LENGTH,
        kj_pt_runner_init(&runner, mem, entry_size - 1u, test_tick, NULL));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_ADDR,
        kj_pt_runner_init(&runner, &misaligned[1], entry_size, test_tick, NULL));

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL,
        kj_pt_runner_add(NULL, unused_thread, NULL, &pt));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL,
        kj_pt_runner_add(&runner, NULL, NULL, &pt));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL,
        kj_pt_runner_add(&runner, unused_thread, NULL, NULL));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_STATE,
        kj_pt_runner_add(&runner, unused_thread, NULL, &pt));
    TEST_ASSERT_NULL(pt);
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL, kj_pt_runner_process(NULL, NULL));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_STATE, kj_pt_runner_process(&runner, NULL));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL, kj_pt_runner_remove(NULL, NULL));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL, kj_pt_runner_remove(&runner, NULL));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL, kj_pt_remove(NULL));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL, kj_pt_runner_resume(NULL, NULL));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL, kj_pt_runner_resume(&runner, NULL));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL, kj_pt_resume(NULL));
    TEST_ASSERT_FALSE(kj_pt_runner_can_sleep(NULL));
    TEST_ASSERT_FALSE(kj_pt_runner_can_sleep(&runner));
    TEST_ASSERT_EQUAL_UINT32(KJ_PT_NO_TIMEOUT, kj_pt_runner_next_timeout_ms(NULL));
    TEST_ASSERT_EQUAL_UINT32(KJ_PT_NO_TIMEOUT, kj_pt_runner_next_timeout_ms(&runner));

    kj_pt_runner_wait(NULL, 0u);
    kj_pt_runner_wait(&runner, 0u);
    kj_pt_runner_wake(NULL);
    kj_pt_runner_wake(&runner);

    TEST_ASSERT_TRUE(entry_size > 0u);
}

static int m_wrong_runs;

static char wrong_runner_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    m_wrong_runs++;
    KJ_PT_WAIT_UNTIL(pt, false);
    KJ_PT_END(pt);
}

static void test_remove_from_wrong_runner(void)
{
    kj_pt_runner_t other;
    uint64_t other_mem[64];
    kj_pt_t *pt;

    memset(&other, 0, sizeof(other));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_pt_runner_init(&other,
                                                      other_mem,
                                                      (uint32_t)sizeof(other_mem),
                                                      test_tick,
                                                      NULL));

    m_wrong_runs = 0;
    pt = add_ok(&m_runner, wrong_runner_thread, NULL);
    TEST_ASSERT_NOT_NULL(pt);
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_PARAM, kj_pt_runner_remove(&other, pt));

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_wrong_runs);
}

static void test_remove_twice_reports_already_exists(void)
{
    kj_pt_t *pt = add_ok(&m_runner, idle_thread, NULL);

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_pt_runner_remove(&m_runner, pt));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_ALREADY_EXISTS, kj_pt_runner_remove(&m_runner, pt));
    TEST_ASSERT_FALSE(process_ok(&m_runner));

    /* 条目已归还；pt 不再属于任何 runner。 */
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NOT_FOUND, kj_pt_runner_remove(&m_runner, pt));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NOT_FOUND, kj_pt_remove(pt));
}

/* ------------------------------------------------------------------------- */
/* tickless 超时选择与回绕                                                   */
/* ------------------------------------------------------------------------- */

typedef struct
{
    uint32_t sleep_ms;
    int runs;
} sleep_ctx_t;

static char sleep_ctx_thread(kj_pt_t *pt, void *ctx)
{
    sleep_ctx_t *sleep_ctx = (sleep_ctx_t *)ctx;

    KJ_PT_BEGIN(pt);
    sleep_ctx->runs++;
    KJ_PT_SLEEP_MS(pt, sleep_ctx->sleep_ms);
    sleep_ctx->runs++;
    KJ_PT_WAIT_UNTIL(pt, false);
    KJ_PT_END(pt);
}

static void test_next_timeout_uses_minimum(void)
{
    sleep_ctx_t long_sleep;
    sleep_ctx_t short_sleep;

    long_sleep.sleep_ms = 100u;
    long_sleep.runs = 0;
    short_sleep.sleep_ms = 30u;
    short_sleep.runs = 0;

    TEST_ASSERT_EQUAL_UINT32(KJ_PT_NO_TIMEOUT, kj_pt_runner_next_timeout_ms(&m_runner));

    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, sleep_ctx_thread, &long_sleep));
    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, sleep_ctx_thread, &short_sleep));

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, long_sleep.runs);
    TEST_ASSERT_EQUAL_INT(1, short_sleep.runs);
    TEST_ASSERT_EQUAL_UINT32(30u, kj_pt_runner_next_timeout_ms(&m_runner));

    m_now_ms = 20u;
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_UINT32(10u, kj_pt_runner_next_timeout_ms(&m_runner));

    m_now_ms = 30u;
    TEST_ASSERT_EQUAL_UINT32(0u, kj_pt_runner_next_timeout_ms(&m_runner));
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(2, short_sleep.runs);
    TEST_ASSERT_EQUAL_INT(1, long_sleep.runs);
    TEST_ASSERT_EQUAL_UINT32(70u, kj_pt_runner_next_timeout_ms(&m_runner));
}

static int m_wrap_runs;

static char wrap_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    m_wrap_runs++;
    KJ_PT_SLEEP_MS(pt, 0x20u);
    m_wrap_runs++;
    KJ_PT_END(pt);
}

static void test_time_wraparound(void)
{
    m_wrap_runs = 0;
    m_now_ms = 0xFFFFFFF0u;

    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, wrap_thread, NULL));

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_wrap_runs);
    TEST_ASSERT_EQUAL_UINT32(0x20u, kj_pt_runner_next_timeout_ms(&m_runner));

    m_now_ms = 0x00000005u;
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_wrap_runs);
    TEST_ASSERT_EQUAL_UINT32(0x0Bu, kj_pt_runner_next_timeout_ms(&m_runner));

    m_now_ms = 0x00000010u;
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(2, m_wrap_runs);
}

/* ------------------------------------------------------------------------- */
/* 主动让出与显式挂起                                                        */
/* ------------------------------------------------------------------------- */

static int m_yield_steps;

static char yield_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    m_yield_steps = 1;
    KJ_PT_YIELD(pt);
    m_yield_steps = 2;
    KJ_PT_END(pt);
}

static void test_yield_resumes_next_process(void)
{
    m_yield_steps = 0;
    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, yield_thread, NULL));

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_yield_steps);
    /* 让出的协程需要立即再次调度，runner 不能休眠。 */
    TEST_ASSERT_EQUAL_UINT32(0u, kj_pt_runner_next_timeout_ms(&m_runner));
    TEST_ASSERT_FALSE(kj_pt_runner_can_sleep(&m_runner));

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(2, m_yield_steps);
    TEST_ASSERT_EQUAL_UINT32(KJ_PT_NO_TIMEOUT, kj_pt_runner_next_timeout_ms(&m_runner));
    TEST_ASSERT_TRUE(kj_pt_runner_can_sleep(&m_runner));

    /* 到达 END 后下一次 process 从函数开头重新执行。 */
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_yield_steps);
}

static int m_yield_twice_steps;

static char yield_twice_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    KJ_PT_YIELD(pt);
    m_yield_twice_steps++;
    KJ_PT_YIELD(pt);
    m_yield_twice_steps++;
    KJ_PT_END(pt);
}

static void test_yield_twice_uses_distinct_continuations(void)
{
    m_yield_twice_steps = 0;
    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, yield_twice_thread, NULL));

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(0, m_yield_twice_steps);

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_yield_twice_steps);
    TEST_ASSERT_FALSE(kj_pt_runner_can_sleep(&m_runner));

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(2, m_yield_twice_steps);

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(2, m_yield_twice_steps);
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(3, m_yield_twice_steps);
}

static int m_suspend_steps;

static char suspend_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    m_suspend_steps = 1;
    KJ_PT_SUSPEND(pt);
    m_suspend_steps = 2;
    KJ_PT_END(pt);
}

static void test_suspend_skips_until_resume(void)
{
    kj_pt_t *pt;

    m_suspend_steps = 0;
    pt = add_ok(&m_runner, suspend_thread, NULL);
    TEST_ASSERT_NOT_NULL(pt);

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_suspend_steps);
    /* 挂起不阻止休眠。 */
    TEST_ASSERT_TRUE(kj_pt_runner_can_sleep(&m_runner));
    TEST_ASSERT_EQUAL_UINT32(KJ_PT_NO_TIMEOUT, kj_pt_runner_next_timeout_ms(&m_runner));

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_suspend_steps);

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_pt_resume(pt));
    /* 已经恢复、尚未运行，再次恢复返回 false。 */
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_STATE, kj_pt_resume(pt));

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(2, m_suspend_steps);
}

static int m_remote_steps;
static bool m_remote_resume_ok;
static kj_pt_t *m_remote_pt;

static char remote_suspend_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    m_remote_steps = 1;
    KJ_PT_SUSPEND(pt);
    m_remote_steps = 2;
    KJ_PT_END(pt);
}

static char resumer_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    if (m_remote_pt != NULL)
    {
        m_remote_resume_ok = (KJ_PT_RESUME(m_remote_pt) == KJ_OK);
        m_remote_pt = NULL;
    }
    KJ_PT_WAIT_UNTIL(pt, false);
    KJ_PT_END(pt);
}

static void test_resume_from_coroutine(void)
{
    m_remote_steps = 0;
    m_remote_resume_ok = false;

    m_remote_pt = add_ok(&m_runner, remote_suspend_thread, NULL);
    TEST_ASSERT_NOT_NULL(m_remote_pt);
    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, resumer_thread, NULL));

    /* 目标协程先挂起，随后同一周期内由另一个协程恢复。 */
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_TRUE(m_remote_resume_ok);
    TEST_ASSERT_EQUAL_INT(1, m_remote_steps);

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(2, m_remote_steps);
}

static void test_remove_suspended_coroutine(void)
{
    kj_pt_t *pt;

    m_suspend_steps = 0;
    pt = add_ok(&m_runner, suspend_thread, NULL);
    TEST_ASSERT_NOT_NULL(pt);

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_suspend_steps);

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_pt_runner_remove(&m_runner, pt));
    TEST_ASSERT_FALSE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_suspend_steps);

    /* 条目已归还，可再次使用。 */
    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, idle_thread, NULL));
    TEST_ASSERT_TRUE(process_ok(&m_runner));
}

static void test_resume_after_remove_is_rejected(void)
{
    kj_pt_t *pt;

    m_suspend_steps = 0;
    pt = add_ok(&m_runner, suspend_thread, NULL);
    TEST_ASSERT_NOT_NULL(pt);

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_suspend_steps);

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_pt_runner_remove(&m_runner, pt));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_STATE, kj_pt_runner_resume(&m_runner, pt));
    TEST_ASSERT_FALSE(process_ok(&m_runner));
}

static void test_resume_from_wrong_runner(void)
{
    kj_pt_runner_t other;
    uint64_t other_mem[64];
    kj_pt_t *pt;

    memset(&other, 0, sizeof(other));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_pt_runner_init(&other,
                                                      other_mem,
                                                      (uint32_t)sizeof(other_mem),
                                                      test_tick,
                                                      NULL));

    m_suspend_steps = 0;
    pt = add_ok(&m_runner, suspend_thread, NULL);
    TEST_ASSERT_NOT_NULL(pt);
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_suspend_steps);

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_PARAM, kj_pt_runner_resume(&other, pt));
    /* 错误的 runner 没有解除挂起。 */
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_suspend_steps);

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_pt_runner_resume(&m_runner, pt));
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(2, m_suspend_steps);
}

static void test_can_sleep_reflects_runner_state(void)
{
    kj_pt_runner_t runner;
    sleep_ctx_t sleeper;

    TEST_ASSERT_TRUE(kj_pt_runner_can_sleep(&m_runner));

    memset(&runner, 0, sizeof(runner));
    TEST_ASSERT_FALSE(kj_pt_runner_can_sleep(&runner));

    sleeper.sleep_ms = 30u;
    sleeper.runs = 0;
    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, sleep_ctx_thread, &sleeper));
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_TRUE(kj_pt_runner_can_sleep(&m_runner));
    TEST_ASSERT_EQUAL_UINT32(30u, kj_pt_runner_next_timeout_ms(&m_runner));

    /* 到期但尚未 process：需要立即调度，不能休眠。 */
    m_now_ms = 30u;
    TEST_ASSERT_FALSE(kj_pt_runner_can_sleep(&m_runner));
    TEST_ASSERT_EQUAL_UINT32(0u, kj_pt_runner_next_timeout_ms(&m_runner));

    /* 处理后协程进入条件等待，重新允许休眠。 */
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_TRUE(kj_pt_runner_can_sleep(&m_runner));
    TEST_ASSERT_EQUAL_UINT32(KJ_PT_NO_TIMEOUT, kj_pt_runner_next_timeout_ms(&m_runner));
}

static void test_lc_above_65535(void);

/* ------------------------------------------------------------------------- */
/* 协程内调用协程（KJ_PT_WAIT_THREAD）                                       */
/* ------------------------------------------------------------------------- */

static kj_pt_t m_child_pt;
static int m_wt_parent_steps;
static int m_wt_child_steps;

static char wt_sleep_child(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    m_wt_child_steps = 1;
    KJ_PT_SLEEP_MS(pt, 100u);
    m_wt_child_steps = 2;
    KJ_PT_END(pt);
}

static char wt_sleep_parent(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    m_wt_parent_steps = 1;
    KJ_PT_WAIT_THREAD(pt, &m_child_pt, wt_sleep_child, NULL);
    m_wt_parent_steps = 2;
    KJ_PT_END(pt);
}

static void test_wait_thread_sleep_mirrors_timeout(void)
{
    m_wt_parent_steps = 0;
    m_wt_child_steps = 0;

    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, wt_sleep_parent, NULL));

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_wt_parent_steps);
    TEST_ASSERT_EQUAL_INT(1, m_wt_child_steps);
    /* 子协程不在运行链表中，父协程必须代为反映它的定时等待。 */
    TEST_ASSERT_EQUAL_UINT32(100u, kj_pt_runner_next_timeout_ms(&m_runner));

    m_now_ms = 99u;
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_wt_parent_steps);
    TEST_ASSERT_EQUAL_INT(1, m_wt_child_steps);
    TEST_ASSERT_EQUAL_UINT32(1u, kj_pt_runner_next_timeout_ms(&m_runner));

    m_now_ms = 100u;
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(2, m_wt_parent_steps);
    TEST_ASSERT_EQUAL_INT(2, m_wt_child_steps);
    TEST_ASSERT_EQUAL_UINT32(KJ_PT_NO_TIMEOUT, kj_pt_runner_next_timeout_ms(&m_runner));
}

static char wt_yield_child(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    m_wt_child_steps = 1;
    KJ_PT_YIELD(pt);
    m_wt_child_steps = 2;
    KJ_PT_END(pt);
}

static char wt_yield_parent(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    m_wt_parent_steps = 1;
    KJ_PT_WAIT_THREAD(pt, &m_child_pt, wt_yield_child, NULL);
    m_wt_parent_steps = 2;
    KJ_PT_END(pt);
}

static void test_wait_thread_yield_prevents_sleep(void)
{
    m_wt_parent_steps = 0;
    m_wt_child_steps = 0;

    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, wt_yield_parent, NULL));

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_wt_parent_steps);
    TEST_ASSERT_EQUAL_INT(1, m_wt_child_steps);
    /* 子协程让出时，父协程也要立即再次调度。 */
    TEST_ASSERT_EQUAL_UINT32(0u, kj_pt_runner_next_timeout_ms(&m_runner));
    TEST_ASSERT_FALSE(kj_pt_runner_can_sleep(&m_runner));

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(2, m_wt_parent_steps);
    TEST_ASSERT_EQUAL_INT(2, m_wt_child_steps);
    TEST_ASSERT_TRUE(kj_pt_runner_can_sleep(&m_runner));
}

static bool m_wt_cond;
static char wt_cond_child(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    m_wt_child_steps = 1;
    KJ_PT_WAIT_UNTIL(pt, m_wt_cond);
    m_wt_child_steps = 2;
    KJ_PT_END(pt);
}

static char wt_cond_parent(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    m_wt_parent_steps = 1;
    KJ_PT_WAIT_THREAD(pt, &m_child_pt, wt_cond_child, NULL);
    m_wt_parent_steps = 2;
    KJ_PT_END(pt);
}

static void test_wait_thread_condition(void)
{
    m_wt_parent_steps = 0;
    m_wt_child_steps = 0;
    m_wt_cond = false;

    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, wt_cond_parent, NULL));

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_wt_parent_steps);
    TEST_ASSERT_EQUAL_INT(1, m_wt_child_steps);
    /* 条件等待不产生定时需求，与顶层协程一致。 */
    TEST_ASSERT_EQUAL_UINT32(KJ_PT_NO_TIMEOUT, kj_pt_runner_next_timeout_ms(&m_runner));

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_wt_parent_steps);
    TEST_ASSERT_EQUAL_INT(1, m_wt_child_steps);

    m_wt_cond = true;
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(2, m_wt_parent_steps);
    TEST_ASSERT_EQUAL_INT(2, m_wt_child_steps);
}

static int m_wt_loops;

static char wt_restart_child(kj_pt_t *pt, void *ctx)
{
    int *calls = (int *)ctx;

    KJ_PT_BEGIN(pt);
    (*calls)++;
    KJ_PT_END(pt);
}

static char wt_restart_parent(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    for (;;)
    {
        KJ_PT_WAIT_THREAD(pt, &m_child_pt, wt_restart_child, &m_wt_loops);
        KJ_PT_SLEEP_MS(pt, 1u);
    }
    KJ_PT_END(pt);
}

static void test_wait_thread_restarts_each_call(void)
{
    m_wt_loops = 0;

    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, wt_restart_parent, NULL));

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_wt_loops);

    m_now_ms = 1u;
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(2, m_wt_loops);

    m_now_ms = 2u;
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(3, m_wt_loops);
}

static int m_wt_removed_after;

static char wt_remove_child(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    m_wt_child_steps = 1;
    (void)kj_pt_remove(pt);
    KJ_PT_WAIT_UNTIL(pt, false);
    m_wt_child_steps = 2;
    KJ_PT_END(pt);
}

static char wt_remove_parent(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    KJ_PT_WAIT_THREAD(pt, &m_child_pt, wt_remove_child, NULL);
    m_wt_removed_after = 1;
    m_wt_parent_steps = 2;
    KJ_PT_END(pt);
}

static void test_wait_thread_child_removes_self(void)
{
    m_wt_parent_steps = 0;
    m_wt_child_steps = 0;
    m_wt_removed_after = 0;

    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, wt_remove_parent, NULL));

    /* 子协程删除自己等价于调用结束，父协程在同一次 process 内继续。 */
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_wt_child_steps);
    TEST_ASSERT_EQUAL_INT(1, m_wt_removed_after);
    TEST_ASSERT_EQUAL_INT(2, m_wt_parent_steps);
}

static kj_pt_t m_grand_child_pt;
static int m_wt_grand_steps;

static char wt_grand_child(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    m_wt_grand_steps = 1;
    KJ_PT_SLEEP_MS(pt, 50u);
    m_wt_grand_steps = 2;
    KJ_PT_END(pt);
}

static char wt_nested_child(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    m_wt_child_steps = 1;
    KJ_PT_WAIT_THREAD(pt, &m_grand_child_pt, wt_grand_child, NULL);
    m_wt_child_steps = 2;
    KJ_PT_END(pt);
}

static char wt_nested_parent(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    KJ_PT_WAIT_THREAD(pt, &m_child_pt, wt_nested_child, NULL);
    m_wt_parent_steps = 2;
    KJ_PT_END(pt);
}

static void test_wait_thread_nested_mirrors_timeout(void)
{
    m_wt_parent_steps = 0;
    m_wt_child_steps = 0;
    m_wt_grand_steps = 0;

    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, wt_nested_parent, NULL));

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_wt_child_steps);
    TEST_ASSERT_EQUAL_INT(1, m_wt_grand_steps);
    TEST_ASSERT_EQUAL_INT(0, m_wt_parent_steps);
    /* 孙协程的定时等待应逐层镜像到最顶层父协程。 */
    TEST_ASSERT_EQUAL_UINT32(50u, kj_pt_runner_next_timeout_ms(&m_runner));

    m_now_ms = 50u;
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(2, m_wt_grand_steps);
    TEST_ASSERT_EQUAL_INT(2, m_wt_child_steps);
    TEST_ASSERT_EQUAL_INT(2, m_wt_parent_steps);
    TEST_ASSERT_EQUAL_UINT32(KJ_PT_NO_TIMEOUT, kj_pt_runner_next_timeout_ms(&m_runner));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_sleep_ms_and_tickless_timeout);
    RUN_TEST(test_wait_until_condition);
    RUN_TEST(test_wait_until_timeout_expires);
    RUN_TEST(test_wait_until_condition_wins_over_timeout);
    RUN_TEST(test_wait_until_condition_already_true);
    RUN_TEST(test_wait_until_timeout_zero);
    RUN_TEST(test_wait_until_timeout_null_result);
    RUN_TEST(test_remove_current_coroutine);
    RUN_TEST(test_remove_other_coroutine);
    RUN_TEST(test_add_coroutine_from_coroutine);
    RUN_TEST(test_process_reentry_rejected);
    RUN_TEST(test_restart_after_end);
    RUN_TEST(test_same_function_multiple_instances);
    RUN_TEST(test_remove_before_add_takes_effect);
    RUN_TEST(test_add_queue_depth);
    RUN_TEST(test_pool_exhaustion);
    RUN_TEST(test_invalid_parameters);
    RUN_TEST(test_remove_from_wrong_runner);
    RUN_TEST(test_remove_twice_reports_already_exists);
    RUN_TEST(test_next_timeout_uses_minimum);
    RUN_TEST(test_time_wraparound);
    RUN_TEST(test_yield_resumes_next_process);
    RUN_TEST(test_yield_twice_uses_distinct_continuations);
    RUN_TEST(test_suspend_skips_until_resume);
    RUN_TEST(test_resume_from_coroutine);
    RUN_TEST(test_remove_suspended_coroutine);
    RUN_TEST(test_resume_after_remove_is_rejected);
    RUN_TEST(test_resume_from_wrong_runner);
    RUN_TEST(test_can_sleep_reflects_runner_state);
    RUN_TEST(test_wait_thread_sleep_mirrors_timeout);
    RUN_TEST(test_wait_thread_yield_prevents_sleep);
    RUN_TEST(test_wait_thread_condition);
    RUN_TEST(test_wait_thread_restarts_each_call);
    RUN_TEST(test_wait_thread_child_removes_self);
    RUN_TEST(test_wait_thread_nested_mirrors_timeout);
    RUN_TEST(test_lc_above_65535);
    return UNITY_END();
}

/*
 * lc 为 32 位续体的回归测试：用 #line 把后续源码行号抬到 65535 以上。
 * 如果续体退回 uint16_t，等待点行号会被截断，SLEEP_MS 之后无法正确恢复。
 * 这些定义放在 main 之后，避免 #line 影响其它测试的文件行号。
 */
#line 70000 "test_pt.c"

static int m_high_line_steps;

static char high_line_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    m_high_line_steps = 1;
    KJ_PT_SLEEP_MS(pt, 5u);
    m_high_line_steps = 2;
    KJ_PT_YIELD(pt);
    m_high_line_steps = 3;
    KJ_PT_END(pt);
}

static void test_lc_above_65535(void)
{
    m_high_line_steps = 0;

    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, high_line_thread, NULL));

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_high_line_steps);

    m_now_ms = 5u;
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(2, m_high_line_steps);

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(3, m_high_line_steps);
}
