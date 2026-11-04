#include "unity.h"
#include "kj_queue.h"

#include <string.h>

typedef struct
{
    uint8_t bytes[4];
} item_t;

void setUp(void)
{
    fake_queue_reset();
}

void tearDown(void)
{
}

static void make_item(item_t *item, uint8_t seed)
{
    uint32_t i;

    for (i = 0u; i < (uint32_t)sizeof(item->bytes); ++i)
    {
        item->bytes[i] = (uint8_t)(seed + (uint8_t)i);
    }
}

static void test_init_passes_parameters_to_freertos(void)
{
    kj_queue_t queue;
    uint8_t mem[2u * sizeof(item_t)];

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_init(&queue, (uint32_t)sizeof(item_t), 2u, mem));

    TEST_ASSERT_EQUAL_INT(1, fake_queue_create_calls);
    TEST_ASSERT_EQUAL_UINT32((uint32_t)sizeof(item_t), (uint32_t)fake_queue_last_item_size);
    TEST_ASSERT_EQUAL_UINT32(2u, (uint32_t)fake_queue_last_item_count);
    TEST_ASSERT_TRUE(fake_queue_last_storage == mem);
    TEST_ASSERT_TRUE(queue.handle != NULL);
}

static void test_init_rejects_invalid_args_without_creating(void)
{
    kj_queue_t queue;
    uint8_t mem[8];

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL, kj_queue_init(NULL, 1u, 8u, mem));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_LENGTH, kj_queue_init(&queue, 0u, 8u, mem));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_PARAM, kj_queue_init(&queue, 1u, 0u, mem));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL, kj_queue_init(&queue, 1u, 8u, NULL));

    TEST_ASSERT_EQUAL_INT(0, fake_queue_create_calls);
}

static void test_enqueue_dequeue_fifo(void)
{
    kj_queue_t queue;
    uint8_t mem[2u * sizeof(item_t)];
    item_t in[2];
    item_t out;

    make_item(&in[0], 0x10u);
    make_item(&in[1], 0x20u);

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_init(&queue, (uint32_t)sizeof(item_t), 2u, mem));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_enqueue(&queue, &in[0], KJ_QUEUE_NO_WAIT));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_enqueue(&queue, &in[1], KJ_QUEUE_NO_WAIT));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_BUSY, kj_queue_enqueue(&queue, &in[0], KJ_QUEUE_NO_WAIT));

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_dequeue(&queue, &out, KJ_QUEUE_NO_WAIT));
    TEST_ASSERT_EQUAL_UINT8_ARRAY(in[0].bytes, out.bytes, sizeof(out.bytes));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_dequeue(&queue, &out, KJ_QUEUE_NO_WAIT));
    TEST_ASSERT_EQUAL_UINT8_ARRAY(in[1].bytes, out.bytes, sizeof(out.bytes));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NOT_FOUND, kj_queue_dequeue(&queue, &out, KJ_QUEUE_NO_WAIT));
}

static void test_timeout_is_forwarded(void)
{
    kj_queue_t queue;
    uint8_t mem[sizeof(item_t)];
    item_t item;
    item_t out;

    make_item(&item, 0x30u);

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_init(&queue, (uint32_t)sizeof(item_t), 1u, mem));

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_enqueue(&queue, &item, 0x1234u));
    TEST_ASSERT_EQUAL_UINT32(0x1234u, (uint32_t)fake_queue_last_send_timeout);

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_queue_dequeue(&queue, &out, KJ_QUEUE_WAIT_FOREVER));
    TEST_ASSERT_EQUAL_UINT32((uint32_t)KJ_QUEUE_WAIT_FOREVER,
                             (uint32_t)fake_queue_last_receive_timeout);
}

static void test_operations_on_uninitialized_queue_fail(void)
{
    kj_queue_t queue;
    item_t item;

    memset(&queue, 0, sizeof(queue));
    make_item(&item, 0x40u);

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_STATE,
                             kj_queue_enqueue(&queue, &item, KJ_QUEUE_NO_WAIT));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_STATE,
                             kj_queue_dequeue(&queue, &item, KJ_QUEUE_NO_WAIT));
}

static void test_wait_timeout_reports_timeout(void)
{
    kj_queue_t queue;
    uint8_t mem[sizeof(item_t)];
    item_t item;
    item_t out;

    make_item(&item, 0x50u);

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
                             kj_queue_init(&queue, (uint32_t)sizeof(item_t), 1u, mem));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
                             kj_queue_enqueue(&queue, &item, KJ_QUEUE_NO_WAIT));

    /* 队列已满：不等待返回 BUSY，等待后返回 TIMEOUT。 */
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_BUSY,
                             kj_queue_enqueue(&queue, &item, KJ_QUEUE_NO_WAIT));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_TIMEOUT, kj_queue_enqueue(&queue, &item, 10u));

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
                             kj_queue_dequeue(&queue, &out, KJ_QUEUE_NO_WAIT));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_TIMEOUT, kj_queue_dequeue(&queue, &out, 10u));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_init_passes_parameters_to_freertos);
    RUN_TEST(test_init_rejects_invalid_args_without_creating);
    RUN_TEST(test_enqueue_dequeue_fifo);
    RUN_TEST(test_timeout_is_forwarded);
    RUN_TEST(test_operations_on_uninitialized_queue_fail);
    RUN_TEST(test_wait_timeout_reports_timeout);
    return UNITY_END();
}
