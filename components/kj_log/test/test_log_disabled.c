/*
 * 总开关关闭测试：KJ_LOG_CONFIG_OUTPUT_ENABLE 由 CMake 定义为 0，所有日志
 * 宏必须展开为空，参数不被求值；断言仍然生效，但不再打印。
 */
#define KJ_LOG_TAG "disabled-test"
#define KJ_LOG_CONFIG_ASSERT_HALT() ((void)0)

#include "unity.h"
#include "kj_log.h"

void setUp(void)
{
}

void tearDown(void)
{
}

static void test_config_output_is_disabled(void)
{
    TEST_ASSERT_EQUAL_INT(0, KJ_LOG_CONFIG_OUTPUT_ENABLE);
}

static void test_all_level_macros_are_compiled_out(void)
{
    int counter = 0;

    kj_log_a("a %d", ++counter);
    kj_log_e("e %d", ++counter);
    kj_log_w("w %d", ++counter);
    kj_log_i("i %d", ++counter);
    kj_log_d("d %d", ++counter);
    kj_log_v("v %d", ++counter);

    TEST_ASSERT_EQUAL_INT(0, counter);
}

static void test_tagged_macros_are_compiled_out(void)
{
    int counter = 0;

    kj_log_a_tag("tag", "a %d", ++counter);
    kj_log_e_tag("tag", "e %d", ++counter);
    kj_log_w_tag("tag", "w %d", ++counter);
    kj_log_i_tag("tag", "i %d", ++counter);
    kj_log_d_tag("tag", "d %d", ++counter);
    kj_log_v_tag("tag", "v %d", ++counter);

    TEST_ASSERT_EQUAL_INT(0, counter);
}

static void test_hexdump_is_compiled_out(void)
{
    int counter = 0;

    kj_log_hexdump(1u, (const uint8_t *)(uintptr_t)(++counter), 1u);
    kj_log_hexdump_tag("dump", 1u, (const uint8_t *)(uintptr_t)(++counter), 1u);

    TEST_ASSERT_EQUAL_INT(0, counter);
}

static void test_assert_still_evaluates_expression(void)
{
    int counter = 0;

    KJ_LOG_ASSERT(++counter == 0);

    TEST_ASSERT_EQUAL_INT(1, counter);
}

static void test_assert_true_continues(void)
{
    KJ_LOG_ASSERT(1);

    TEST_PASS();
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_config_output_is_disabled);
    RUN_TEST(test_all_level_macros_are_compiled_out);
    RUN_TEST(test_tagged_macros_are_compiled_out);
    RUN_TEST(test_hexdump_is_compiled_out);
    RUN_TEST(test_assert_still_evaluates_expression);
    RUN_TEST(test_assert_true_continues);
    return UNITY_END();
}
