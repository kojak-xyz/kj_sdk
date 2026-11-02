#include "unity.h"
#include "kj_crc16.h"

void setUp(void)
{
}

void tearDown(void)
{
}

static void test_known_vector_123456789(void)
{
    TEST_ASSERT_EQUAL_HEX16(0x29B1u, kj_crc16_ccitt("123456789", 9u));
}

static void test_empty_input_returns_init(void)
{
    TEST_ASSERT_EQUAL_HEX16(0xFFFFu, kj_crc16_ccitt("", 0u));
}

static void test_null_with_zero_length(void)
{
    TEST_ASSERT_EQUAL_HEX16(0xFFFFu, kj_crc16_ccitt(NULL, 0u));
}

static void test_update_with_null_is_noop(void)
{
    TEST_ASSERT_EQUAL_HEX16(0x1234u, kj_crc16_ccitt_update(0x1234u, NULL, 0u));
}

static void test_incremental_update_matches_one_shot(void)
{
    static const uint8_t data[16] = {
        0x00u, 0x11u, 0x22u, 0x33u, 0x44u, 0x55u, 0x66u, 0x77u,
        0x88u, 0x99u, 0xAAu, 0xBBu, 0xCCu, 0xDDu, 0xEEu, 0xFFu,
    };
    uint16_t one_shot = kj_crc16_ccitt(data, sizeof(data));
    uint16_t incremental = 0xFFFFu;
    size_t offset = 0u;

    while (offset < sizeof(data)) {
        size_t chunk = sizeof(data) - offset;
        if (chunk > 5u) {
            chunk = 5u;
        }
        incremental = kj_crc16_ccitt_update(incremental, &data[offset], chunk);
        offset += chunk;
    }

    TEST_ASSERT_EQUAL_HEX16(one_shot, incremental);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_known_vector_123456789);
    RUN_TEST(test_empty_input_returns_init);
    RUN_TEST(test_null_with_zero_length);
    RUN_TEST(test_update_with_null_is_noop);
    RUN_TEST(test_incremental_update_matches_one_shot);
    return UNITY_END();
}
