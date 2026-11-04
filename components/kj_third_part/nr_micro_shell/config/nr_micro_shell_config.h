#ifndef NR_MICRO_SHELL_CONFIG_H
#define NR_MICRO_SHELL_CONFIG_H

/*
 * nr_micro_shell 配置头。
 *
 * nr_micro_shell 是第三方组件（Ji Youzhou），实现代码未做修改。上游配置头
 * 依赖 RT-Thread 和 sihoo 目标工程，本文件把它整理成可移植的默认配置：
 * 输出默认重定向到 printf，可通过下面的宏替换为工程自己的打印接口。
 *
 * 所有宏都带 #ifndef 保护，可在包含 nr_micro_shell.h 之前或用 -D 覆盖。
 */

#include <stdio.h>

/* 命令行缓冲区大小。 */
#ifndef NR_ANSI_LINE_SIZE
#define NR_ANSI_LINE_SIZE 100
#endif

/* 用户名最大长度。 */
#ifndef NR_SHELL_USER_NAME_MAX_LENGTH
#define NR_SHELL_USER_NAME_MAX_LENGTH 30
#endif

/* 命令名最大长度。 */
#ifndef NR_SHELL_CMD_NAME_MAX_LENGTH
#define NR_SHELL_CMD_NAME_MAX_LENGTH 12
#endif

/* 命令缓冲区大小，默认与命令行缓冲区一致。 */
#ifndef NR_SHELL_CMD_LINE_MAX_LENGTH
#define NR_SHELL_CMD_LINE_MAX_LENGTH NR_ANSI_LINE_SIZE
#endif

/* 单条命令的最大参数个数。 */
#ifndef NR_SHELL_CMD_PARAS_MAX_NUM
#define NR_SHELL_CMD_PARAS_MAX_NUM 10
#endif

/* 历史命令条数上限。 */
#ifndef NR_SHELL_MAX_CMD_HISTORY_NUM
#define NR_SHELL_MAX_CMD_HISTORY_NUM 3
#endif

/* 历史命令缓存字节数。 */
#ifndef NR_SHELL_CMD_HISTORY_BUF_LENGTH
#define NR_SHELL_CMD_HISTORY_BUF_LENGTH 253
#endif

/* shell 提示符。 */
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

/* 终端是否支持完整 ANSI 控制序列。 */
#ifndef NR_SHLL_FULL_ANSI
#define NR_SHLL_FULL_ANSI 1
#endif

/* 是否显示启动 logo。默认关闭；需要时定义本宏。 */
/* #define NR_SHELL_SHOW_LOG */

/*
 * 1 = 使用 NR_SHELL_CMD_EXPORT() 导出命令，命令表依赖链接器按 section 名称
 *     排布（上游默认方式，需要目标工程的链接脚本配合）；
 * 0 = 使用调用方提供的 static_cmd[] 数组，不依赖链接器 section 排序。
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
 * 日志输出接口。
 * 默认直接使用 printf；目标工程可定义 shell_printf 为 rt_kprintf 或自己的
 * 打印函数。注意它是对象式宏，调用形式保持为 shell_printf(...)。
 */
#ifndef shell_printf
#define shell_printf printf
#endif

/* 上游 sihoo 配置中的便捷宏，库内部未使用。使用 C99 写法，避免 ##__VA_ARGS__。 */
#ifndef shell_printf_nl
#define shell_printf_nl(...) (shell_printf(__VA_ARGS__), shell_printf("\r\n"))
#endif

/* 单字符输出接口，默认使用 putchar。 */
#ifndef ansi_show_char
#define ansi_show_char(x) putchar((int)(x))
#endif

#endif /* NR_MICRO_SHELL_CONFIG_H */
