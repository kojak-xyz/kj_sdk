/**
 * @file kj_log_port.c
 * @brief kj_log 输出端口：保存并转发到已注册的后端。
 */

#include "kj_log_port.h"

static kj_log_output_cb_t m_output_cb;
static kj_log_hexdump_cb_t m_hexdump_cb;

void kj_log_set_output(kj_log_output_cb_t cb)
{
    m_output_cb = cb;
}

void kj_log_set_hexdump(kj_log_hexdump_cb_t cb)
{
    m_hexdump_cb = cb;
}

void kj_log_port_write(uint8_t level, const char *tag, const char *fmt, ...)
{
    va_list ap;

    if (m_output_cb == NULL)
    {
        return;
    }

    va_start(ap, fmt);
    m_output_cb(level, tag, fmt, ap);
    va_end(ap);
}

void kj_log_port_hexdump(const char *tag, size_t width,
                         const uint8_t *buf, size_t size)
{
    if (m_hexdump_cb == NULL)
    {
        return;
    }

    m_hexdump_cb(tag, width, buf, size);
}
