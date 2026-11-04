#include "unity.h"

/*
 * 锁注入测试。
 *
 * 直接包含实现源文件，以便把 KJ_QUEUE_CONFIG_LOCK/UNLOCK 替换成测试用的
 * 计数器。组件的正常构建不会这样做。
 */

static int m_lock_count;
static int m_unlock_count;

static void test_lock(void)
{
    m_lock_count++;
}

static void test_unlock(void)
{
    m_unlock_count++;
}

#define KJ_QUEUE_CONFIG_LOCK(queue) test_lock()
#define KJ_QUEUE_CONFIG_UNLOCK(queue) test_unlock()

#include "../src/kj_queue.c"

typedef struct
{
    uint8_t bytes[4];
} item_t;

void setUp(void)
{
    m_lock_count = 0;
    m_unlock_count = 0;
}

void tearDown(void)
{
}

static void test_init_does_not_lock(void)
{
    kj_queue_t queue;
    uint8_t mem[sizeof(item_t)];

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_init(&queue, (uint32_t)sizeof(item_t), 1u, mem));
    TEST_ASSERT_EQUAL_INT(0, m_lock_count);
    TEST_ASSERT_EQUAL_INT(0, m_unlock_count);
}

static void test_enqueue_locks_once(void)
{
    kj_queue_t queue;
    uint8_t mem[sizeof(item_t)];
    item_t item = { { 1u, 2u, 3u, 4u } };

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_init(&queue, (uint32_t)sizeof(item_t), 1u, mem));

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_enqueue(&queue, &item, KJ_QUEUE_NO_WAIT));
    TEST_ASSERT_EQUAL_INT(1, m_lock_count);
    TEST_ASSERT_EQUAL_INT(1, m_unlock_count);
}

static void test_dequeue_locks_once(void)
{
    kj_queue_t queue;
    uint8_t mem[sizeof(item_t)];
    item_t item = { { 1u, 2u, 3u, 4u } };
    item_t out;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_init(&queue, (uint32_t)sizeof(item_t), 1u, mem));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_enqueue(&queue, &item, KJ_QUEUE_NO_WAIT));
    m_lock_count = 0;
    m_unlock_count = 0;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_dequeue(&queue, &out, KJ_QUEUE_NO_WAIT));
    TEST_ASSERT_EQUAL_INT(1, m_lock_count);
    TEST_ASSERT_EQUAL_INT(1, m_unlock_count);
}

static void test_full_enqueue_still_locks_once(void)
{
    kj_queue_t queue;
    uint8_t mem[sizeof(item_t)];
    item_t item = { { 1u, 2u, 3u, 4u } };

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_init(&queue, (uint32_t)sizeof(item_t), 1u, mem));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_enqueue(&queue, &item, KJ_QUEUE_NO_WAIT));
    m_lock_count = 0;
    m_unlock_count = 0;

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_BUSY, kj_queue_enqueue(&queue, &item, KJ_QUEUE_NO_WAIT));
    TEST_ASSERT_EQUAL_INT(1, m_lock_count);
    TEST_ASSERT_EQUAL_INT(1, m_unlock_count);
}

static void test_empty_dequeue_still_locks_once(void)
{
    kj_queue_t queue;
    uint8_t mem[sizeof(item_t)];
    item_t out;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_init(&queue, (uint32_t)sizeof(item_t), 1u, mem));

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NOT_FOUND, kj_queue_dequeue(&queue, &out, KJ_QUEUE_NO_WAIT));
    TEST_ASSERT_EQUAL_INT(1, m_lock_count);
    TEST_ASSERT_EQUAL_INT(1, m_unlock_count);
}

static void test_invalid_args_do_not_lock(void)
{
    item_t item = { { 1u, 2u, 3u, 4u } };

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL, kj_queue_enqueue(NULL, &item, KJ_QUEUE_NO_WAIT));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL, kj_queue_dequeue(NULL, &item, KJ_QUEUE_NO_WAIT));
    TEST_ASSERT_EQUAL_INT(0, m_lock_count);
    TEST_ASSERT_EQUAL_INT(0, m_unlock_count);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_init_does_not_lock);
    RUN_TEST(test_enqueue_locks_once);
    RUN_TEST(test_dequeue_locks_once);
    RUN_TEST(test_full_enqueue_still_locks_once);
    RUN_TEST(test_empty_dequeue_still_locks_once);
    RUN_TEST(test_invalid_args_do_not_lock);
    return UNITY_END();
}
