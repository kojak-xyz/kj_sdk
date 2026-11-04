#include "unity.h"

/*
 * 锁注入测试。
 *
 * 直接包含实现源文件，以便把 KJ_POOL_CONFIG_LOCK/UNLOCK 替换成测试用的
 * 计数器。宏通过 pool->lock_ctx 取当前实例的上下文，用来验证按实例加锁。
 * 组件的正常构建不会这样做。
 */

static int m_lock_count;
static int m_unlock_count;
static void *m_last_lock_ctx;
static void *m_last_unlock_ctx;

static void test_lock(void *ctx)
{
    m_lock_count++;
    m_last_lock_ctx = ctx;
}

static void test_unlock(void *ctx)
{
    m_unlock_count++;
    m_last_unlock_ctx = ctx;
}

#define KJ_POOL_CONFIG_LOCK(pool) test_lock((pool)->lock_ctx)
#define KJ_POOL_CONFIG_UNLOCK(pool) test_unlock((pool)->lock_ctx)

#include "../src/kj_pool.c"

#define TEST_ENTRY_COUNT 4u
#define TEST_ENTRY_SIZE  16u

static kj_pool_t m_pool;
static uint8_t m_mem[TEST_ENTRY_COUNT * TEST_ENTRY_SIZE];

static int m_ctx_a;
static int m_ctx_b;

void setUp(void)
{
    m_lock_count = 0;
    m_unlock_count = 0;
    m_last_lock_ctx = NULL;
    m_last_unlock_ctx = NULL;
}

void tearDown(void)
{
}

static void *get_ok(kj_pool_t *pool)
{
    void *entry = NULL;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_pool_get(pool, &entry));
    TEST_ASSERT_NOT_NULL(entry);

    return entry;
}

static void assert_get_empty(kj_pool_t *pool)
{
    void *entry = NULL;

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NO_MEM, kj_pool_get(pool, &entry));
    TEST_ASSERT_NULL(entry);
}

static void test_init_does_not_lock_and_keeps_lock_ctx(void)
{
    m_pool.lock_ctx = &m_ctx_a;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
                             kj_pool_init(&m_pool, m_mem, TEST_ENTRY_SIZE, TEST_ENTRY_COUNT));
    TEST_ASSERT_EQUAL_INT(0, m_lock_count);
    TEST_ASSERT_EQUAL_INT(0, m_unlock_count);
    TEST_ASSERT_TRUE(m_pool.lock_ctx == &m_ctx_a);
}

static void test_successful_get_locks_once(void)
{
    m_pool.lock_ctx = &m_ctx_a;
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
                             kj_pool_init(&m_pool, m_mem, TEST_ENTRY_SIZE, TEST_ENTRY_COUNT));

    (void)get_ok(&m_pool);
    TEST_ASSERT_EQUAL_INT(1, m_lock_count);
    TEST_ASSERT_EQUAL_INT(1, m_unlock_count);
    TEST_ASSERT_TRUE(m_last_lock_ctx == &m_ctx_a);
    TEST_ASSERT_TRUE(m_last_unlock_ctx == &m_ctx_a);
}

static void test_empty_get_still_locks_once(void)
{
    uint32_t index;

    m_pool.lock_ctx = &m_ctx_a;
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
                             kj_pool_init(&m_pool, m_mem, TEST_ENTRY_SIZE, TEST_ENTRY_COUNT));

    for (index = 0u; index < TEST_ENTRY_COUNT; ++index)
    {
        (void)get_ok(&m_pool);
    }

    m_lock_count = 0;
    m_unlock_count = 0;

    assert_get_empty(&m_pool);
    TEST_ASSERT_EQUAL_INT(1, m_lock_count);
    TEST_ASSERT_EQUAL_INT(1, m_unlock_count);
}

static void test_put_locks_once(void)
{
    void *entry;

    m_pool.lock_ctx = &m_ctx_a;
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
                             kj_pool_init(&m_pool, m_mem, TEST_ENTRY_SIZE, TEST_ENTRY_COUNT));
    entry = get_ok(&m_pool);
    TEST_ASSERT_NOT_NULL(entry);

    m_lock_count = 0;
    m_unlock_count = 0;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_pool_put(&m_pool, entry));
    TEST_ASSERT_EQUAL_INT(1, m_lock_count);
    TEST_ASSERT_EQUAL_INT(1, m_unlock_count);
    TEST_ASSERT_TRUE(m_last_lock_ctx == &m_ctx_a);
    TEST_ASSERT_TRUE(m_last_unlock_ctx == &m_ctx_a);
}

static void test_invalid_put_still_locks_once(void)
{
    m_pool.lock_ctx = &m_ctx_a;
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
                             kj_pool_init(&m_pool, m_mem, TEST_ENTRY_SIZE, TEST_ENTRY_COUNT));

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_PARAM, kj_pool_put(&m_pool, (void *)&m_mem[1]));
    TEST_ASSERT_EQUAL_INT(1, m_lock_count);
    TEST_ASSERT_EQUAL_INT(1, m_unlock_count);
}

static void test_double_put_still_locks_once(void)
{
    void *entry;

    m_pool.lock_ctx = &m_ctx_a;
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
                             kj_pool_init(&m_pool, m_mem, TEST_ENTRY_SIZE, TEST_ENTRY_COUNT));
    entry = get_ok(&m_pool);
    TEST_ASSERT_NOT_NULL(entry);

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_pool_put(&m_pool, entry));

    m_lock_count = 0;
    m_unlock_count = 0;

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_ALREADY_EXISTS, kj_pool_put(&m_pool, entry));
    TEST_ASSERT_EQUAL_INT(1, m_lock_count);
    TEST_ASSERT_EQUAL_INT(1, m_unlock_count);
}

static void test_null_args_do_not_lock(void)
{
    void *entry = m_mem;

    m_pool.lock_ctx = &m_ctx_a;
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
                             kj_pool_init(&m_pool, m_mem, TEST_ENTRY_SIZE, TEST_ENTRY_COUNT));

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL, kj_pool_get(NULL, &entry));
    TEST_ASSERT_NULL(entry);
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL, kj_pool_put(NULL, m_mem));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL, kj_pool_put(&m_pool, NULL));

    TEST_ASSERT_EQUAL_INT(0, m_lock_count);
    TEST_ASSERT_EQUAL_INT(0, m_unlock_count);
}

static void test_each_pool_uses_its_own_lock_ctx(void)
{
    kj_pool_t other_pool;
    uint8_t other_mem[TEST_ENTRY_COUNT * TEST_ENTRY_SIZE];

    m_pool.lock_ctx = &m_ctx_a;
    other_pool.lock_ctx = &m_ctx_b;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
                             kj_pool_init(&m_pool, m_mem, TEST_ENTRY_SIZE, TEST_ENTRY_COUNT));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
                             kj_pool_init(&other_pool,
                                          other_mem,
                                          TEST_ENTRY_SIZE,
                                          TEST_ENTRY_COUNT));

    m_lock_count = 0;
    m_unlock_count = 0;

    (void)get_ok(&m_pool);
    TEST_ASSERT_TRUE(m_last_lock_ctx == &m_ctx_a);

    (void)get_ok(&other_pool);
    TEST_ASSERT_TRUE(m_last_lock_ctx == &m_ctx_b);
    TEST_ASSERT_EQUAL_INT(2, m_lock_count);
    TEST_ASSERT_EQUAL_INT(2, m_unlock_count);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_init_does_not_lock_and_keeps_lock_ctx);
    RUN_TEST(test_successful_get_locks_once);
    RUN_TEST(test_empty_get_still_locks_once);
    RUN_TEST(test_put_locks_once);
    RUN_TEST(test_invalid_put_still_locks_once);
    RUN_TEST(test_double_put_still_locks_once);
    RUN_TEST(test_null_args_do_not_lock);
    RUN_TEST(test_each_pool_uses_its_own_lock_ctx);
    return UNITY_END();
}
