/*
 * 文件级等级控制测试：本翻译单元只保留 ASSERT/ERROR/WARN，INFO 及以下
 * 必须在编译期被移除，且参数不被求值。
 */
#define KJ_LOG_TAG "file-test"
#define KJ_LOG_LVL KJ_LOG_LVL_WARN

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

static void test_assert_error_warn_emit(void)
{
    int counter = 0;

    kj_log_a("a %d", ++counter);
    kj_log_e("e %d", ++counter);
    kj_log_w("w %d", ++counter);

    TEST_ASSERT_EQUAL_INT(3, g_capture.calls);
    TEST_ASSERT_EQUAL_INT(3, counter);
    TEST_ASSERT_EQUAL_INT(KJ_LOG_LVL_ASSERT, g_capture.entries[0].level);
    TEST_ASSERT_EQUAL_INT(KJ_LOG_LVL_ERROR, g_capture.entries[1].level);
    TEST_ASSERT_EQUAL_INT(KJ_LOG_LVL_WARN, g_capture.entries[2].level);
}

static void test_info_debug_verbose_are_removed(void)
{
    int counter = 0;

    kj_log_i("i %d", ++counter);
    kj_log_d("d %d", ++counter);
    kj_log_v("v %d", ++counter);

    TEST_ASSERT_EQUAL_INT(0, g_capture.calls);
    TEST_ASSERT_EQUAL_INT(0, counter);
}

static void test_tagged_macros_follow_file_level(void)
{
    kj_log_i_tag("other", "hidden %d", 1);
    TEST_ASSERT_EQUAL_INT(0, g_capture.calls);

    kj_log_w_tag("other", "shown %d", 2);
    TEST_ASSERT_EQUAL_INT(1, g_capture.calls);
    TEST_ASSERT_EQUAL_STRING("other", g_capture.entries[0].tag);
    TEST_ASSERT_EQUAL_STRING("shown 2", g_capture.entries[0].text);
}

static void test_hexdump_is_removed_below_debug(void)
{
    int counter = 0;

    kj_log_hexdump(1u, (const uint8_t *)(uintptr_t)(++counter), 1u);
    kj_log_hexdump_tag("dump", 1u, (const uint8_t *)(uintptr_t)(++counter), 1u);

    TEST_ASSERT_EQUAL_INT(0, g_capture.hex_calls);
    TEST_ASSERT_EQUAL_INT(0, counter);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_assert_error_warn_emit);
    RUN_TEST(test_info_debug_verbose_are_removed);
    RUN_TEST(test_tagged_macros_follow_file_level);
    RUN_TEST(test_hexdump_is_removed_below_debug);
    return UNITY_END();
}
