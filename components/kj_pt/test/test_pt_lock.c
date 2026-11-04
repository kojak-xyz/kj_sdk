#include "unity.h"

#include <stdint.h>
#include <string.h>

/*
 * 裸机版锁注入和低功耗空闲钩子测试。
 *
 * 直接包含实现源文件，以便在配置头之前替换 KJ_PT_CONFIG_LOCK/UNLOCK 和
 * KJ_PT_CONFIG_IDLE。锁实现记录嵌套深度：组件在执行协程时不持有 runner 锁，
 * 所以协程内部的 add/remove 不应造成嵌套。
 */

typedef struct
{
    int lock_count;
    int unlock_count;
    int depth;
    int max_depth;
} lock_stat_t;

static int m_null_lock;
static lock_stat_t m_lock_a;
static lock_stat_t m_lock_b;

static void test_lock(void *ctx)
{
    lock_stat_t *stat = (lock_stat_t *)ctx;

    if (stat == NULL)
    {
        m_null_lock++;
        return;
    }

    stat->lock_count++;
    stat->depth++;
    if (stat->depth > stat->max_depth)
    {
        stat->max_depth = stat->depth;
    }
}

static void test_unlock(void *ctx)
{
    lock_stat_t *stat = (lock_stat_t *)ctx;

    if (stat == NULL)
    {
        m_null_lock++;
        return;
    }

    stat->unlock_count++;
    stat->depth--;
}

#define KJ_PT_CONFIG_LOCK(runner) test_lock((runner)->lock_ctx)
#define KJ_PT_CONFIG_UNLOCK(runner) test_unlock((runner)->lock_ctx)

static uint32_t m_idle_ms;
static int m_idle_calls;

static void test_idle(uint32_t timeout_ms)
{
    m_idle_calls++;
    m_idle_ms = timeout_ms;
}

#define KJ_PT_CONFIG_IDLE(timeout_ms) test_idle(timeout_ms)

#include "../src/kj_pt.c"

static kj_pt_runner_t m_runner;
static uint64_t m_thread_mem[128];

static uint32_t zero_tick(void *ctx)
{
    (void)ctx;
    return 0u;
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

static void reset_stat(lock_stat_t *stat)
{
    memset(stat, 0, sizeof(*stat));
}

void setUp(void)
{
    memset(&m_runner, 0, sizeof(m_runner));
    reset_stat(&m_lock_a);
    reset_stat(&m_lock_b);
    m_null_lock = 0;
    m_idle_calls = 0;
    m_idle_ms = 0u;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_pt_runner_init(&m_runner,
                                                      m_thread_mem,
                                                      (uint32_t)sizeof(m_thread_mem),
                                                      zero_tick,
                                                      NULL));
    TEST_ASSERT_EQUAL_INT(0, m_null_lock);
    m_runner.lock_ctx = &m_lock_a;
}

void tearDown(void)
{
}

static int m_nested_ops;
static bool m_nested_add_ok;

static char nested_child_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    KJ_PT_WAIT_UNTIL(pt, false);
    KJ_PT_END(pt);
}

static char nested_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    {
        kj_pt_t *child = NULL;

        m_nested_add_ok = (kj_pt_runner_add(pt->runner, nested_child_thread, NULL, &child) == KJ_OK);
    }
    (void)kj_pt_remove(pt);
    m_nested_ops++;
    KJ_PT_WAIT_UNTIL(pt, false);
    KJ_PT_END(pt);
}

static void test_init_does_not_lock(void)
{
    kj_pt_runner_t runner;
    uint64_t mem[64];

    memset(&runner, 0, sizeof(runner));
    reset_stat(&m_lock_a);
    runner.lock_ctx = &m_lock_a;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_pt_runner_init(&runner,
                                                      mem,
                                                      (uint32_t)sizeof(mem),
                                                      zero_tick,
                                                      NULL));
    TEST_ASSERT_EQUAL_INT(0, m_lock_a.lock_count);
    TEST_ASSERT_EQUAL_INT(0, m_lock_a.unlock_count);
    TEST_ASSERT_EQUAL_INT(0, m_null_lock);
    TEST_ASSERT_EQUAL_PTR(&m_lock_a, runner.lock_ctx);
}

static void test_operations_do_not_nest_lock(void)
{
    kj_pt_t *pt;

    m_nested_ops = 0;
    m_nested_add_ok = false;

    pt = add_ok(&m_runner, nested_thread, NULL);
    TEST_ASSERT_NOT_NULL(pt);
    TEST_ASSERT_EQUAL_INT(1, m_lock_a.lock_count);
    TEST_ASSERT_EQUAL_INT(1, m_lock_a.unlock_count);

    /* 父协程删除自己；子协程的 add 还在队列中，因此链表为空。 */
    TEST_ASSERT_FALSE(process_ok(&m_runner));
    TEST_ASSERT_TRUE(m_nested_add_ok);
    TEST_ASSERT_EQUAL_INT(1, m_nested_ops);

    /* process 开始和结束各加锁一次；协程内部的 add/remove 在锁外。 */
    TEST_ASSERT_EQUAL_INT(1, m_lock_a.max_depth);

    TEST_ASSERT_EQUAL_UINT32(KJ_PT_NO_TIMEOUT, kj_pt_runner_next_timeout_ms(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_lock_a.max_depth);
    TEST_ASSERT_EQUAL_INT(m_lock_a.lock_count, m_lock_a.unlock_count);
    TEST_ASSERT_EQUAL_INT(0, m_lock_a.depth);
    TEST_ASSERT_EQUAL_INT(0, m_null_lock);
}

static void test_per_instance_lock_context(void)
{
    kj_pt_runner_t other;
    uint64_t other_mem[64];
    kj_pt_t *pt;

    memset(&other, 0, sizeof(other));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_pt_runner_init(&other,
                                                      other_mem,
                                                      (uint32_t)sizeof(other_mem),
                                                      zero_tick,
                                                      NULL));
    other.lock_ctx = &m_lock_b;

    reset_stat(&m_lock_a);
    reset_stat(&m_lock_b);

    pt = add_ok(&m_runner, nested_child_thread, NULL);
    TEST_ASSERT_NOT_NULL(pt);
    TEST_ASSERT_TRUE(m_lock_a.lock_count > 0);
    TEST_ASSERT_EQUAL_INT(0, m_lock_b.lock_count);

    reset_stat(&m_lock_a);
    TEST_ASSERT_NOT_NULL(add_ok(&other, nested_child_thread, NULL));
    TEST_ASSERT_EQUAL_INT(0, m_lock_a.lock_count);
    TEST_ASSERT_TRUE(m_lock_b.lock_count > 0);

    TEST_ASSERT_TRUE(process_ok(&other));
    TEST_ASSERT_EQUAL_INT(m_lock_b.lock_count, m_lock_b.unlock_count);
    TEST_ASSERT_EQUAL_INT(1, m_lock_b.max_depth);
}

static void test_idle_hook_and_wake(void)
{
    kj_pt_runner_wait(&m_runner, 123u);
    TEST_ASSERT_EQUAL_INT(1, m_idle_calls);
    TEST_ASSERT_EQUAL_UINT32(123u, m_idle_ms);

    kj_pt_runner_wake(&m_runner);
    kj_pt_runner_wait(&m_runner, 456u);
    TEST_ASSERT_EQUAL_INT(1, m_idle_calls);

    kj_pt_runner_wait(&m_runner, KJ_PT_NO_TIMEOUT);
    TEST_ASSERT_EQUAL_INT(2, m_idle_calls);
    TEST_ASSERT_EQUAL_UINT32(KJ_PT_NO_TIMEOUT, m_idle_ms);
}

static char guard_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    KJ_PT_SUSPEND(pt);
    KJ_PT_WAIT_UNTIL(pt, false);
    KJ_PT_END(pt);
}

static void test_resume_locks_runner(void)
{
    kj_pt_t *pt;

    pt = add_ok(&m_runner, guard_thread, NULL);
    TEST_ASSERT_NOT_NULL(pt);
    TEST_ASSERT_TRUE(process_ok(&m_runner));

    reset_stat(&m_lock_a);
    m_runner.wake_pending = 0u;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_pt_runner_resume(&m_runner, pt));
    TEST_ASSERT_EQUAL_INT(1, m_lock_a.lock_count);
    TEST_ASSERT_EQUAL_INT(1, m_lock_a.unlock_count);
    TEST_ASSERT_EQUAL_INT(1, m_lock_a.max_depth);
    TEST_ASSERT_EQUAL_INT(0, m_lock_a.depth);
    TEST_ASSERT_EQUAL_UINT8(1u, m_runner.wake_pending);

    /* 未挂起时 resume 是空操作，但仍正常加锁/解锁。 */
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_STATE, kj_pt_runner_resume(&m_runner, pt));
    TEST_ASSERT_EQUAL_INT(2, m_lock_a.lock_count);
    TEST_ASSERT_EQUAL_INT(1, m_lock_a.max_depth);

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_lock_a.max_depth);
    TEST_ASSERT_EQUAL_INT(0, m_null_lock);
}

static kj_pt_t *m_guard_pt;

static char resume_inside_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    (void)kj_pt_runner_resume(pt->runner, m_guard_pt);
    KJ_PT_WAIT_UNTIL(pt, false);
    KJ_PT_END(pt);
}

static void test_resume_inside_coroutine_does_not_nest_lock(void)
{
    m_guard_pt = add_ok(&m_runner, guard_thread, NULL);
    TEST_ASSERT_NOT_NULL(m_guard_pt);
    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, resume_inside_thread, NULL));

    reset_stat(&m_lock_a);
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_lock_a.max_depth);
    TEST_ASSERT_EQUAL_INT(0, m_lock_a.depth);
    TEST_ASSERT_EQUAL_INT(0, m_null_lock);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_init_does_not_lock);
    RUN_TEST(test_operations_do_not_nest_lock);
    RUN_TEST(test_per_instance_lock_context);
    RUN_TEST(test_idle_hook_and_wake);
    RUN_TEST(test_resume_locks_runner);
    RUN_TEST(test_resume_inside_coroutine_does_not_nest_lock);
    return UNITY_END();
}
