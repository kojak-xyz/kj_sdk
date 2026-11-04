#include "log_capture.h"

#include <stdarg.h>

capture_t g_capture;

void capture_reset(void)
{
    memset(&g_capture, 0, sizeof(g_capture));
}

void capture_output(int level, const char *tag, const char *file,
                    const char *func, int line, const char *fmt, ...)
{
    capture_entry_t *entry;
    va_list args;

    if (g_capture.calls >= CAPTURE_MAX_CALLS)
    {
        return;
    }

    entry = &g_capture.entries[g_capture.calls];
    entry->level = level;
    snprintf(entry->tag, sizeof(entry->tag), "%s", (tag != NULL) ? tag : "");
    snprintf(entry->file, sizeof(entry->file), "%s", (file != NULL) ? file : "");
    snprintf(entry->func, sizeof(entry->func), "%s", (func != NULL) ? func : "");
    entry->line = line;

    va_start(args, fmt);
    vsnprintf(entry->text, sizeof(entry->text), fmt, args);
    va_end(args);

    g_capture.calls++;
}

void capture_hexdump(const char *tag, int width, const void *buf, size_t size)
{
    snprintf(g_capture.hex_tag, sizeof(g_capture.hex_tag), "%s",
             (tag != NULL) ? tag : "");
    g_capture.hex_width = width;
    g_capture.hex_buf = (const uint8_t *)buf;
    g_capture.hex_size = size;
    g_capture.hex_calls++;
}
