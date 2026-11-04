#include "unity.h"

#include <string.h>

/*
 * 归还检查开关测试。
 *
 * 同一份测试源文件会用不同的 KJ_POOL_CONFIG_CHECK_* 组合编译成多个可执行
 * 文件，验证开关打开和关闭时的行为差异。测试直接包含实现源文件，以便注入
 * 断言钩子。
 */

static int m_assert_count;

/* 非 static：两项检查都关闭时不会被引用，避免 -Wunused-function。 */
void test_pool_config_assert_hook(int cond)
{
    (void)cond;
    m_assert_count++;
}

#define KJ_POOL_CONFIG_ASSERT(cond) test_pool_config_assert_hook((int)(cond))

#include "../src/kj_pool.c"

#define TEST_ENTRY_COUNT 2u
#define TEST_ENTRY_SIZE  16u

static kj_pool_t m_pool;
static uint8_t m_mem[TEST_ENTRY_COUNT * TEST_ENTRY_SIZE];

void setUp(void)
{
    memset(&m_pool, 0, sizeof(m_pool));
    memset(m_mem, 0, sizeof(m_mem));
    m_assert_count = 0;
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

static void test_valid_put_succeeds(void)
{
    void *entry;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
                             kj_pool_init(&m_pool, m_mem, TEST_ENTRY_SIZE, TEST_ENTRY_COUNT));
    entry = get_ok(&m_pool);
    TEST_ASSERT_NOT_NULL(entry);

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_pool_put(&m_pool, entry));
    TEST_ASSERT_EQUAL_INT(0, m_assert_count);
}

static void test_foreign_put_depends_on_ownership_check(void)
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

#if KJ_POOL_CONFIG_CHECK_OWNERSHIP
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_PARAM, kj_pool_put(&m_pool, entry));
    TEST_ASSERT_EQUAL_INT(1, m_assert_count);
#else
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_pool_put(&m_pool, entry));
    TEST_ASSERT_EQUAL_INT(0, m_assert_count);
#endif
}

static void test_double_put_depends_on_double_check(void)
{
    void *entry;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
                             kj_pool_init(&m_pool, m_mem, TEST_ENTRY_SIZE, TEST_ENTRY_COUNT));
    entry = get_ok(&m_pool);
    TEST_ASSERT_NOT_NULL(entry);

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_pool_put(&m_pool, entry));
    TEST_ASSERT_EQUAL_INT(0, m_assert_count);

#if KJ_POOL_CONFIG_CHECK_DOUBLE_PUT
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_ALREADY_EXISTS, kj_pool_put(&m_pool, entry));
    TEST_ASSERT_EQUAL_INT(1, m_assert_count);
#else
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_pool_put(&m_pool, entry));
    TEST_ASSERT_EQUAL_INT(0, m_assert_count);
#endif
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_valid_put_succeeds);
    RUN_TEST(test_foreign_put_depends_on_ownership_check);
    RUN_TEST(test_double_put_depends_on_double_check);
    return UNITY_END();
}
