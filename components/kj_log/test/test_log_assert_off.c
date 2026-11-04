/*
 * 断言关闭测试：KJ_LOG_CONFIG_ASSERT_ENABLE 由 CMake 定义为 0，
 * KJ_LOG_ASSERT() 必须展开为空，条件不被求值。
 */
#include "unity.h"
#include "kj_log.h"

void setUp(void)
{
}

void tearDown(void)
{
}

static void test_config_assert_is_disabled(void)
{
    TEST_ASSERT_EQUAL_INT(0, KJ_LOG_CONFIG_ASSERT_ENABLE);
}

static void test_assert_is_compiled_out(void)
{
    int counter = 0;

    KJ_LOG_ASSERT(++counter == 0);

    TEST_ASSERT_EQUAL_INT(0, counter);
}

static void test_assert_true_continues(void)
{
    KJ_LOG_ASSERT(1);

    TEST_PASS();
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_config_assert_is_disabled);
    RUN_TEST(test_assert_is_compiled_out);
    RUN_TEST(test_assert_true_continues);
    return UNITY_END();
}
