/*
 * 输出端口测试：验证注册、转发、注销和空后端丢弃。
 */
#define KJ_LOG_TAG "port-test"

#include "unity.h"
#include "kj_log.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static int m_calls;
static int m_hex_calls;
static uint8_t m_level;
static char m_tag[32];
static char m_text[128];
static char m_hex_tag[32];
static size_t m_hex_size;

void setUp(void)
{
    m_calls = 0;
    m_hex_calls = 0;
    m_level = 0u;
    m_tag[0] = '\0';
    m_text[0] = '\0';
    m_hex_tag[0] = '\0';
    m_hex_size = 0u;
    kj_log_set_output(NULL);
    kj_log_set_hexdump(NULL);
}

void tearDown(void)
{
    kj_log_set_output(NULL);
    kj_log_set_hexdump(NULL);
}

static void capture_output(uint8_t level, const char *tag, const char *fmt,
                           va_list ap)
{
    m_calls++;
    m_level = level;
    snprintf(m_tag, sizeof(m_tag), "%s", (tag != NULL) ? tag : "");
    vsnprintf(m_text, sizeof(m_text), fmt, ap);
}

static void capture_hexdump(const char *tag, size_t width,
                            const uint8_t *buf, size_t size)
{
    (void)width;
    (void)buf;

    m_hex_calls++;
    snprintf(m_hex_tag, sizeof(m_hex_tag), "%s", (tag != NULL) ? tag : "");
    m_hex_size = size;
}

static void test_no_backend_drops(void)
{
    kj_log_i("dropped %d", 1);
    kj_log_hexdump(4u, NULL, 0u);

    TEST_ASSERT_EQUAL_INT(0, m_calls);
    TEST_ASSERT_EQUAL_INT(0, m_hex_calls);
}

static void test_registered_backend_receives_metadata(void)
{
    kj_log_set_output(capture_output);

    kj_log_i("value=%d", 42);

    TEST_ASSERT_EQUAL_INT(1, m_calls);
    TEST_ASSERT_EQUAL_INT(KJ_LOG_LVL_INFO, m_level);
    TEST_ASSERT_EQUAL_STRING("port-test", m_tag);
    TEST_ASSERT_EQUAL_STRING("[3][port-test]value=42\n", m_text);
}

static void test_default_format_merges_level_tag_and_newline(void)
{
    kj_log_set_output(capture_output);

    kj_log_i("plain");

    TEST_ASSERT_EQUAL_INT(1, m_calls);
    TEST_ASSERT_EQUAL_STRING("[3][port-test]plain\n", m_text);

    kj_log_w_tag("other", "a=%d b=%s", 7, "x");

    TEST_ASSERT_EQUAL_INT(2, m_calls);
    TEST_ASSERT_EQUAL_STRING("other", m_tag);
    TEST_ASSERT_EQUAL_STRING("[2][other]a=7 b=x\n", m_text);
}

static void test_unregister_stops_output(void)
{
    kj_log_set_output(capture_output);

    kj_log_e("first");
    kj_log_set_output(NULL);
    kj_log_e("second");

    TEST_ASSERT_EQUAL_INT(1, m_calls);
    TEST_ASSERT_EQUAL_STRING("[1][port-test]first\n", m_text);
}

static void test_registered_hexdump_receives(void)
{
    static const uint8_t data[] = {0xDEu, 0xADu, 0xBEu, 0xEFu};

    kj_log_set_hexdump(capture_hexdump);

    kj_log_hexdump(4u, data, sizeof(data));

    TEST_ASSERT_EQUAL_INT(1, m_hex_calls);
    TEST_ASSERT_EQUAL_STRING("port-test", m_hex_tag);
    TEST_ASSERT_EQUAL_UINT32((uint32_t)sizeof(data), (uint32_t)m_hex_size);
}

static void test_hexdump_unregister_stops(void)
{
    static const uint8_t data[] = {0x01u, 0x02u};

    kj_log_set_hexdump(capture_hexdump);
    kj_log_hexdump(0u, data, sizeof(data));
    kj_log_set_hexdump(NULL);
    kj_log_hexdump(0u, data, sizeof(data));

    TEST_ASSERT_EQUAL_INT(1, m_hex_calls);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_no_backend_drops);
    RUN_TEST(test_registered_backend_receives_metadata);
    RUN_TEST(test_default_format_merges_level_tag_and_newline);
    RUN_TEST(test_unregister_stops_output);
    RUN_TEST(test_registered_hexdump_receives);
    RUN_TEST(test_hexdump_unregister_stops);
    return UNITY_END();
}
