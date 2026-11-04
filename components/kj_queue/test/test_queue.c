#include "unity.h"
#include "kj_queue.h"

#include <string.h>

typedef struct
{
    uint8_t bytes[5];
} item_t;

void setUp(void)
{
}

void tearDown(void)
{
}

static void make_item(item_t *item, uint8_t seed)
{
    uint32_t i;

    for (i = 0; i < (uint32_t)sizeof(item->bytes); ++i)
    {
        item->bytes[i] = (uint8_t)(seed + (uint8_t)i);
    }
}

static void assert_item_equal(const item_t *expected, const item_t *actual)
{
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expected->bytes, actual->bytes, sizeof(expected->bytes));
}

static void test_init_rejects_invalid_args(void)
{
    kj_queue_t queue;
    uint8_t mem[8];

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL, kj_queue_init(NULL, 1u, 8u, mem));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_LENGTH, kj_queue_init(&queue, 0u, 8u, mem));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_PARAM, kj_queue_init(&queue, 1u, 0u, mem));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL, kj_queue_init(&queue, 1u, 8u, NULL));
}

static void test_init_rejects_size_overflow(void)
{
    kj_queue_t queue;
    uint8_t mem[8];

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_DATA_SIZE, kj_queue_init(&queue, 0x10000u, 0x10000u, mem));
}

static void test_fifo_order_and_full(void)
{
    item_t mem[3];
    item_t in[4];
    item_t out;
    kj_queue_t queue;
    uint32_t i;

    for (i = 0u; i < 4u; ++i)
    {
        make_item(&in[i], (uint8_t)(i + 1u));
    }

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_init(&queue, (uint32_t)sizeof(item_t), 3u, mem));

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_enqueue(&queue, &in[0], KJ_QUEUE_NO_WAIT));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_enqueue(&queue, &in[1], KJ_QUEUE_NO_WAIT));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_enqueue(&queue, &in[2], KJ_QUEUE_NO_WAIT));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_BUSY, kj_queue_enqueue(&queue, &in[3], KJ_QUEUE_WAIT_FOREVER));

    for (i = 0u; i < 3u; ++i)
    {
        TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_dequeue(&queue, &out, KJ_QUEUE_NO_WAIT));
        assert_item_equal(&in[i], &out);
    }

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NOT_FOUND,
                             kj_queue_dequeue(&queue, &out, KJ_QUEUE_WAIT_FOREVER));
}

static void test_dequeue_empty_leaves_output_unchanged(void)
{
    item_t mem[2];
    item_t out;
    uint32_t i;
    kj_queue_t queue;

    memset(&out, 0x5A, sizeof(out));

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_init(&queue, (uint32_t)sizeof(item_t), 2u, mem));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NOT_FOUND, kj_queue_dequeue(&queue, &out, KJ_QUEUE_NO_WAIT));

    for (i = 0u; i < (uint32_t)sizeof(out.bytes); ++i)
    {
        TEST_ASSERT_EQUAL_HEX8(0x5Au, out.bytes[i]);
    }
}

static void test_wraparound_keeps_order(void)
{
    item_t mem[4];
    item_t in[6];
    item_t out;
    kj_queue_t queue;
    uint32_t i;

    for (i = 0u; i < 6u; ++i)
    {
        make_item(&in[i], (uint8_t)(i + 1u));
    }

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_init(&queue, (uint32_t)sizeof(item_t), 4u, mem));

    for (i = 0u; i < 4u; ++i)
    {
        TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_enqueue(&queue, &in[i], KJ_QUEUE_NO_WAIT));
    }
    for (i = 0u; i < 2u; ++i)
    {
        TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_dequeue(&queue, &out, KJ_QUEUE_NO_WAIT));
        assert_item_equal(&in[i], &out);
    }

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_enqueue(&queue, &in[4], KJ_QUEUE_NO_WAIT));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_enqueue(&queue, &in[5], KJ_QUEUE_NO_WAIT));

    for (i = 2u; i < 6u; ++i)
    {
        TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_dequeue(&queue, &out, KJ_QUEUE_NO_WAIT));
        assert_item_equal(&in[i], &out);
    }

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NOT_FOUND, kj_queue_dequeue(&queue, &out, KJ_QUEUE_NO_WAIT));
}

static void test_single_item_queue(void)
{
    item_t mem[1];
    item_t in;
    item_t out;
    kj_queue_t queue;

    make_item(&in, 0x30u);

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_init(&queue, (uint32_t)sizeof(item_t), 1u, mem));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_enqueue(&queue, &in, KJ_QUEUE_NO_WAIT));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_BUSY, kj_queue_enqueue(&queue, &in, KJ_QUEUE_NO_WAIT));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_dequeue(&queue, &out, KJ_QUEUE_NO_WAIT));
    assert_item_equal(&in, &out);
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NOT_FOUND, kj_queue_dequeue(&queue, &out, KJ_QUEUE_NO_WAIT));
}

static void test_independent_queues(void)
{
    item_t mem_a[2];
    item_t mem_b[2];
    item_t a;
    item_t b;
    item_t out;
    kj_queue_t queue_a;
    kj_queue_t queue_b;

    make_item(&a, 0x10u);
    make_item(&b, 0x20u);

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_init(&queue_a, (uint32_t)sizeof(item_t), 2u, mem_a));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_init(&queue_b, (uint32_t)sizeof(item_t), 2u, mem_b));

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_enqueue(&queue_a, &a, KJ_QUEUE_NO_WAIT));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_enqueue(&queue_b, &b, KJ_QUEUE_NO_WAIT));

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_dequeue(&queue_b, &out, KJ_QUEUE_NO_WAIT));
    assert_item_equal(&b, &out);
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_dequeue(&queue_a, &out, KJ_QUEUE_NO_WAIT));
    assert_item_equal(&a, &out);

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NOT_FOUND, kj_queue_dequeue(&queue_a, &out, KJ_QUEUE_NO_WAIT));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NOT_FOUND, kj_queue_dequeue(&queue_b, &out, KJ_QUEUE_NO_WAIT));
}

static void test_writes_stay_inside_buffer(void)
{
    uint8_t storage[(2u * sizeof(item_t)) + 4u];
    uint8_t *mem = &storage[2];
    item_t in[2];
    item_t out;
    kj_queue_t queue;
    uint32_t i;

    make_item(&in[0], 0x40u);
    make_item(&in[1], 0x50u);
    memset(storage, 0xA5, sizeof(storage));

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_init(&queue, (uint32_t)sizeof(item_t), 2u, mem));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_enqueue(&queue, &in[0], KJ_QUEUE_NO_WAIT));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_enqueue(&queue, &in[1], KJ_QUEUE_NO_WAIT));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_dequeue(&queue, &out, KJ_QUEUE_NO_WAIT));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_dequeue(&queue, &out, KJ_QUEUE_NO_WAIT));

    TEST_ASSERT_EQUAL_HEX8(0xA5u, storage[0]);
    TEST_ASSERT_EQUAL_HEX8(0xA5u, storage[1]);
    for (i = 2u + (2u * (uint32_t)sizeof(item_t)); i < (uint32_t)sizeof(storage); ++i)
    {
        TEST_ASSERT_EQUAL_HEX8(0xA5u, storage[i]);
    }
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_init_rejects_invalid_args);
    RUN_TEST(test_init_rejects_size_overflow);
    RUN_TEST(test_fifo_order_and_full);
    RUN_TEST(test_dequeue_empty_leaves_output_unchanged);
    RUN_TEST(test_wraparound_keeps_order);
    RUN_TEST(test_single_item_queue);
    RUN_TEST(test_independent_queues);
    RUN_TEST(test_writes_stay_inside_buffer);
    return UNITY_END();
}
