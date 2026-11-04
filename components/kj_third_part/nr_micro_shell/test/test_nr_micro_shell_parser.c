#include "unity.h"
#include "nr_micro_shell.h"
#include <string.h>

static int m_call_count;
static char m_argc;
static char m_argv[4][32];

static void cmd_echo(char argc, char *argv)
{
    int i;

    m_call_count++;
    m_argc = argc;

    for (i = 0; i < (int)argc && i < 4; i++)
    {
        strcpy(m_argv[i], argv + (unsigned char)argv[i]);
    }
}

/* 由测试提供命令表，配合 NR_SHELL_CONFIG_USING_EXPORT_CMD=0。 */
const static_cmd_st static_cmd[] =
{
    {"echo", cmd_echo, "echo arguments"},
    {"", NULL, NULL},
};

void setUp(void)
{
    int i;

    m_call_count = 0;
    m_argc = 0;
    for (i = 0; i < 4; i++)
    {
        m_argv[i][0] = '\0';
    }

    shell_init();
}

void tearDown(void)
{
}

static void test_echo_command(void)
{
    char line[] = "echo hello world";

    shell_parser(&nr_shell, line);

    TEST_ASSERT_EQUAL_INT(1, m_call_count);
    TEST_ASSERT_EQUAL_INT(3, m_argc);
    TEST_ASSERT_EQUAL_STRING("echo", m_argv[0]);
    TEST_ASSERT_EQUAL_STRING("hello", m_argv[1]);
    TEST_ASSERT_EQUAL_STRING("world", m_argv[2]);
}

static void test_echo_without_arguments(void)
{
    char line[] = "echo";

    shell_parser(&nr_shell, line);

    TEST_ASSERT_EQUAL_INT(1, m_call_count);
    TEST_ASSERT_EQUAL_INT(1, m_argc);
    TEST_ASSERT_EQUAL_STRING("echo", m_argv[0]);
}

static void test_unknown_command(void)
{
    char line[] = "nosuch";

    shell_parser(&nr_shell, line);

    TEST_ASSERT_EQUAL_INT(0, m_call_count);
}

static void test_command_too_long(void)
{
    char line[NR_SHELL_CMD_LINE_MAX_LENGTH + 16];
    int i;

    for (i = 0; i < (int)sizeof(line) - 1; i++)
    {
        line[i] = 'a';
    }
    line[sizeof(line) - 1] = '\0';

    shell_parser(&nr_shell, line);

    TEST_ASSERT_EQUAL_INT(0, m_call_count);
}

static void test_duplicate_history_entry(void)
{
    char first[] = "echo one";
    char second[] = "echo one";

    shell_parser(&nr_shell, first);
    shell_parser(&nr_shell, second);

    TEST_ASSERT_EQUAL_INT(2, m_call_count);
    /* shell_init() 已经写入 "ls cmd"，重复命令不应再增加历史条目。 */
    TEST_ASSERT_EQUAL_UINT16(2, nr_shell.cmd_his.len);
}

int main(void)
{
    UNITY_BEGIN();

    RUN_TEST(test_echo_command);
    RUN_TEST(test_echo_without_arguments);
    RUN_TEST(test_unknown_command);
    RUN_TEST(test_command_too_long);
    RUN_TEST(test_duplicate_history_entry);

    return UNITY_END();
}
