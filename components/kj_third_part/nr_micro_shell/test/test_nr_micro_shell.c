#include "unity.h"
#include "nr_micro_shell.h"
#include <string.h>

void setUp(void)
{
}

void tearDown(void)
{
}

static void test_default_config(void)
{
    TEST_ASSERT_EQUAL_STRING("nr>", NR_SHELL_USER_NAME);
    TEST_ASSERT_EQUAL_INT(100, NR_ANSI_LINE_SIZE);
    TEST_ASSERT_EQUAL_INT(30, NR_SHELL_USER_NAME_MAX_LENGTH);
    TEST_ASSERT_EQUAL_INT(12, NR_SHELL_CMD_NAME_MAX_LENGTH);
    TEST_ASSERT_EQUAL_INT(10, NR_SHELL_CMD_PARAS_MAX_NUM);
    TEST_ASSERT_EQUAL_INT(3, NR_SHELL_MAX_CMD_HISTORY_NUM);
    TEST_ASSERT_EQUAL_INT(0, NR_SHELL_END_OF_LINE);
    TEST_ASSERT_EQUAL_INT(1, NR_SHLL_FULL_ANSI);
    TEST_ASSERT_EQUAL_INT(1, NR_SHELL_CONFIG_USING_EXPORT_CMD);
}

static void test_global_instance(void)
{
    TEST_ASSERT_EQUAL_STRING(NR_SHELL_USER_NAME, nr_shell.user_name);
    TEST_ASSERT_NOT_NULL(nr_shell.static_cmd);
}

static void test_history_add_and_search(void)
{
    shell_his_queue_st queue;

    shell_his_queue_init(&queue);
    TEST_ASSERT_EQUAL_UINT16(0, queue.len);
    TEST_ASSERT_EQUAL_UINT16(0, queue.fp);
    TEST_ASSERT_EQUAL_UINT16(0, queue.rp);
    TEST_ASSERT_EQUAL_UINT16(0, queue.store_num);

    shell_his_queue_add_cmd(&queue, "help");
    TEST_ASSERT_EQUAL_UINT16(1, queue.len);
    TEST_ASSERT_EQUAL_UINT16(1, shell_his_queue_search_cmd(&queue, "help"));
    TEST_ASSERT_EQUAL_UINT16(0, shell_his_queue_search_cmd(&queue, "other"));

    shell_his_queue_add_cmd(&queue, "version");
    TEST_ASSERT_EQUAL_UINT16(2, queue.len);
    TEST_ASSERT_EQUAL_UINT16(1, shell_his_queue_search_cmd(&queue, "help"));
    TEST_ASSERT_EQUAL_UINT16(2, shell_his_queue_search_cmd(&queue, "version"));
}

static void test_history_copy_item(void)
{
    shell_his_queue_st queue;
    char buf[32];

    shell_his_queue_init(&queue);
    shell_his_queue_add_cmd(&queue, "help");
    shell_his_queue_add_cmd(&queue, "version");

    memset(buf, 0, sizeof(buf));
    shell_his_copy_queue_item(&queue, 1, buf);
    TEST_ASSERT_EQUAL_STRING("help", buf);

    memset(buf, 0, sizeof(buf));
    shell_his_copy_queue_item(&queue, 2, buf);
    TEST_ASSERT_EQUAL_STRING("version", buf);
}

static void test_history_rollover(void)
{
    shell_his_queue_st queue;
    int i;

    shell_his_queue_init(&queue);
    for (i = 0; i < NR_SHELL_MAX_CMD_HISTORY_NUM + 2; i++)
    {
        char cmd[16] = "cmd0";

        cmd[3] = (char)('0' + i);
        shell_his_queue_add_cmd(&queue, cmd);
    }

    TEST_ASSERT_EQUAL_UINT16(NR_SHELL_MAX_CMD_HISTORY_NUM, queue.len);
    TEST_ASSERT_EQUAL_UINT16(0, shell_his_queue_search_cmd(&queue, "cmd0"));
    TEST_ASSERT_EQUAL_UINT16(1, shell_his_queue_search_cmd(&queue, "cmd2"));
    TEST_ASSERT_EQUAL_UINT16(2, shell_his_queue_search_cmd(&queue, "cmd3"));
    TEST_ASSERT_EQUAL_UINT16(3, shell_his_queue_search_cmd(&queue, "cmd4"));
}

static void test_shell_init(void)
{
    shell_st shell;

    memset(&shell, 0, sizeof(shell));
    strcpy(shell.user_name, "test>");

    _shell_init(&shell);
    TEST_ASSERT_EQUAL_UINT16(1, shell.cmd_his.len);
    TEST_ASSERT_EQUAL_UINT16(1, shell.cmd_his.index);
    TEST_ASSERT_EQUAL_UINT16(1, shell_his_queue_search_cmd(&shell.cmd_his,
                                                          "ls cmd"));

    {
        char buf[32];

        memset(buf, 0, sizeof(buf));
        shell_his_copy_queue_item(&shell.cmd_his, 1, buf);
        TEST_ASSERT_EQUAL_STRING("ls cmd", buf);
    }
}

static void test_ansi_line_editing(void)
{
    ansi_st ansi;

    ansi_init(&ansi);
    TEST_ASSERT_EQUAL_INT(0, ansi.counter);
    TEST_ASSERT_EQUAL_INT(-1, ansi.p);
    TEST_ASSERT_EQUAL_STRING("", ansi.current_line);

    TEST_ASSERT_EQUAL_INT('a', ansi_get_char('a', &ansi));
    TEST_ASSERT_EQUAL_INT('b', ansi_get_char('b', &ansi));
    TEST_ASSERT_EQUAL_STRING("ab", ansi.current_line);
    TEST_ASSERT_EQUAL_INT(2, ansi.counter);
    TEST_ASSERT_EQUAL_INT(1, ansi.p);

    TEST_ASSERT_EQUAL_INT('\b', ansi_get_char('\b', &ansi));
    TEST_ASSERT_EQUAL_STRING("a", ansi.current_line);
    TEST_ASSERT_EQUAL_INT(1, ansi.counter);
    TEST_ASSERT_EQUAL_INT(0, ansi.p);

    ansi_clear_current_line(&ansi);
    TEST_ASSERT_EQUAL_INT(0, ansi.counter);
    TEST_ASSERT_EQUAL_INT(-1, ansi.p);
    TEST_ASSERT_EQUAL_STRING("", ansi.current_line);
}

int main(void)
{
    UNITY_BEGIN();

    RUN_TEST(test_default_config);
    RUN_TEST(test_global_instance);
    RUN_TEST(test_history_add_and_search);
    RUN_TEST(test_history_copy_item);
    RUN_TEST(test_history_rollover);
    RUN_TEST(test_shell_init);
    RUN_TEST(test_ansi_line_editing);

    return UNITY_END();
}
