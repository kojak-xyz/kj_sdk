/*
 * 全局等级控制测试：本翻译单元请求 VERBOSE，但全局上限由 CMake 定义为
 * KJ_LOG_LVL_INFO。实际输出等级应取两者的较小值。
 */
#define KJ_LOG_TAG "global-test"
#define KJ_LOG_LVL KJ_LOG_LVL_VERBOSE

#include "unity.h"
#include "log_capture.h"
#include "kj_log.h"

void setUp(void)
{
    capture_reset();
}

void tearDown(void)
{
}

static void test_config_levels(void)
{
    TEST_ASSERT_EQUAL_INT(KJ_LOG_LVL_INFO, KJ_LOG_CONFIG_OUTPUT_LVL);
    TEST_ASSERT_EQUAL_INT(KJ_LOG_LVL_VERBOSE, KJ_LOG_LVL);
}

static void test_assert_error_warn_info_emit(void)
{
    int counter = 0;

    kj_log_a("a %d", ++counter);
    kj_log_e("e %d", ++counter);
    kj_log_w("w %d", ++counter);
    kj_log_i("i %d", ++counter);

    TEST_ASSERT_EQUAL_INT(4, g_capture.calls);
    TEST_ASSERT_EQUAL_INT(4, counter);
    TEST_ASSERT_EQUAL_INT(KJ_LOG_LVL_INFO, g_capture.entries[3].level);
}

static void test_debug_verbose_are_removed_by_global_level(void)
{
    int counter = 0;

    kj_log_d("d %d", ++counter);
    kj_log_v("v %d", ++counter);
    kj_log_d_tag("other", "d %d", ++counter);

    TEST_ASSERT_EQUAL_INT(0, g_capture.calls);
    TEST_ASSERT_EQUAL_INT(0, counter);
}

static void test_hexdump_is_removed_by_global_level(void)
{
    int counter = 0;

    kj_log_hexdump(1u, (const uint8_t *)(uintptr_t)(++counter), 1u);

    TEST_ASSERT_EQUAL_INT(0, g_capture.hex_calls);
    TEST_ASSERT_EQUAL_INT(0, counter);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_config_levels);
    RUN_TEST(test_assert_error_warn_info_emit);
    RUN_TEST(test_debug_verbose_are_removed_by_global_level);
    RUN_TEST(test_hexdump_is_removed_by_global_level);
    return UNITY_END();
}
