#ifndef NR_MICRO_SHELL_CONFIG_H
#define NR_MICRO_SHELL_CONFIG_H

/*
 * nr_micro_shell 配置头模板。
 *
 * 使用方法：把本文件复制为 nr_micro_shell_config.h，放到你的工程中，并保证
 * 该目录在 include 路径中优先于组件自带的 config/。
 */

#include <stdio.h>

#ifndef NR_ANSI_LINE_SIZE
#define NR_ANSI_LINE_SIZE 100
#endif

#ifndef NR_SHELL_USER_NAME_MAX_LENGTH
#define NR_SHELL_USER_NAME_MAX_LENGTH 30
#endif

#ifndef NR_SHELL_CMD_NAME_MAX_LENGTH
#define NR_SHELL_CMD_NAME_MAX_LENGTH 12
#endif

#ifndef NR_SHELL_CMD_LINE_MAX_LENGTH
#define NR_SHELL_CMD_LINE_MAX_LENGTH NR_ANSI_LINE_SIZE
#endif

#ifndef NR_SHELL_CMD_PARAS_MAX_NUM
#define NR_SHELL_CMD_PARAS_MAX_NUM 10
#endif

#ifndef NR_SHELL_MAX_CMD_HISTORY_NUM
#define NR_SHELL_MAX_CMD_HISTORY_NUM 3
#endif

#ifndef NR_SHELL_CMD_HISTORY_BUF_LENGTH
#define NR_SHELL_CMD_HISTORY_BUF_LENGTH 253
#endif

#ifndef NR_SHELL_USER_NAME
#define NR_SHELL_USER_NAME "nr>"
#endif

/*
 * 行结束符：
 * 0 = \n
 * 1 = \r
 * 2 = \r\n
 */
#ifndef NR_SHELL_END_OF_LINE
#define NR_SHELL_END_OF_LINE 0
#endif

#ifndef NR_SHLL_FULL_ANSI
#define NR_SHLL_FULL_ANSI 1
#endif

/* #define NR_SHELL_SHOW_LOG */

/*
 * 1 = 使用 NR_SHELL_CMD_EXPORT() 导出命令（上游默认，依赖链接器 section 排布）；
 * 0 = 使用调用方提供的 static_cmd[] 数组。
 */
#ifndef NR_SHELL_CONFIG_USING_EXPORT_CMD
#define NR_SHELL_CONFIG_USING_EXPORT_CMD 1
#endif

#if NR_SHELL_CONFIG_USING_EXPORT_CMD
#ifndef NR_SHELL_USING_EXPORT_CMD
#define NR_SHELL_USING_EXPORT_CMD
#endif
#elif defined(NR_SHELL_USING_EXPORT_CMD)
#error "NR_SHELL_CONFIG_USING_EXPORT_CMD=0 conflicts with NR_SHELL_USING_EXPORT_CMD"
#endif

/*
 * 默认使用 printf。目标工程可覆盖为：
 *   #define shell_printf rt_kprintf
 * 或
 *   #define shell_printf my_console_printf
 */
#ifndef shell_printf
#define shell_printf printf
#endif

/* 输出并追加 CRLF。库内部未使用，保留上游配置中的名字。 */
#ifndef shell_printf_nl
#define shell_printf_nl(...) (shell_printf(__VA_ARGS__), shell_printf("\r\n"))
#endif

#ifndef ansi_show_char
#define ansi_show_char(x) putchar((int)(x))
#endif

#endif /* NR_MICRO_SHELL_CONFIG_H */
