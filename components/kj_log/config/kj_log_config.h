#ifndef KJ_LOG_CONFIG_H
#define KJ_LOG_CONFIG_H

/*
 * kj_log 默认配置。
 *
 * 本文件由 kj_log.h 在定义完 KJ_LOG_LVL_* 之后包含，因此可以引用这些等级
 * 常量。实际工程可以复制 kj_log_config_template.h 为自己的
 * kj_log_config.h，并保证它在 include 路径中优先于本文件。
 *
 * 所有宏都带 #ifndef 保护，允许在包含 kj_log.h 之前预定义并覆盖默认值，
 * 测试和个别翻译单元可以用这种方式注入自己的配置。
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/*
 * 日志输出总开关。
 * 0 = 所有日志宏展开为空（断言仍可按 KJ_LOG_CONFIG_ASSERT_ENABLE 生效）；
 * 1 = 按等级输出。
 */
#ifndef KJ_LOG_CONFIG_OUTPUT_ENABLE
#define KJ_LOG_CONFIG_OUTPUT_ENABLE 1
#endif

/*
 * 全局输出等级上限，范围 KJ_LOG_LVL_ASSERT ~ KJ_LOG_LVL_VERBOSE。
 * 文件级 KJ_LOG_LVL 与全局上限同时生效，实际输出等级取两者中的较小值。
 */
#ifndef KJ_LOG_CONFIG_OUTPUT_LVL
#define KJ_LOG_CONFIG_OUTPUT_LVL KJ_LOG_LVL_VERBOSE
#endif

/*
 * 断言开关。
 * 1 = KJ_LOG_ASSERT() 检查条件，失败时打印位置并执行 KJ_LOG_CONFIG_ASSERT_HALT()；
 * 0 = KJ_LOG_ASSERT() 展开为空。
 */
#ifndef KJ_LOG_CONFIG_ASSERT_ENABLE
#define KJ_LOG_CONFIG_ASSERT_ENABLE 1
#endif

/*
 * 断言失败后的停机动作。默认死循环，工程可替换为复位、看门狗或异常处理，
 * 测试中可以定义为 ((void)0) 以便继续执行。
 */
#ifndef KJ_LOG_CONFIG_ASSERT_HALT
#define KJ_LOG_CONFIG_ASSERT_HALT() \
    while (1) \
    { \
    }
#endif

/*
 * 换行符。默认输出后端在每条日志末尾输出它；如果目标打印系统自己会加
 * 换行，可以定义为空字符串 ""。
 */
#ifndef KJ_LOG_CONFIG_NEWLINE_SIGN
#define KJ_LOG_CONFIG_NEWLINE_SIGN "\n"
#endif

/*
 * 日志输出后端。默认重定向到 printf。
 *
 * 参数：
 *   level: 日志等级（KJ_LOG_LVL_*）
 *   tag:   日志标签（字符串）
 *   file:  源文件名 __FILE__
 *   func:  函数名 __func__
 *   line:  行号 __LINE__
 *   ...:   printf 风格的格式串及其参数，至少包含格式串本身
 *
 * 实现必须输出完整的一行（包括换行）。替换示例：
 *
 *   #define KJ_LOG_CONFIG_OUTPUT(level, tag, file, func, line, ...) \
 *       do \
 *       { \
 *           my_console_write(tag, __VA_ARGS__); \
 *       } while (0)
 *
 * 注意：工程只需要重定向这一个宏，kj_log_* 日志宏和 KJ_LOG_ASSERT() 都会
 * 通过它输出。
 */
#ifndef KJ_LOG_CONFIG_OUTPUT
#define KJ_LOG_CONFIG_OUTPUT(level, tag, file, func, line, ...) \
    do \
    { \
        printf("%s:", (tag)); \
        printf(__VA_ARGS__); \
        printf("%s", KJ_LOG_CONFIG_NEWLINE_SIGN); \
    } while (0)
#endif

/*
 * 十六进制转储后端。默认用 printf 输出，按 width 字节换行：
 *   width == 0：所有字节输出在同一行；
 *   width >  0：每 width 字节换行，并带上十六进制偏移。
 *
 * 参数：
 *   tag:   日志标签（字符串）
 *   width: 每行字节数
 *   buf:   待转储数据指针
 *   size:  字节数
 *
 * 目标平台已有专用转储接口时，直接覆盖本宏即可。
 */
#ifndef KJ_LOG_CONFIG_HEXDUMP
#define KJ_LOG_CONFIG_HEXDUMP(tag, width, buf, size) \
    do \
    { \
        const uint8_t *kj_log_hex_bytes = (const uint8_t *)(buf); \
        size_t kj_log_hex_size = (size_t)(size); \
        size_t kj_log_hex_width = (size_t)(width); \
        size_t kj_log_hex_i; \
        printf("%s:", (tag)); \
        for (kj_log_hex_i = 0u; kj_log_hex_i < kj_log_hex_size; ++kj_log_hex_i) \
        { \
            if ((kj_log_hex_width != 0u) && \
                ((kj_log_hex_i % kj_log_hex_width) == 0u)) \
            { \
                printf("\n%04X: ", (unsigned)kj_log_hex_i); \
            } \
            printf(" %02X", (unsigned)kj_log_hex_bytes[kj_log_hex_i]); \
        } \
        printf("%s", KJ_LOG_CONFIG_NEWLINE_SIGN); \
    } while (0)
#endif

#endif /* KJ_LOG_CONFIG_H */
