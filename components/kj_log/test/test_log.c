#include "unity.h"
#include "kj_log.h"

void setUp(void)
{
}

void tearDown(void)
{
}

static void test_default_config_values(void)
{
    TEST_ASSERT_EQUAL_INT(1, KJ_LOG_CONFIG_OUTPUT_ENABLE);
    TEST_ASSERT_EQUAL_INT(KJ_LOG_LVL_VERBOSE, KJ_LOG_CONFIG_OUTPUT_LVL);
    TEST_ASSERT_EQUAL_INT(KJ_LOG_LVL_VERBOSE, KJ_LOG_LVL);
    TEST_ASSERT_EQUAL_STRING("NO_TAG", KJ_LOG_TAG);
    TEST_ASSERT_EQUAL_INT(1, KJ_LOG_CONFIG_ASSERT_ENABLE);
}

static void test_level_constants(void)
{
    TEST_ASSERT_EQUAL_INT(0, KJ_LOG_LVL_ASSERT);
    TEST_ASSERT_EQUAL_INT(1, KJ_LOG_LVL_ERROR);
    TEST_ASSERT_EQUAL_INT(2, KJ_LOG_LVL_WARN);
    TEST_ASSERT_EQUAL_INT(3, KJ_LOG_LVL_INFO);
    TEST_ASSERT_EQUAL_INT(4, KJ_LOG_LVL_DEBUG);
    TEST_ASSERT_EQUAL_INT(5, KJ_LOG_LVL_VERBOSE);
    TEST_ASSERT_EQUAL_INT(6, KJ_LOG_LVL_TOTAL_NUM);
    TEST_ASSERT_EQUAL_INT(KJ_LOG_LVL_ASSERT, KJ_LOG_FILTER_LVL_SILENT);
    TEST_ASSERT_EQUAL_INT(KJ_LOG_LVL_VERBOSE, KJ_LOG_FILTER_LVL_ALL);
}

static void test_all_level_macros_evaluate_arguments_once(void)
{
    int counter = 0;

    kj_log_a("a %d", ++counter);
    kj_log_e("e %d", ++counter);
    kj_log_w("w %d", ++counter);
    kj_log_i("i %d", ++counter);
    kj_log_d("d %d", ++counter);
    kj_log_v("v %d", ++counter);

    TEST_ASSERT_EQUAL_INT(6, counter);
}

static void test_tagged_macros_evaluate_arguments_once(void)
{
    int counter = 0;

    kj_log_a_tag("tag-a", "a %d", ++counter);
    kj_log_e_tag("tag-e", "e %d", ++counter);
    kj_log_w_tag("tag-w", "w %d", ++counter);
    kj_log_i_tag("tag-i", "i %d", ++counter);
    kj_log_d_tag("tag-d", "d %d", ++counter);
    kj_log_v_tag("tag-v", "v %d", ++counter);

    TEST_ASSERT_EQUAL_INT(6, counter);
}

static void test_hexdump_accepts_data(void)
{
    static const uint8_t data[] = {0x01u, 0x02u, 0x03u, 0x04u, 0x05u};

    kj_log_hexdump(2u, data, sizeof(data));
    kj_log_hexdump_tag("dump", 0u, data, sizeof(data));

    TEST_PASS();
}

static void test_assert_true_continues(void)
{
    int counter = 0;

    KJ_LOG_ASSERT(++counter == 1);

    TEST_ASSERT_EQUAL_INT(1, counter);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_default_config_values);
    RUN_TEST(test_level_constants);
    RUN_TEST(test_all_level_macros_evaluate_arguments_once);
    RUN_TEST(test_tagged_macros_evaluate_arguments_once);
    RUN_TEST(test_hexdump_accepts_data);
    RUN_TEST(test_assert_true_continues);
    return UNITY_END();
}
