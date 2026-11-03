#include "unity.h"
#include "kj_pool.h"

#include <string.h>

#define TEST_ENTRY_COUNT 5u
#define TEST_ENTRY_SIZE  16u

static kj_pool_t m_pool;
static uint8_t m_mem[TEST_ENTRY_COUNT * TEST_ENTRY_SIZE];

void setUp(void)
{
    memset(&m_pool, 0, sizeof(m_pool));
    memset(m_mem, 0, sizeof(m_mem));
}

void tearDown(void)
{
}

static void test_init_accepts_valid_args(void)
{
    TEST_ASSERT_TRUE(kj_pool_init(&m_pool, m_mem, TEST_ENTRY_SIZE, TEST_ENTRY_COUNT));
    TEST_ASSERT_TRUE(m_pool.mem == m_mem);
    TEST_ASSERT_EQUAL_UINT32(TEST_ENTRY_SIZE, m_pool.entry_size);
    TEST_ASSERT_EQUAL_UINT32(TEST_ENTRY_COUNT, m_pool.entry_count);
    TEST_ASSERT_NOT_NULL(m_pool.free_list);
}

static void test_init_rejects_invalid_args(void)
{
    uint32_t too_small = (uint32_t)sizeof(void *) - 1u;
    uint32_t unaligned_size = (uint32_t)sizeof(void *) + 1u;

    TEST_ASSERT_FALSE(kj_pool_init(NULL, m_mem, TEST_ENTRY_SIZE, TEST_ENTRY_COUNT));
    TEST_ASSERT_FALSE(kj_pool_init(&m_pool, NULL, TEST_ENTRY_SIZE, TEST_ENTRY_COUNT));
    TEST_ASSERT_FALSE(kj_pool_init(&m_pool, m_mem, 0u, TEST_ENTRY_COUNT));
    TEST_ASSERT_FALSE(kj_pool_init(&m_pool, m_mem, TEST_ENTRY_SIZE, 0u));
    TEST_ASSERT_FALSE(kj_pool_init(&m_pool, m_mem, too_small, TEST_ENTRY_COUNT));
    TEST_ASSERT_FALSE(kj_pool_init(&m_pool, m_mem, unaligned_size, TEST_ENTRY_COUNT));
    TEST_ASSERT_FALSE(kj_pool_init(&m_pool, m_mem + 1, TEST_ENTRY_SIZE, 1u));
    TEST_ASSERT_FALSE(kj_pool_init(&m_pool, m_mem, TEST_ENTRY_SIZE, UINT32_MAX));
}

static void test_get_returns_each_entry_once(void)
{
    bool seen[TEST_ENTRY_COUNT];
    uint32_t index;

    TEST_ASSERT_TRUE(kj_pool_init(&m_pool, m_mem, TEST_ENTRY_SIZE, TEST_ENTRY_COUNT));

    memset(seen, 0, sizeof(seen));

    for (index = 0u; index < TEST_ENTRY_COUNT; ++index)
    {
        void *entry = kj_pool_get(&m_pool);
        uintptr_t offset;
        uint32_t slot;

        TEST_ASSERT_NOT_NULL(entry);

        offset = (uintptr_t)entry - (uintptr_t)m_mem;
        TEST_ASSERT_EQUAL_UINT32(0u, (uint32_t)(offset % TEST_ENTRY_SIZE));

        slot = (uint32_t)(offset / TEST_ENTRY_SIZE);
        TEST_ASSERT_TRUE(slot < TEST_ENTRY_COUNT);
        TEST_ASSERT_FALSE(seen[slot]);
        seen[slot] = true;
    }

    for (index = 0u; index < TEST_ENTRY_COUNT; ++index)
    {
        TEST_ASSERT_TRUE(seen[index]);
    }

    TEST_ASSERT_NULL(kj_pool_get(&m_pool));
}

static void test_put_returns_entry_to_pool(void)
{
    void *entry;

    TEST_ASSERT_TRUE(kj_pool_init(&m_pool, m_mem, TEST_ENTRY_SIZE, TEST_ENTRY_COUNT));

    entry = kj_pool_get(&m_pool);
    TEST_ASSERT_NOT_NULL(entry);
    TEST_ASSERT_TRUE(kj_pool_put(&m_pool, entry));
    TEST_ASSERT_TRUE(kj_pool_get(&m_pool) == entry);
}

static void test_double_put_is_rejected(void)
{
    bool seen[TEST_ENTRY_COUNT];
    void *entry;
    uint32_t index;

    TEST_ASSERT_TRUE(kj_pool_init(&m_pool, m_mem, TEST_ENTRY_SIZE, TEST_ENTRY_COUNT));

    entry = kj_pool_get(&m_pool);
    TEST_ASSERT_NOT_NULL(entry);
    TEST_ASSERT_TRUE(kj_pool_put(&m_pool, entry));
    TEST_ASSERT_FALSE(kj_pool_put(&m_pool, entry));

    memset(seen, 0, sizeof(seen));

    for (index = 0u; index < TEST_ENTRY_COUNT; ++index)
    {
        void *current = kj_pool_get(&m_pool);
        uint32_t slot;

        TEST_ASSERT_NOT_NULL(current);
        slot = (uint32_t)(((uintptr_t)current - (uintptr_t)m_mem) / TEST_ENTRY_SIZE);
        TEST_ASSERT_TRUE(slot < TEST_ENTRY_COUNT);
        TEST_ASSERT_FALSE(seen[slot]);
        seen[slot] = true;
    }

    TEST_ASSERT_NULL(kj_pool_get(&m_pool));
}

static void test_put_rejects_invalid_entry(void)
{
    void *entry;

    TEST_ASSERT_TRUE(kj_pool_init(&m_pool, m_mem, TEST_ENTRY_SIZE, TEST_ENTRY_COUNT));
    entry = kj_pool_get(&m_pool);
    TEST_ASSERT_NOT_NULL(entry);

    TEST_ASSERT_FALSE(kj_pool_put(NULL, entry));
    TEST_ASSERT_FALSE(kj_pool_put(&m_pool, NULL));
    TEST_ASSERT_FALSE(kj_pool_put(&m_pool, (void *)(uintptr_t)((uintptr_t)m_mem - 1u)));
    TEST_ASSERT_FALSE(kj_pool_put(&m_pool, (void *)&m_mem[sizeof(m_mem)]));
    TEST_ASSERT_FALSE(kj_pool_put(&m_pool, (void *)&m_mem[1]));
}

static void test_get_put_cycle(void)
{
    void *entries[TEST_ENTRY_COUNT];
    uint32_t index;

    TEST_ASSERT_TRUE(kj_pool_init(&m_pool, m_mem, TEST_ENTRY_SIZE, TEST_ENTRY_COUNT));

    for (index = 0u; index < TEST_ENTRY_COUNT; ++index)
    {
        entries[index] = kj_pool_get(&m_pool);
        TEST_ASSERT_NOT_NULL(entries[index]);
    }

    TEST_ASSERT_NULL(kj_pool_get(&m_pool));

    for (index = 0u; index < TEST_ENTRY_COUNT; ++index)
    {
        TEST_ASSERT_TRUE(kj_pool_put(&m_pool, entries[index]));
    }

    for (index = 0u; index < TEST_ENTRY_COUNT; ++index)
    {
        TEST_ASSERT_NOT_NULL(kj_pool_get(&m_pool));
    }

    TEST_ASSERT_NULL(kj_pool_get(&m_pool));
}

static void test_pools_are_independent(void)
{
    kj_pool_t other_pool;
    uint8_t other_mem[2u * TEST_ENTRY_SIZE];
    void *entry;

    memset(&other_pool, 0, sizeof(other_pool));
    memset(other_mem, 0, sizeof(other_mem));

    TEST_ASSERT_TRUE(kj_pool_init(&m_pool, m_mem, TEST_ENTRY_SIZE, TEST_ENTRY_COUNT));
    TEST_ASSERT_TRUE(kj_pool_init(&other_pool, other_mem, TEST_ENTRY_SIZE, 2u));

    entry = kj_pool_get(&m_pool);
    TEST_ASSERT_NOT_NULL(entry);
    TEST_ASSERT_FALSE(kj_pool_put(&other_pool, entry));

    TEST_ASSERT_NOT_NULL(kj_pool_get(&other_pool));
    TEST_ASSERT_NOT_NULL(kj_pool_get(&other_pool));
    TEST_ASSERT_NULL(kj_pool_get(&other_pool));
    TEST_ASSERT_NOT_NULL(kj_pool_get(&m_pool));
}

static void test_null_pool_is_handled(void)
{
    TEST_ASSERT_NULL(kj_pool_get(NULL));
    TEST_ASSERT_FALSE(kj_pool_put(NULL, m_mem));
}

static void test_uninitialized_pool_is_handled(void)
{
    TEST_ASSERT_NULL(kj_pool_get(&m_pool));
    TEST_ASSERT_FALSE(kj_pool_put(&m_pool, m_mem));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_init_accepts_valid_args);
    RUN_TEST(test_init_rejects_invalid_args);
    RUN_TEST(test_get_returns_each_entry_once);
    RUN_TEST(test_put_returns_entry_to_pool);
    RUN_TEST(test_double_put_is_rejected);
    RUN_TEST(test_put_rejects_invalid_entry);
    RUN_TEST(test_get_put_cycle);
    RUN_TEST(test_pools_are_independent);
    RUN_TEST(test_null_pool_is_handled);
    RUN_TEST(test_uninitialized_pool_is_handled);
    return UNITY_END();
}
