#ifndef KJ_LOG_H
#define KJ_LOG_H

/*
 * kj_log - 纯宏日志接口组件（要求 C99 或更新标准）。
 *
 * 组件本身不实现日志输出，而是把日志调用统一成一组宏，通过配置头
 * 重定向到工程自己的打印系统。默认配置重定向到 printf。
 *
 * 等级模型（数值越小越严重）：
 *   KJ_LOG_LVL_ASSERT  0
 *   KJ_LOG_LVL_ERROR   1
 *   KJ_LOG_LVL_WARN    2
 *   KJ_LOG_LVL_INFO    3
 *   KJ_LOG_LVL_DEBUG   4
 *   KJ_LOG_LVL_VERBOSE 5
 *
 * 一次日志是否参与编译由三个条件同时决定：
 *   1. KJ_LOG_CONFIG_OUTPUT_ENABLE 不为 0；
 *   2. 日志等级 <= KJ_LOG_LVL（文件级上限，默认等于全局上限）；
 *   3. 日志等级 <= KJ_LOG_CONFIG_OUTPUT_LVL（全局上限）。
 *
 * KJ_LOG_LVL 必须在包含本头文件之前定义，因此等级过滤在编译期完成：
 * 被过滤掉的日志宏展开为空，参数不会被求值，也不会产生任何代码或字符串。
 *
 * 文件级用法：
 *   #define KJ_LOG_TAG "wifi"
 *   #define KJ_LOG_LVL KJ_LOG_LVL_INFO
 *   #include "kj_log.h"
 *
 * 之后在本翻译单元内调用 kj_log_i(...)/kj_log_d(...) 等即可。一个翻译单元
 * 只能有一组 KJ_LOG_TAG/KJ_LOG_LVL；需要不同标签时使用带 tag 参数的
 * kj_log_i_tag(tag, ...) 形式。
 *
 * 由于使用 C99 可变参数宏，日志调用至少需要提供一个格式串参数：
 * 合法：kj_log_i("hello")、kj_log_i("x=%d", x)
 * 非法：kj_log_i()
 */

/* 日志等级，数值越小越严重。 */
#define KJ_LOG_LVL_ASSERT   0
#define KJ_LOG_LVL_ERROR    1
#define KJ_LOG_LVL_WARN     2
#define KJ_LOG_LVL_INFO     3
#define KJ_LOG_LVL_DEBUG    4
#define KJ_LOG_LVL_VERBOSE  5

/* 过滤等级的边界值。 */
#define KJ_LOG_FILTER_LVL_SILENT KJ_LOG_LVL_ASSERT
#define KJ_LOG_FILTER_LVL_ALL    KJ_LOG_LVL_VERBOSE

/* 日志等级总数。 */
#define KJ_LOG_LVL_TOTAL_NUM 6


#include "kj_log_config.h"

/*
 * 文件级默认值：KJ_LOG_TAG/KJ_LOG_LVL 需要在包含本头文件之前定义。
 * KJ_LOG_LVL 默认跟随全局上限 KJ_LOG_CONFIG_OUTPUT_LVL。
 */
#ifndef KJ_LOG_TAG
#define KJ_LOG_TAG "NO_TAG"
#endif

#ifndef KJ_LOG_LVL
#define KJ_LOG_LVL KJ_LOG_CONFIG_OUTPUT_LVL
#endif

/*
 * 编译期等级判定，只能在 #if/#ifdef 的常量表达式中使用。
 * 三个条件同时满足才认为该等级的输出是打开的。
 */
#define KJ_LOG_OUTPUT_ENABLED(level) \
    ((KJ_LOG_CONFIG_OUTPUT_ENABLE != 0) && \
     ((level) <= (KJ_LOG_LVL)) && \
     ((level) <= (KJ_LOG_CONFIG_OUTPUT_LVL)))

/*
 * 断言。条件为假时通过配置的输出后端打印位置信息，然后执行
 * KJ_LOG_CONFIG_ASSERT_HALT()。默认的 halt 是死循环，可在配置头中换成
 * 工程自己的复位、看门狗或异常处理。
 *
 * KJ_LOG_CONFIG_ASSERT_ENABLE 为 0 时 KJ_LOG_ASSERT() 展开为空；输出被
 * KJ_LOG_CONFIG_OUTPUT_ENABLE 关闭时断言仍然生效，但不会打印。
 */
#if KJ_LOG_CONFIG_ASSERT_ENABLE
#if KJ_LOG_CONFIG_OUTPUT_ENABLE
#define KJ_LOG_ASSERT_PRINT(...) \
    KJ_LOG_CONFIG_OUTPUT(KJ_LOG_LVL_ASSERT, KJ_LOG_TAG, \
                         __FILE__, __func__, __LINE__, __VA_ARGS__)
#else
#define KJ_LOG_ASSERT_PRINT(...) ((void)0)
#endif

#define KJ_LOG_ASSERT(expr) \
    do \
    { \
        if (!(expr)) \
        { \
            KJ_LOG_ASSERT_PRINT("##Assert! f:%s l:%d", __func__, __LINE__); \
            KJ_LOG_CONFIG_ASSERT_HALT(); \
        } \
    } while (0)
#else
#define KJ_LOG_ASSERT(expr) ((void)0)
#endif

/*
 * 日志宏：使用文件级 KJ_LOG_TAG。
 * 被过滤掉时展开为 ((void)0)，参数不会被求值。
 */
#if KJ_LOG_OUTPUT_ENABLED(KJ_LOG_LVL_ASSERT)
#define kj_log_a(...) \
    KJ_LOG_CONFIG_OUTPUT(KJ_LOG_LVL_ASSERT, KJ_LOG_TAG, \
                         __FILE__, __func__, __LINE__, __VA_ARGS__)
#else
#define kj_log_a(...) ((void)0)
#endif

#if KJ_LOG_OUTPUT_ENABLED(KJ_LOG_LVL_ERROR)
#define kj_log_e(...) \
    KJ_LOG_CONFIG_OUTPUT(KJ_LOG_LVL_ERROR, KJ_LOG_TAG, \
                         __FILE__, __func__, __LINE__, __VA_ARGS__)
#else
#define kj_log_e(...) ((void)0)
#endif

#if KJ_LOG_OUTPUT_ENABLED(KJ_LOG_LVL_WARN)
#define kj_log_w(...) \
    KJ_LOG_CONFIG_OUTPUT(KJ_LOG_LVL_WARN, KJ_LOG_TAG, \
                         __FILE__, __func__, __LINE__, __VA_ARGS__)
#else
#define kj_log_w(...) ((void)0)
#endif

#if KJ_LOG_OUTPUT_ENABLED(KJ_LOG_LVL_INFO)
#define kj_log_i(...) \
    KJ_LOG_CONFIG_OUTPUT(KJ_LOG_LVL_INFO, KJ_LOG_TAG, \
                         __FILE__, __func__, __LINE__, __VA_ARGS__)
#else
#define kj_log_i(...) ((void)0)
#endif

#if KJ_LOG_OUTPUT_ENABLED(KJ_LOG_LVL_DEBUG)
#define kj_log_d(...) \
    KJ_LOG_CONFIG_OUTPUT(KJ_LOG_LVL_DEBUG, KJ_LOG_TAG, \
                         __FILE__, __func__, __LINE__, __VA_ARGS__)
#else
#define kj_log_d(...) ((void)0)
#endif

#if KJ_LOG_OUTPUT_ENABLED(KJ_LOG_LVL_VERBOSE)
#define kj_log_v(...) \
    KJ_LOG_CONFIG_OUTPUT(KJ_LOG_LVL_VERBOSE, KJ_LOG_TAG, \
                         __FILE__, __func__, __LINE__, __VA_ARGS__)
#else
#define kj_log_v(...) ((void)0)
#endif

/*
 * 带显式标签的日志宏，等级过滤规则与上面完全相同。
 * 适用于同一个翻译单元需要输出多个模块标签的场景。
 */
#if KJ_LOG_OUTPUT_ENABLED(KJ_LOG_LVL_ASSERT)
#define kj_log_a_tag(tag, ...) \
    KJ_LOG_CONFIG_OUTPUT(KJ_LOG_LVL_ASSERT, (tag), \
                         __FILE__, __func__, __LINE__, __VA_ARGS__)
#else
#define kj_log_a_tag(tag, ...) ((void)0)
#endif

#if KJ_LOG_OUTPUT_ENABLED(KJ_LOG_LVL_ERROR)
#define kj_log_e_tag(tag, ...) \
    KJ_LOG_CONFIG_OUTPUT(KJ_LOG_LVL_ERROR, (tag), \
                         __FILE__, __func__, __LINE__, __VA_ARGS__)
#else
#define kj_log_e_tag(tag, ...) ((void)0)
#endif

#if KJ_LOG_OUTPUT_ENABLED(KJ_LOG_LVL_WARN)
#define kj_log_w_tag(tag, ...) \
    KJ_LOG_CONFIG_OUTPUT(KJ_LOG_LVL_WARN, (tag), \
                         __FILE__, __func__, __LINE__, __VA_ARGS__)
#else
#define kj_log_w_tag(tag, ...) ((void)0)
#endif

#if KJ_LOG_OUTPUT_ENABLED(KJ_LOG_LVL_INFO)
#define kj_log_i_tag(tag, ...) \
    KJ_LOG_CONFIG_OUTPUT(KJ_LOG_LVL_INFO, (tag), \
                         __FILE__, __func__, __LINE__, __VA_ARGS__)
#else
#define kj_log_i_tag(tag, ...) ((void)0)
#endif

#if KJ_LOG_OUTPUT_ENABLED(KJ_LOG_LVL_DEBUG)
#define kj_log_d_tag(tag, ...) \
    KJ_LOG_CONFIG_OUTPUT(KJ_LOG_LVL_DEBUG, (tag), \
                         __FILE__, __func__, __LINE__, __VA_ARGS__)
#else
#define kj_log_d_tag(tag, ...) ((void)0)
#endif

#if KJ_LOG_OUTPUT_ENABLED(KJ_LOG_LVL_VERBOSE)
#define kj_log_v_tag(tag, ...) \
    KJ_LOG_CONFIG_OUTPUT(KJ_LOG_LVL_VERBOSE, (tag), \
                         __FILE__, __func__, __LINE__, __VA_ARGS__)
#else
#define kj_log_v_tag(tag, ...) ((void)0)
#endif

/*
 * 十六进制转储。只有有效等级达到 DEBUG 时才展开，使用文件级 KJ_LOG_TAG。
 * 实际的转储实现由配置头中的 KJ_LOG_CONFIG_HEXDUMP(tag, width, buf, size)
 * 提供；默认实现用 printf 按 width 字节换行输出。
 */
#if KJ_LOG_OUTPUT_ENABLED(KJ_LOG_LVL_DEBUG)
#define kj_log_hexdump(width, buf, size) \
    KJ_LOG_CONFIG_HEXDUMP(KJ_LOG_TAG, (width), (buf), (size))
#define kj_log_hexdump_tag(tag, width, buf, size) \
    KJ_LOG_CONFIG_HEXDUMP((tag), (width), (buf), (size))
#else
#define kj_log_hexdump(width, buf, size) ((void)0)
#define kj_log_hexdump_tag(tag, width, buf, size) ((void)0)
#endif

#endif /* KJ_LOG_H */
