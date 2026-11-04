#include "unity.h"
#include "lwrb.h"

static lwrb_evt_type_t m_evt_type;
static lwrb_sz_t m_evt_bp;
static int m_evt_count;
static void *m_evt_buff;

static void evt_cb(struct lwrb *buff, lwrb_evt_type_t evt, lwrb_sz_t bp)
{
    m_evt_buff = buff;
    m_evt_type = evt;
    m_evt_bp = bp;
    m_evt_count++;
}

void setUp(void)
{
    m_evt_type = LWRB_EVT_RESET;
    m_evt_bp = 0;
    m_evt_count = 0;
    m_evt_buff = NULL;
}

void tearDown(void)
{
}

static void test_init_and_free(void)
{
    lwrb_t rb;
    uint8_t storage[16];

    TEST_ASSERT_EQUAL_UINT8(0, lwrb_init(NULL, storage, sizeof(storage)));
    TEST_ASSERT_EQUAL_UINT8(0, lwrb_init(&rb, NULL, sizeof(storage)));
    TEST_ASSERT_EQUAL_UINT8(0, lwrb_init(&rb, storage, 0));

    TEST_ASSERT_EQUAL_UINT8(1, lwrb_init(&rb, storage, sizeof(storage)));
    TEST_ASSERT_EQUAL_UINT8(1, lwrb_is_ready(&rb));
    TEST_ASSERT_EQUAL_UINT32(15, lwrb_get_free(&rb));
    TEST_ASSERT_EQUAL_UINT32(0, lwrb_get_full(&rb));

    lwrb_free(&rb);
    TEST_ASSERT_EQUAL_UINT8(0, lwrb_is_ready(&rb));
}

static void test_write_read(void)
{
    lwrb_t rb;
    uint8_t storage[16];
    char out[16];

    TEST_ASSERT_EQUAL_UINT8(1, lwrb_init(&rb, storage, sizeof(storage)));

    TEST_ASSERT_EQUAL_UINT32(5, lwrb_write(&rb, "hello", 5));
    TEST_ASSERT_EQUAL_UINT32(5, lwrb_get_full(&rb));
    TEST_ASSERT_EQUAL_UINT32(10, lwrb_get_free(&rb));

    TEST_ASSERT_EQUAL_UINT32(2, lwrb_read(&rb, out, 2));
    TEST_ASSERT_EQUAL_MEMORY("he", out, 2);

    TEST_ASSERT_EQUAL_UINT32(3, lwrb_read(&rb, out, sizeof(out)));
    TEST_ASSERT_EQUAL_MEMORY("llo", out, 3);
    TEST_ASSERT_EQUAL_UINT32(0, lwrb_get_full(&rb));
}

static void test_write_full_and_overflow(void)
{
    lwrb_t rb;
    uint8_t storage[16];
    uint8_t in[16];
    uint8_t out[16];
    int i;

    for (i = 0; i < (int)sizeof(in); i++)
    {
        in[i] = (uint8_t)i;
    }

    TEST_ASSERT_EQUAL_UINT8(1, lwrb_init(&rb, storage, sizeof(storage)));

    TEST_ASSERT_EQUAL_UINT32(15, lwrb_write(&rb, in, sizeof(in)));
    TEST_ASSERT_EQUAL_UINT32(15, lwrb_get_full(&rb));
    TEST_ASSERT_EQUAL_UINT32(0, lwrb_get_free(&rb));
    TEST_ASSERT_EQUAL_UINT32(0, lwrb_write(&rb, in, 1));

    TEST_ASSERT_EQUAL_UINT32(15, lwrb_read(&rb, out, sizeof(out)));
    TEST_ASSERT_EQUAL_MEMORY(in, out, 15);
}

static void test_peek_and_skip(void)
{
    lwrb_t rb;
    uint8_t storage[16];
    char out[16];

    TEST_ASSERT_EQUAL_UINT8(1, lwrb_init(&rb, storage, sizeof(storage)));
    TEST_ASSERT_EQUAL_UINT32(6, lwrb_write(&rb, "abcdef", 6));

    TEST_ASSERT_EQUAL_UINT32(3, lwrb_peek(&rb, 2, out, 3));
    TEST_ASSERT_EQUAL_MEMORY("cde", out, 3);
    TEST_ASSERT_EQUAL_UINT32(6, lwrb_get_full(&rb));

    TEST_ASSERT_EQUAL_UINT32(2, lwrb_skip(&rb, 2));
    TEST_ASSERT_EQUAL_UINT32(4, lwrb_get_full(&rb));

    TEST_ASSERT_EQUAL_UINT32(4, lwrb_read(&rb, out, sizeof(out)));
    TEST_ASSERT_EQUAL_MEMORY("cdef", out, 4);
}

static void test_linear_blocks(void)
{
    lwrb_t rb;
    uint8_t storage[16];

    TEST_ASSERT_EQUAL_UINT8(1, lwrb_init(&rb, storage, sizeof(storage)));
    TEST_ASSERT_EQUAL_PTR(storage, lwrb_get_linear_block_write_address(&rb));
    TEST_ASSERT_EQUAL_UINT32(15, lwrb_get_linear_block_write_length(&rb));

    TEST_ASSERT_EQUAL_UINT32(4, lwrb_write(&rb, "wxyz", 4));
    TEST_ASSERT_EQUAL_PTR(storage, lwrb_get_linear_block_read_address(&rb));
    TEST_ASSERT_EQUAL_UINT32(4, lwrb_get_linear_block_read_length(&rb));

    TEST_ASSERT_EQUAL_UINT32(4, lwrb_skip(&rb, 4));
    TEST_ASSERT_EQUAL_UINT32(0, lwrb_get_full(&rb));
}

static void test_event_callback(void)
{
    lwrb_t rb;
    uint8_t storage[16];
    char out[4];

    TEST_ASSERT_EQUAL_UINT8(1, lwrb_init(&rb, storage, sizeof(storage)));
    lwrb_set_evt_fn(&rb, evt_cb);
    lwrb_set_arg(&rb, &rb);
    TEST_ASSERT_EQUAL_PTR(&rb, lwrb_get_arg(&rb));

    TEST_ASSERT_EQUAL_UINT32(3, lwrb_write(&rb, "abc", 3));
    TEST_ASSERT_EQUAL_INT(1, m_evt_count);
    TEST_ASSERT_EQUAL_PTR(&rb, m_evt_buff);
    TEST_ASSERT_EQUAL_INT(LWRB_EVT_WRITE, m_evt_type);
    TEST_ASSERT_EQUAL_UINT32(3, m_evt_bp);

    TEST_ASSERT_EQUAL_UINT32(1, lwrb_read(&rb, out, 1));
    TEST_ASSERT_EQUAL_INT(2, m_evt_count);
    TEST_ASSERT_EQUAL_INT(LWRB_EVT_READ, m_evt_type);
    TEST_ASSERT_EQUAL_UINT32(1, m_evt_bp);

    lwrb_reset(&rb);
    TEST_ASSERT_EQUAL_INT(3, m_evt_count);
    TEST_ASSERT_EQUAL_INT(LWRB_EVT_RESET, m_evt_type);
    TEST_ASSERT_EQUAL_UINT32(0, m_evt_bp);
    TEST_ASSERT_EQUAL_UINT32(0, lwrb_get_full(&rb));
}

static void test_write_ex(void)
{
    lwrb_t rb;
    uint8_t storage[16];
    lwrb_sz_t written = 0;

    TEST_ASSERT_EQUAL_UINT8(1, lwrb_init(&rb, storage, sizeof(storage)));

    TEST_ASSERT_EQUAL_UINT8(1, lwrb_write_ex(&rb, "0123456789", 10, &written, 0));
    TEST_ASSERT_EQUAL_UINT32(10, written);

    written = 0;
    TEST_ASSERT_EQUAL_UINT8(0, lwrb_write_ex(&rb, "0123456789", 10, &written,
                                             LWRB_FLAG_WRITE_ALL));
    TEST_ASSERT_EQUAL_UINT32(0, written);

    written = 0;
    TEST_ASSERT_EQUAL_UINT8(1, lwrb_write_ex(&rb, "abcd", 4, &written,
                                             LWRB_FLAG_WRITE_ALL));
    TEST_ASSERT_EQUAL_UINT32(4, written);
    TEST_ASSERT_EQUAL_UINT32(14, lwrb_get_full(&rb));
}

int main(void)
{
    UNITY_BEGIN();

    RUN_TEST(test_init_and_free);
    RUN_TEST(test_write_read);
    RUN_TEST(test_write_full_and_overflow);
    RUN_TEST(test_peek_and_skip);
    RUN_TEST(test_linear_blocks);
    RUN_TEST(test_event_callback);
    RUN_TEST(test_write_ex);

    return UNITY_END();
}
