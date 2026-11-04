#include "unity.h"
#include "lwrb.h"

void setUp(void)
{
}

void tearDown(void)
{
}

static void test_overwrite_skips_oldest_data(void)
{
    lwrb_t rb;
    uint8_t storage[8];
    char out[16];

    TEST_ASSERT_EQUAL_UINT8(1, lwrb_init(&rb, storage, sizeof(storage)));
    TEST_ASSERT_EQUAL_UINT32(5, lwrb_write(&rb, "abcde", 5));

    TEST_ASSERT_EQUAL_UINT32(6, lwrb_overwrite(&rb, "123456", 6));
    TEST_ASSERT_EQUAL_UINT32(7, lwrb_get_full(&rb));

    TEST_ASSERT_EQUAL_UINT32(7, lwrb_read(&rb, out, sizeof(out)));
    TEST_ASSERT_EQUAL_MEMORY("e123456", out, 7);
}

static void test_overwrite_larger_than_capacity(void)
{
    lwrb_t rb;
    uint8_t storage[8];
    char out[16];

    TEST_ASSERT_EQUAL_UINT8(1, lwrb_init(&rb, storage, sizeof(storage)));
    TEST_ASSERT_EQUAL_UINT32(3, lwrb_write(&rb, "abc", 3));

    TEST_ASSERT_EQUAL_UINT32(10, lwrb_overwrite(&rb, "0123456789", 10));
    TEST_ASSERT_EQUAL_UINT32(7, lwrb_get_full(&rb));

    TEST_ASSERT_EQUAL_UINT32(7, lwrb_read(&rb, out, sizeof(out)));
    TEST_ASSERT_EQUAL_MEMORY("3456789", out, 7);
}

static void test_move_between_buffers(void)
{
    lwrb_t src;
    lwrb_t dest;
    uint8_t src_storage[8];
    uint8_t dest_storage[8];
    char out[16];

    TEST_ASSERT_EQUAL_UINT8(1, lwrb_init(&src, src_storage, sizeof(src_storage)));
    TEST_ASSERT_EQUAL_UINT8(1, lwrb_init(&dest, dest_storage, sizeof(dest_storage)));

    TEST_ASSERT_EQUAL_UINT32(5, lwrb_write(&src, "hello", 5));
    TEST_ASSERT_EQUAL_UINT32(5, lwrb_move(&dest, &src));

    TEST_ASSERT_EQUAL_UINT32(0, lwrb_get_full(&src));
    TEST_ASSERT_EQUAL_UINT32(5, lwrb_get_full(&dest));

    TEST_ASSERT_EQUAL_UINT32(5, lwrb_read(&dest, out, sizeof(out)));
    TEST_ASSERT_EQUAL_MEMORY("hello", out, 5);
}

static void test_move_respects_destination_free_space(void)
{
    lwrb_t src;
    lwrb_t dest;
    uint8_t src_storage[8];
    uint8_t dest_storage[8];
    char out[16];

    TEST_ASSERT_EQUAL_UINT8(1, lwrb_init(&src, src_storage, sizeof(src_storage)));
    TEST_ASSERT_EQUAL_UINT8(1, lwrb_init(&dest, dest_storage, sizeof(dest_storage)));

    TEST_ASSERT_EQUAL_UINT32(6, lwrb_write(&src, "abcdef", 6));
    TEST_ASSERT_EQUAL_UINT32(4, lwrb_write(&dest, "wxyz", 4));

    TEST_ASSERT_EQUAL_UINT32(3, lwrb_move(&dest, &src));
    TEST_ASSERT_EQUAL_UINT32(3, lwrb_get_full(&src));
    TEST_ASSERT_EQUAL_UINT32(7, lwrb_get_full(&dest));

    TEST_ASSERT_EQUAL_UINT32(7, lwrb_read(&dest, out, sizeof(out)));
    TEST_ASSERT_EQUAL_MEMORY("wxyzabc", out, 7);
}

int main(void)
{
    UNITY_BEGIN();

    RUN_TEST(test_overwrite_skips_oldest_data);
    RUN_TEST(test_overwrite_larger_than_capacity);
    RUN_TEST(test_move_between_buffers);
    RUN_TEST(test_move_respects_destination_free_space);

    return UNITY_END();
}
