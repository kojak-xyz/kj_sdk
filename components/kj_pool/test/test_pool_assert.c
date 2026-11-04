#include "unity.h"

#include <string.h>

/*
 * 断言注入测试。
 *
 * 直接包含实现源文件，以便把 KJ_POOL_CONFIG_ASSERT 替换成测试用的计数器。
 * 组件的正常构建不会这样做。
 */

static int m_assert_count;
static int m_last_assert_cond;

static void test_assert_hook(int cond)
{
    m_assert_count++;
    m_last_assert_cond = cond;
}

#define KJ_POOL_CONFIG_ASSERT(cond) test_assert_hook((int)(cond))

#include "../src/kj_pool.c"

#define TEST_ENTRY_COUNT 4u
#define TEST_ENTRY_SIZE  16u

static kj_pool_t m_pool;
static uint8_t m_mem[TEST_ENTRY_COUNT * TEST_ENTRY_SIZE];

void setUp(void)
{
    memset(&m_pool, 0, sizeof(m_pool));
    memset(m_mem, 0, sizeof(m_mem));
    m_assert_count = 0;
    m_last_assert_cond = 1;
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

static void test_valid_put_does_not_assert(void)
{
    void *entry;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
                             kj_pool_init(&m_pool, m_mem, TEST_ENTRY_SIZE, TEST_ENTRY_COUNT));
    entry = get_ok(&m_pool);
    TEST_ASSERT_NOT_NULL(entry);

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_pool_put(&m_pool, entry));
    TEST_ASSERT_EQUAL_INT(0, m_assert_count);
}

static void test_put_outside_pool_asserts(void)
{
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
                             kj_pool_init(&m_pool, m_mem, TEST_ENTRY_SIZE, TEST_ENTRY_COUNT));

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_PARAM,
                              kj_pool_put(&m_pool, (void *)&m_mem[sizeof(m_mem)]));
    TEST_ASSERT_EQUAL_INT(1, m_assert_count);
    TEST_ASSERT_EQUAL_INT(0, m_last_assert_cond);

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_PARAM,
                              kj_pool_put(&m_pool, (void *)(uintptr_t)((uintptr_t)m_mem - 1u)));
    TEST_ASSERT_EQUAL_INT(2, m_assert_count);
    TEST_ASSERT_EQUAL_INT(0, m_last_assert_cond);
}

static void test_put_misaligned_entry_asserts(void)
{
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
                             kj_pool_init(&m_pool, m_mem, TEST_ENTRY_SIZE, TEST_ENTRY_COUNT));

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_PARAM, kj_pool_put(&m_pool, (void *)&m_mem[1]));
    TEST_ASSERT_EQUAL_INT(1, m_assert_count);
    TEST_ASSERT_EQUAL_INT(0, m_last_assert_cond);
}

static void test_put_entry_from_other_pool_asserts(void)
{
    kj_pool_t other_pool;
    uint8_t other_mem[TEST_ENTRY_COUNT * TEST_ENTRY_SIZE];
    void *entry;

    memset(&other_pool, 0, sizeof(other_pool));
    memset(other_mem, 0, sizeof(other_mem));

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
                             kj_pool_init(&m_pool, m_mem, TEST_ENTRY_SIZE, TEST_ENTRY_COUNT));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
                             kj_pool_init(&other_pool,
                                          other_mem,
                                          TEST_ENTRY_SIZE,
                                          TEST_ENTRY_COUNT));

    entry = get_ok(&other_pool);
    TEST_ASSERT_NOT_NULL(entry);

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_PARAM, kj_pool_put(&m_pool, entry));
    TEST_ASSERT_EQUAL_INT(1, m_assert_count);
    TEST_ASSERT_EQUAL_INT(0, m_last_assert_cond);
}

static void test_double_put_asserts_and_keeps_list_intact(void)
{
    void *entry;
    uint32_t index;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
                             kj_pool_init(&m_pool, m_mem, TEST_ENTRY_SIZE, TEST_ENTRY_COUNT));

    entry = get_ok(&m_pool);
    TEST_ASSERT_NOT_NULL(entry);

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_pool_put(&m_pool, entry));
    TEST_ASSERT_EQUAL_INT(0, m_assert_count);

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_ALREADY_EXISTS, kj_pool_put(&m_pool, entry));
    TEST_ASSERT_EQUAL_INT(1, m_assert_count);
    TEST_ASSERT_EQUAL_INT(0, m_last_assert_cond);

    for (index = 0u; index < TEST_ENTRY_COUNT; ++index)
    {
        (void)get_ok(&m_pool);
    }

    assert_get_empty(&m_pool);
}

static void test_null_args_do_not_assert(void)
{
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
                             kj_pool_init(&m_pool, m_mem, TEST_ENTRY_SIZE, TEST_ENTRY_COUNT));

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL, kj_pool_put(NULL, m_mem));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL, kj_pool_put(&m_pool, NULL));
    TEST_ASSERT_EQUAL_INT(0, m_assert_count);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_valid_put_does_not_assert);
    RUN_TEST(test_put_outside_pool_asserts);
    RUN_TEST(test_put_misaligned_entry_asserts);
    RUN_TEST(test_put_entry_from_other_pool_asserts);
    RUN_TEST(test_double_put_asserts_and_keeps_list_intact);
    RUN_TEST(test_null_args_do_not_assert);
    return UNITY_END();
}
