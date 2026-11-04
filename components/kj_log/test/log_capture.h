#ifndef LOG_CAPTURE_H
#define LOG_CAPTURE_H

/*
 * 测试用日志后端：记录 kj_log 传给输出后端的全部参数，供 Unity 断言使用。
 *
 * 测试源文件在包含 kj_log.h 之前包含本头文件，即可把 KJ_LOG_CONFIG_OUTPUT
 * 和 KJ_LOG_CONFIG_HEXDUMP 重定向到这里的记录函数。
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define CAPTURE_MAX_CALLS 8

typedef struct capture_entry
{
    int level;
    char tag[64];
    char file[256];
    char func[64];
    int line;
    char text[256];
} capture_entry_t;

typedef struct capture
{
    int calls;
    capture_entry_t entries[CAPTURE_MAX_CALLS];
    int hex_calls;
    char hex_tag[64];
    int hex_width;
    const uint8_t *hex_buf;
    size_t hex_size;
} capture_t;

extern capture_t g_capture;

void capture_reset(void);

void capture_output(int level, const char *tag, const char *file,
                    const char *func, int line, const char *fmt, ...);

void capture_hexdump(const char *tag, int width, const void *buf, size_t size);

/* 覆盖 kj_log 默认配置中的两个输出后端。 */
#define KJ_LOG_CONFIG_OUTPUT(level, tag, file, func, line, ...) \
    capture_output((level), (tag), (file), (func), (line), __VA_ARGS__)

#define KJ_LOG_CONFIG_HEXDUMP(tag, width, buf, size) \
    capture_hexdump((tag), (width), (buf), (size))

#endif /* LOG_CAPTURE_H */
