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

#include "kj_log_port.h"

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
 * 1 = KJ_ASSERT() 检查条件，失败时打印位置并执行 KJ_LOG_CONFIG_ASSERT_HALT()；
 * 0 = KJ_ASSERT() 展开为空。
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
 * 换行符。保留给自定义输出后端使用；kj_log 自带的注册端口不读取它，
 * 实际换行由注册的后端决定。
 */
#ifndef KJ_LOG_CONFIG_NEWLINE_SIGN
#define KJ_LOG_CONFIG_NEWLINE_SIGN "\n"
#endif

/*
 * 日志输出后端。转发到 kj_log 的输出端口，由注册的后端完成实际输出。
 *
 * 参数：
 *   level: 日志等级（KJ_LOG_LVL_*）
 *   tag:   日志标签（字符串）
 *   ...:   printf 风格的格式串及其参数，至少包含格式串本身
 *
 * 不传 __FILE__ / __func__ / __LINE__，避免每个日志点生成额外字符串常量。
 * 实际输出（包括换行）由注册到 kj_log_set_output() 的后端负责。未注册
 * 后端时日志静默丢弃。工程也可以覆盖本宏直接绑定自己的打印系统。
 */
#ifndef KJ_LOG_CONFIG_OUTPUT
#define KJ_LOG_CONFIG_OUTPUT(level, tag, ...) \
    kj_log_port_write((uint8_t)(level), (tag), __VA_ARGS__)
#endif

/*
 * 十六进制转储后端。转发到 kj_log 的转储端口。
 *   width == 0：所有字节输出在同一行；
 *   width >  0：每 width 字节换行，并带上十六进制偏移。
 *
 * 参数：
 *   tag:   日志标签（字符串）
 *   width: 每行字节数
 *   buf:   待转储数据指针
 *   size:  字节数
 *
 * 实际转储格式由注册到 kj_log_set_hexdump() 的后端决定。
 */
#ifndef KJ_LOG_CONFIG_HEXDUMP
#define KJ_LOG_CONFIG_HEXDUMP(tag, width, buf, size) \
    kj_log_port_hexdump((tag), (size_t)(width), \
                        (const uint8_t *)(buf), (size_t)(size))
#endif

#endif /* KJ_LOG_CONFIG_H */
