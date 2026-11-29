#ifndef KJ_LOG_PORT_H
#define KJ_LOG_PORT_H

/*
 * kj_log 输出端口。
 *
 * kj_log 的宏只负责编译期等级过滤和参数转发，实际输出由注册到本端口的
 * 后端函数完成。未注册后端时，日志静默丢弃。
 *
 * 本端口只依赖 C 标准库，不引用任何 service 符号，因此 common 层不会
 * 反向依赖上层。
 */

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/*
 * 输出回调。参数与 KJ_LOG_CONFIG_OUTPUT 一一对应：
 *   level: 日志等级，数值与 KJ_LOG_LVL_* 一致；
 *   tag:   日志标签；
 *   fmt:   printf 风格格式串；
 *   ap:    对应可变参数。
 */
typedef void (*kj_log_output_cb_t)(uint8_t level, const char *tag,
                                   const char *fmt, va_list ap);

/*
 * 十六进制转储回调。参数与 KJ_LOG_CONFIG_HEXDUMP 一一对应。
 */
typedef void (*kj_log_hexdump_cb_t)(const char *tag, size_t width,
                                    const uint8_t *buf, size_t size);

/*
 * 注册/注销后端。传 NULL 表示注销。
 * 同一时刻只保留一个输出后端和一个转储后端。
 */
void kj_log_set_output(kj_log_output_cb_t cb);
void kj_log_set_hexdump(kj_log_hexdump_cb_t cb);

/*
 * 供 kj_log_config.h 的宏调用。参数转发给已注册后端；未注册时直接返回。
 */
void kj_log_port_write(uint8_t level, const char *tag, const char *fmt, ...);
void kj_log_port_hexdump(const char *tag, size_t width,
                         const uint8_t *buf, size_t size);

#ifdef __cplusplus
}
#endif

#endif /* KJ_LOG_PORT_H */
