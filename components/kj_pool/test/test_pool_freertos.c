#include "unity.h"
#include "kj_pool.h"

#include <string.h>

#define TEST_ENTRY_COUNT 4u
#define TEST_ENTRY_SIZE  16u

static uint8_t m_mem[TEST_ENTRY_COUNT * TEST_ENTRY_SIZE];

void setUp(void)
{
    fake_sema_reset();
    memset(m_mem, 0, sizeof(m_mem));
}

void tearDown(void)
{
}

static void init_ok(kj_pool_t *pool)
{
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
                             kj_pool_init(pool, m_mem, TEST_ENTRY_SIZE, TEST_ENTRY_COUNT));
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

static void test_init_creates_static_mutex(void)
{
    kj_pool_t pool;

    memset(&pool, 0, sizeof(pool));

    init_ok(&pool);
    TEST_ASSERT_EQUAL_INT(1, fake_sema_create_calls);
    TEST_ASSERT_TRUE(fake_sema_last_created == &pool.mutex_control);
    TEST_ASSERT_TRUE(pool.mutex == &pool.mutex_control);
    TEST_ASSERT_EQUAL_UINT32(TEST_ENTRY_COUNT, pool.entry_count);
}

static void test_init_rejects_invalid_args_without_creating_mutex(void)
{
    kj_pool_t pool;

    memset(&pool, 0, sizeof(pool));

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL,
        kj_pool_init(NULL, m_mem, TEST_ENTRY_SIZE, TEST_ENTRY_COUNT));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL,
        kj_pool_init(&pool, NULL, TEST_ENTRY_SIZE, TEST_ENTRY_COUNT));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_LENGTH,
        kj_pool_init(&pool, m_mem, 0u, TEST_ENTRY_COUNT));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_PARAM,
        kj_pool_init(&pool, m_mem, TEST_ENTRY_SIZE, 0u));

    TEST_ASSERT_EQUAL_INT(0, fake_sema_create_calls);
}

static void test_get_and_put_are_protected(void)
{
    kj_pool_t pool;
    void *entries[TEST_ENTRY_COUNT];
    uint32_t index;

    memset(&pool, 0, sizeof(pool));
    init_ok(&pool);

    for (index = 0u; index < TEST_ENTRY_COUNT; ++index)
    {
        entries[index] = get_ok(&pool);
    }

    assert_get_empty(&pool);
    TEST_ASSERT_EQUAL_INT(TEST_ENTRY_COUNT + 1, fake_sema_take_calls);
    TEST_ASSERT_EQUAL_INT(TEST_ENTRY_COUNT + 1, fake_sema_give_calls);
    TEST_ASSERT_EQUAL_UINT32((uint32_t)portMAX_DELAY,
                             (uint32_t)fake_sema_last_take_timeout);

    for (index = 0u; index < TEST_ENTRY_COUNT; ++index)
    {
        TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_pool_put(&pool, entries[index]));
    }

    TEST_ASSERT_EQUAL_INT((TEST_ENTRY_COUNT * 2) + 1, fake_sema_take_calls);
    TEST_ASSERT_EQUAL_INT((TEST_ENTRY_COUNT * 2) + 1, fake_sema_give_calls);
}

static void test_put_rejects_invalid_entry_and_unlocks(void)
{
    kj_pool_t pool;

    memset(&pool, 0, sizeof(pool));
    init_ok(&pool);

    fake_sema_take_calls = 0;
    fake_sema_give_calls = 0;

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_PARAM, kj_pool_put(&pool, (void *)&m_mem[1]));
    TEST_ASSERT_EQUAL_INT(1, fake_sema_take_calls);
    TEST_ASSERT_EQUAL_INT(1, fake_sema_give_calls);
}

static void test_double_put_is_rejected_and_unlocks(void)
{
    kj_pool_t pool;
    void *entry;

    memset(&pool, 0, sizeof(pool));
    init_ok(&pool);

    entry = get_ok(&pool);

    fake_sema_take_calls = 0;
    fake_sema_give_calls = 0;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_pool_put(&pool, entry));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_ALREADY_EXISTS, kj_pool_put(&pool, entry));
    TEST_ASSERT_EQUAL_INT(2, fake_sema_take_calls);
    TEST_ASSERT_EQUAL_INT(2, fake_sema_give_calls);
}

static void test_uninitialized_pool_fails_without_locking(void)
{
    kj_pool_t pool;
    void *entry = m_mem;

    memset(&pool, 0, sizeof(pool));

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_STATE, kj_pool_get(&pool, &entry));
    TEST_ASSERT_NULL(entry);
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_STATE, kj_pool_put(&pool, m_mem));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL, kj_pool_put(&pool, NULL));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL, kj_pool_get(NULL, &entry));

    TEST_ASSERT_EQUAL_INT(0, fake_sema_take_calls);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_init_creates_static_mutex);
    RUN_TEST(test_init_rejects_invalid_args_without_creating_mutex);
    RUN_TEST(test_get_and_put_are_protected);
    RUN_TEST(test_put_rejects_invalid_entry_and_unlocks);
    RUN_TEST(test_double_put_is_rejected_and_unlocks);
    RUN_TEST(test_uninitialized_pool_fails_without_locking);
    return UNITY_END();
}
