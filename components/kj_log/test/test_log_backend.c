/*
 * 输出后端契约测试：验证等级、标签、文件、函数、行号和格式参数都被完整
 * 转发，并且断言失败会通过同一个后端输出后继续执行。
 */
#define KJ_LOG_TAG "backend-test"
#define KJ_LOG_CONFIG_ASSERT_HALT() ((void)0)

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

static void test_info_forwards_metadata_and_text(void)
{
    int expected_line = __LINE__ + 2;

    kj_log_i("value=%d", 42);

    TEST_ASSERT_EQUAL_INT(1, g_capture.calls);
    TEST_ASSERT_EQUAL_INT(KJ_LOG_LVL_INFO, g_capture.entries[0].level);
    TEST_ASSERT_EQUAL_STRING("backend-test", g_capture.entries[0].tag);
    TEST_ASSERT_NOT_NULL(strstr(g_capture.entries[0].file, "test_log_backend.c"));
    TEST_ASSERT_EQUAL_STRING("test_info_forwards_metadata_and_text",
                             g_capture.entries[0].func);
    TEST_ASSERT_EQUAL_INT(expected_line, g_capture.entries[0].line);
    TEST_ASSERT_EQUAL_STRING("value=42", g_capture.entries[0].text);
}

static void test_each_level_is_forwarded(void)
{
    static const int expected[] = {
        KJ_LOG_LVL_ASSERT,
        KJ_LOG_LVL_ERROR,
        KJ_LOG_LVL_WARN,
        KJ_LOG_LVL_INFO,
        KJ_LOG_LVL_DEBUG,
        KJ_LOG_LVL_VERBOSE,
    };
    int i;

    kj_log_a("a");
    kj_log_e("e");
    kj_log_w("w");
    kj_log_i("i");
    kj_log_d("d");
    kj_log_v("v");

    TEST_ASSERT_EQUAL_INT(6, g_capture.calls);
    for (i = 0; i < 6; ++i)
    {
        TEST_ASSERT_EQUAL_INT(expected[i], g_capture.entries[i].level);
    }
}

static void test_tagged_macro_uses_explicit_tag(void)
{
    kj_log_w_tag("explicit", "tagged %s", "text");

    TEST_ASSERT_EQUAL_INT(1, g_capture.calls);
    TEST_ASSERT_EQUAL_INT(KJ_LOG_LVL_WARN, g_capture.entries[0].level);
    TEST_ASSERT_EQUAL_STRING("explicit", g_capture.entries[0].tag);
    TEST_ASSERT_EQUAL_STRING("tagged text", g_capture.entries[0].text);
    TEST_ASSERT_EQUAL_STRING("test_tagged_macro_uses_explicit_tag",
                             g_capture.entries[0].func);
}

static void test_hexdump_forwards_arguments(void)
{
    static const uint8_t data[] = {0xDEu, 0xADu, 0xBEu, 0xEFu};

    kj_log_hexdump(4u, data, sizeof(data));

    TEST_ASSERT_EQUAL_INT(1, g_capture.hex_calls);
    TEST_ASSERT_EQUAL_STRING("backend-test", g_capture.hex_tag);
    TEST_ASSERT_EQUAL_INT(4, g_capture.hex_width);
    TEST_ASSERT_EQUAL_UINT32((uint32_t)sizeof(data), (uint32_t)g_capture.hex_size);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(data, g_capture.hex_buf, sizeof(data));
}

static void test_assert_false_reports_and_continues(void)
{
    KJ_LOG_ASSERT(0);

    TEST_ASSERT_EQUAL_INT(1, g_capture.calls);
    TEST_ASSERT_EQUAL_INT(KJ_LOG_LVL_ASSERT, g_capture.entries[0].level);
    TEST_ASSERT_EQUAL_STRING("backend-test", g_capture.entries[0].tag);
    TEST_ASSERT_NOT_NULL(strstr(g_capture.entries[0].text, "Assert"));
    TEST_ASSERT_NOT_NULL(
        strstr(g_capture.entries[0].text, "test_assert_false_reports_and_continues"));
}

static void test_assert_true_does_not_report(void)
{
    KJ_LOG_ASSERT(1);

    TEST_ASSERT_EQUAL_INT(0, g_capture.calls);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_info_forwards_metadata_and_text);
    RUN_TEST(test_each_level_is_forwarded);
    RUN_TEST(test_tagged_macro_uses_explicit_tag);
    RUN_TEST(test_hexdump_forwards_arguments);
    RUN_TEST(test_assert_false_reports_and_continues);
    RUN_TEST(test_assert_true_does_not_report);
    return UNITY_END();
}
