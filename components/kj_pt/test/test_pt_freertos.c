#include "unity.h"

#include "kj_pt.h"

#include "freertos/queue.h"
#include "freertos/semphr.h"

#include <string.h>

/*
 * FreeRTOS 版测试：静态对象创建、wake 信号量、等待超时映射、
 * 协程执行期间不持锁（可嵌套 add/remove）、process 重入拒绝。
 *
 * 桩件在互斥量被重复获取时设置 fake_sema_reentered，因此任何在持锁
 * 状态下执行用户协程的行为都会被测试捕获。
 */

static kj_pt_runner_t m_runner;
static uint64_t m_thread_mem[512];
static uint32_t m_now_ms;
static int m_thread_runs;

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

static char idle_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    m_thread_runs++;
    KJ_PT_WAIT_UNTIL(pt, false);
    KJ_PT_END(pt);
}

void setUp(void)
{
    fake_sema_reset();
    fake_queue_reset();
    memset(&m_runner, 0, sizeof(m_runner));
    m_now_ms = 0u;
    m_thread_runs = 0;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_pt_runner_init(&m_runner,
                                                      m_thread_mem,
                                                      (uint32_t)sizeof(m_thread_mem),
                                                      test_tick,
                                                      NULL));
}

void tearDown(void)
{
}

static void test_init_creates_static_objects(void)
{
    TEST_ASSERT_NOT_NULL(m_runner.lock);
    TEST_ASSERT_NOT_NULL(m_runner.wake);
    TEST_ASSERT_EQUAL_PTR(&m_runner.lock_control, m_runner.lock);
    TEST_ASSERT_EQUAL_PTR(&m_runner.wake_control, m_runner.wake);
    TEST_ASSERT_EQUAL_INT(1, m_runner.lock_control.kind);
    TEST_ASSERT_EQUAL_INT(0, m_runner.wake_control.kind);
    TEST_ASSERT_EQUAL_INT(0, m_runner.wake_control.count);

    /* runner 互斥量 + pool 互斥量，1 个二值 wake 信号量。 */
    TEST_ASSERT_EQUAL_INT(2, fake_sema_mutex_create_calls);
    TEST_ASSERT_EQUAL_INT(1, fake_sema_binary_create_calls);
    TEST_ASSERT_EQUAL_INT(1, fake_queue_create_calls);
    TEST_ASSERT_EQUAL_UINT32((uint32_t)KJ_PT_CONFIG_ADD_QUEUE_DEPTH,
                             (uint32_t)fake_queue_last_item_count);
    TEST_ASSERT_EQUAL_UINT32((uint32_t)sizeof(kj_pt_t *),
                             (uint32_t)fake_queue_last_item_size);
    TEST_ASSERT_EQUAL_PTR(m_runner.add_queue_storage.bytes,
                          fake_queue_last_storage);
}

static void test_invalid_init_does_not_create(void)
{
    kj_pt_runner_t runner;
    uint64_t mem[64];
    uint8_t misaligned[(sizeof(uint64_t) * 4u) + 1u];
    uint32_t entry_size = kj_pt_thread_entry_size();

    memset(&runner, 0, sizeof(runner));
    fake_sema_reset();
    fake_queue_reset();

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

    TEST_ASSERT_EQUAL_INT(0, fake_sema_mutex_create_calls);
    TEST_ASSERT_EQUAL_INT(0, fake_sema_binary_create_calls);
    TEST_ASSERT_EQUAL_INT(0, fake_queue_create_calls);
    TEST_ASSERT_NULL(runner.lock);
    TEST_ASSERT_NULL(runner.wake);
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_STATE, kj_pt_runner_process(&runner, NULL));
    TEST_ASSERT_FALSE(kj_pt_runner_can_sleep(&runner));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL, kj_pt_runner_resume(&runner, NULL));
    TEST_ASSERT_FALSE(kj_pt_runner_can_sleep(NULL));
}

static void test_add_and_remove_wake(void)
{
    kj_pt_t *pt;

    fake_sema_reset();

    pt = add_ok(&m_runner, idle_thread, NULL);
    TEST_ASSERT_NOT_NULL(pt);
    TEST_ASSERT_EQUAL_INT(1, m_runner.wake_control.count);

    kj_pt_runner_wait(&m_runner, 0u);
    TEST_ASSERT_EQUAL_INT(0, m_runner.wake_control.count);

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_thread_runs);

    /* remove 只设置标记并唤醒，协程在下一次 process 开始时被摘除。 */
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_pt_runner_remove(&m_runner, pt));
    TEST_ASSERT_EQUAL_INT(1, m_runner.wake_control.count);

    TEST_ASSERT_FALSE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_thread_runs);
}

static void test_wait_timeout_mapping(void)
{
    fake_sema_reset();

    kj_pt_runner_wait(&m_runner, 0u);
    TEST_ASSERT_EQUAL_UINT32(0u, fake_sema_last_take_timeout);

    kj_pt_runner_wake(&m_runner);
    TEST_ASSERT_EQUAL_INT(1, m_runner.wake_control.count);
    kj_pt_runner_wait(&m_runner, 250u);
    TEST_ASSERT_EQUAL_UINT32((uint32_t)pdMS_TO_TICKS(250u),
                             (uint32_t)fake_sema_last_take_timeout);
    TEST_ASSERT_EQUAL_INT(0, m_runner.wake_control.count);

    kj_pt_runner_wait(&m_runner, KJ_PT_NO_TIMEOUT);
    TEST_ASSERT_EQUAL_UINT32((uint32_t)portMAX_DELAY,
                             (uint32_t)fake_sema_last_take_timeout);
}

static bool m_add_from_thread_ok;
static int m_add_reentered;

static char child_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    KJ_PT_WAIT_UNTIL(pt, false);
    KJ_PT_END(pt);
}

static char parent_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    {
        kj_pt_t *child = NULL;

        m_add_from_thread_ok = (kj_pt_runner_add(pt->runner, child_thread, NULL, &child) == KJ_OK);
    }
    m_add_reentered = fake_sema_reentered;
    KJ_PT_WAIT_UNTIL(pt, false);
    KJ_PT_END(pt);
}

static void test_coroutine_can_add_without_lock_reentry(void)
{
    fake_sema_reset();
    m_add_from_thread_ok = false;
    m_add_reentered = -1;

    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, parent_thread, NULL));
    TEST_ASSERT_TRUE(process_ok(&m_runner));

    TEST_ASSERT_TRUE(m_add_from_thread_ok);
    TEST_ASSERT_EQUAL_INT(0, m_add_reentered);
    TEST_ASSERT_EQUAL_INT(0, m_runner.lock_control.depth);
    TEST_ASSERT_EQUAL_INT(0, m_runner.thread_pool.mutex_control.depth);

    /* 子协程已入队，下一次 process 才进入运行链表。 */
    TEST_ASSERT_EQUAL_UINT32(1u, (uint32_t)m_runner.add_queue.control.count);
}

static int m_self_steps;
static bool m_self_remove_ok;
static int m_self_reentered;

static char self_remove_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    m_self_steps = 1;
    m_self_remove_ok = (kj_pt_remove(pt) == KJ_OK);
    m_self_reentered = fake_sema_reentered;
    m_self_steps = 2;
    KJ_PT_WAIT_UNTIL(pt, false);
    KJ_PT_END(pt);
}

static void test_remove_current_coroutine(void)
{
    fake_sema_reset();
    m_self_steps = 0;
    m_self_remove_ok = false;
    m_self_reentered = -1;

    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, self_remove_thread, NULL));
    TEST_ASSERT_FALSE(process_ok(&m_runner));

    TEST_ASSERT_EQUAL_INT(2, m_self_steps);
    TEST_ASSERT_TRUE(m_self_remove_ok);
    TEST_ASSERT_EQUAL_INT(0, m_self_reentered);
    TEST_ASSERT_EQUAL_INT(0, m_runner.lock_control.depth);
}

static kj_ret_t m_inner_process_ret;
static int m_inner_reentered;

static char reentry_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    m_inner_process_ret = kj_pt_runner_process(pt->runner, NULL);
    m_inner_reentered = fake_sema_reentered;
    KJ_PT_WAIT_UNTIL(pt, false);
    KJ_PT_END(pt);
}

static void test_process_reentry_rejected(void)
{
    fake_sema_reset();
    m_inner_process_ret = KJ_OK;
    m_inner_reentered = -1;

    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, reentry_thread, NULL));
    TEST_ASSERT_TRUE(process_ok(&m_runner));

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_BUSY, m_inner_process_ret);
    TEST_ASSERT_EQUAL_INT(0, m_inner_reentered);
    TEST_ASSERT_EQUAL_INT(0, m_runner.lock_control.depth);
}

static void test_add_queue_full(void)
{
    kj_pt_t *pts[KJ_PT_CONFIG_ADD_QUEUE_DEPTH];
    int i;

    fake_sema_reset();
    fake_queue_reset();

    for (i = 0; i < (int)KJ_PT_CONFIG_ADD_QUEUE_DEPTH; i++)
    {
        pts[i] = add_ok(&m_runner, idle_thread, NULL);
        TEST_ASSERT_NOT_NULL(pts[i]);
    }

    {
        kj_pt_t *overflow = NULL;

        TEST_ASSERT_EQUAL_UINT32(KJ_ERR_BUSY,
            kj_pt_runner_add(&m_runner, idle_thread, NULL, &overflow));
        TEST_ASSERT_NULL(overflow);
    }
    TEST_ASSERT_EQUAL_UINT32(0u, (uint32_t)fake_queue_last_send_timeout);

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT((int)KJ_PT_CONFIG_ADD_QUEUE_DEPTH, m_thread_runs);

    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, idle_thread, NULL));
}

static void test_remove_before_add_applies(void)
{
    kj_pt_t *pt;

    fake_sema_reset();
    m_thread_runs = 0;

    pt = add_ok(&m_runner, idle_thread, NULL);
    TEST_ASSERT_NOT_NULL(pt);
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_pt_runner_remove(&m_runner, pt));

    TEST_ASSERT_FALSE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(0, m_thread_runs);
}

static int m_fr_yield_steps;

static char fr_yield_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    m_fr_yield_steps = 1;
    KJ_PT_YIELD(pt);
    m_fr_yield_steps = 2;
    KJ_PT_END(pt);
}

static void test_yield_sets_timeout_zero(void)
{
    m_fr_yield_steps = 0;

    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, fr_yield_thread, NULL));
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_fr_yield_steps);
    TEST_ASSERT_EQUAL_UINT32(0u, kj_pt_runner_next_timeout_ms(&m_runner));
    TEST_ASSERT_FALSE(kj_pt_runner_can_sleep(&m_runner));
    TEST_ASSERT_EQUAL_INT(0, m_runner.lock_control.depth);

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(2, m_fr_yield_steps);
    TEST_ASSERT_TRUE(kj_pt_runner_can_sleep(&m_runner));
}

static int m_fr_suspend_steps;

static char fr_suspend_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    m_fr_suspend_steps = 1;
    KJ_PT_SUSPEND(pt);
    m_fr_suspend_steps = 2;
    KJ_PT_END(pt);
}

static void test_suspend_and_resume_from_other_task(void)
{
    kj_pt_t *pt;

    fake_sema_reset();
    m_fr_suspend_steps = 0;

    pt = add_ok(&m_runner, fr_suspend_thread, NULL);
    TEST_ASSERT_NOT_NULL(pt);
    /* 消费 add 产生的 wake 信号量。 */
    kj_pt_runner_wait(&m_runner, 0u);
    TEST_ASSERT_EQUAL_INT(0, m_runner.wake_control.count);

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_fr_suspend_steps);
    TEST_ASSERT_TRUE(kj_pt_runner_can_sleep(&m_runner));

    /* 挂起期间 process 跳过协程。 */
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_fr_suspend_steps);

    /* 模拟另一个任务恢复：加锁、清标志、给出 wake 信号量。 */
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_pt_runner_resume(&m_runner, pt));
    TEST_ASSERT_EQUAL_INT(1, m_runner.wake_control.count);
    TEST_ASSERT_EQUAL_INT(0, m_runner.lock_control.depth);
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_STATE, kj_pt_runner_resume(&m_runner, pt));

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(2, m_fr_suspend_steps);
}

static kj_pt_t *m_fr_guard_pt;
static bool m_fr_resume_ok;
static int m_fr_reentered;

static char fr_resumer_thread(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    m_fr_resume_ok = (kj_pt_runner_resume(pt->runner, m_fr_guard_pt) == KJ_OK);
    m_fr_reentered = fake_sema_reentered;
    KJ_PT_WAIT_UNTIL(pt, false);
    KJ_PT_END(pt);
}

static void test_resume_inside_coroutine_without_lock_reentry(void)
{
    fake_sema_reset();
    m_fr_resume_ok = false;
    m_fr_reentered = -1;
    m_fr_suspend_steps = 0;

    m_fr_guard_pt = add_ok(&m_runner, fr_suspend_thread, NULL);
    TEST_ASSERT_NOT_NULL(m_fr_guard_pt);
    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, fr_resumer_thread, NULL));

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_TRUE(m_fr_resume_ok);
    TEST_ASSERT_EQUAL_INT(0, m_fr_reentered);
    TEST_ASSERT_EQUAL_INT(0, m_runner.lock_control.depth);
    TEST_ASSERT_EQUAL_INT(1, m_fr_suspend_steps);

    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(2, m_fr_suspend_steps);
}

static kj_pt_t m_fr_child_pt;
static int m_fr_child_steps;
static int m_fr_parent_steps;

static char fr_nested_child(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    m_fr_child_steps = 1;
    KJ_PT_SLEEP_MS(pt, 30u);
    m_fr_child_steps = 2;
    KJ_PT_END(pt);
}

static char fr_nested_parent(kj_pt_t *pt, void *ctx)
{
    (void)ctx;

    KJ_PT_BEGIN(pt);
    m_fr_parent_steps = 1;
    KJ_PT_WAIT_THREAD(pt, &m_fr_child_pt, fr_nested_child, NULL);
    m_fr_parent_steps = 2;
    KJ_PT_END(pt);
}

static void test_nested_thread_without_lock_reentry(void)
{
    fake_sema_reset();
    m_fr_child_steps = 0;
    m_fr_parent_steps = 0;

    TEST_ASSERT_NOT_NULL(add_ok(&m_runner, fr_nested_parent, NULL));

    /* 子协程在 process 内执行，而 process 不持有 runner 互斥量。 */
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(1, m_fr_parent_steps);
    TEST_ASSERT_EQUAL_INT(1, m_fr_child_steps);
    TEST_ASSERT_EQUAL_INT(0, fake_sema_reentered);
    TEST_ASSERT_EQUAL_INT(0, m_runner.lock_control.depth);
    TEST_ASSERT_EQUAL_UINT32(30u, kj_pt_runner_next_timeout_ms(&m_runner));

    m_now_ms = 30u;
    TEST_ASSERT_TRUE(process_ok(&m_runner));
    TEST_ASSERT_EQUAL_INT(2, m_fr_child_steps);
    TEST_ASSERT_EQUAL_INT(2, m_fr_parent_steps);
    TEST_ASSERT_EQUAL_INT(0, fake_sema_reentered);
    TEST_ASSERT_EQUAL_INT(0, m_runner.lock_control.depth);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_init_creates_static_objects);
    RUN_TEST(test_invalid_init_does_not_create);
    RUN_TEST(test_add_and_remove_wake);
    RUN_TEST(test_wait_timeout_mapping);
    RUN_TEST(test_coroutine_can_add_without_lock_reentry);
    RUN_TEST(test_remove_current_coroutine);
    RUN_TEST(test_process_reentry_rejected);
    RUN_TEST(test_add_queue_full);
    RUN_TEST(test_remove_before_add_applies);
    RUN_TEST(test_yield_sets_timeout_zero);
    RUN_TEST(test_suspend_and_resume_from_other_task);
    RUN_TEST(test_resume_inside_coroutine_without_lock_reentry);
    RUN_TEST(test_nested_thread_without_lock_reentry);
    return UNITY_END();
}
