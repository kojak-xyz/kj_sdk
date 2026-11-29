#ifndef KJ_TIMESTAMP_H
#define KJ_TIMESTAMP_H

#include <stdint.h>

#include "kj_common.h"
#include "kj_timestamp_config.h"

#ifdef __cplusplus
extern "C"
{
#endif

/*
 * kj_timestamp - 时间戳、耗时测量、软延时与日历换算组件（C99）。
 *
 * 组件本身不提供硬件计时器，只提供计时逻辑：
 * - 毫秒/微秒计数的读取、耗时测量和忙等软延时；
 * - UTC 秒与年月日时分秒之间的互相换算，支持固定小时时区。
 *
 * 初始化时由调用方注册毫秒和微秒两个自由运行计数器。计数器应当单调递增，
 * 允许在 uint32_t 范围内回绕；组件用无符号减法计算已经过去的计数，因此
 * 回绕是安全的。单次测量或延时的跨度必须小于 2^32 个计数单位。
 *
 * 日历换算与计时器无关，是纯计算函数，不访问已注册的端口。
 *
 * 线程安全：
 * - get/elapsed 只读取已注册的端口，不修改组件状态；日历换算函数没有共享
 *   状态。它们都可重入。
 * - 是否可以在中断中调用取决于注册的计时器回调本身。
 * - 软延时是忙等，会占满 CPU，不适合在中断或高优先级任务中长时间调用。
 * - kj_timestamp_init()/kj_timestamp_deinit() 不是线程安全的，必须在任何
 *   其它接口调用之前完成，且不能与其它接口并发执行。
 *
 * 本组件只有一份静态状态（已注册的端口），其 retention 属性由
 * KJ_TIMESTAMP_CONFIG_RETENTION 配置；日历换算不需要任何状态。
 */

/*
 * 计时器回调。
 * ctx: 注册端口时传入的上下文，原样传给回调，可以为 NULL。
 * 返回自由运行的计数，单位由注册位置决定：ms_tick 为毫秒，us_tick 为微秒。
 * 计数器必须单调递增，只在 uint32_t 回绕时突变。
 */
typedef uint32_t (*kj_timestamp_tick_fn_t)(void *ctx);

/*
 * 日历时间。
 * year 使用公历年份（例如 2024），month 为 1..12，day 为 1..31，
 * hour 为 0..23，minute/second 为 0..59。
 */
typedef struct kj_timestamp_datetime
{
    uint16_t year;
    uint8_t month;
    uint8_t day;
    uint8_t hour;
    uint8_t minute;
    uint8_t second;
} kj_timestamp_datetime_t;

/*
 * 计时器端口。
 *
 * ms_tick 和 us_tick 都不能为 NULL；ms_ctx/us_ctx 原样传给对应回调，
 * 可以为 NULL。
 */
typedef struct kj_timestamp_port
{
    kj_timestamp_tick_fn_t ms_tick; /* 毫秒计数器 */
    void *ms_ctx;                   /* 毫秒计数器上下文 */
    kj_timestamp_tick_fn_t us_tick; /* 微秒计数器 */
    void *us_ctx;                   /* 微秒计数器上下文 */
} kj_timestamp_port_t;

/*
 * 注册计时器端口。
 *
 * 返回 KJ_OK 表示成功；失败时可能的值：
 * - KJ_ERR_NULL：port 为 NULL；
 * - KJ_ERR_INVALID_PARAM：ms_tick 或 us_tick 为 NULL。
 *
 * 注册失败时不修改原有端口。重复调用会用新端口替换旧端口。
 * 必须在任何其它接口调用之前完成，且不能与其它接口并发执行。
 */
kj_ret_t kj_timestamp_init(const kj_timestamp_port_t *port);

/*
 * 注销计时器端口。
 * 注销后 get/elapsed 返回 0，delay 立即返回，直到重新调用
 * kj_timestamp_init()。日历换算不受影响。
 */
void kj_timestamp_deinit(void);

/*
 * 返回毫秒/微秒计数器的当前值。
 * 未初始化时返回 0。返回值本身允许回绕，通常配合 elapsed 使用。
 */
uint32_t kj_timestamp_get_ms(void);
uint32_t kj_timestamp_get_us(void);

/*
 * 返回从 start_ms/start_us 到当前时刻经过的毫秒/微秒数。
 *
 * start 应为同一计数器上先前取得的 get 返回值。计算使用无符号减法，
 * 计数器回绕时结果仍然正确；但一次测量的跨度必须小于 2^32 个计数单位。
 * 未初始化时返回 0。
 */
uint32_t kj_timestamp_elapsed_ms(uint32_t start_ms);
uint32_t kj_timestamp_elapsed_us(uint32_t start_us);

/*
 * 忙等软延时。
 *
 * delay_ms 使用毫秒计数器，delay_us 使用微秒计数器；延时期间只轮询对应
 * 计数器，不进入低功耗。参数为 0 或端口未初始化时立即返回。
 *
 * 计数器的分辨率决定实际延时精度：例如毫秒计数器只能保证延时不短于
 * 请求值，误差最大约为一个计数单位。如果计数器不再推进，本函数会一直
 * 等待，调用方必须保证延时期间计时器仍在运行。
 */
void kj_timestamp_delay_ms(uint32_t ms);
void kj_timestamp_delay_us(uint32_t us);

/*
 * 把日历时间换算成 UTC 秒（自 1970-01-01 00:00:00 UTC 起）。
 *
 * dt 必须是合法时间：year >= 1970，month 1..12，day 对当月有效，
 * hour 0..23，minute/second 0..59。没有闰秒支持。
 *
 * 返回 KJ_OK 表示成功；失败时可能的值：
 * - KJ_ERR_NULL：dt 或 utc_s 为 NULL；
 * - KJ_ERR_INVALID_PARAM：日期时间字段越界；
 * - KJ_ERR_DATA_SIZE：换算结果超出 uint32_t 能表示的范围
 *   （约 2106-02-07 06:28:15 UTC 之后）。
 *
 * 失败时不修改 *utc_s。
 */
kj_ret_t kj_timestamp_datetime_to_utc(const kj_timestamp_datetime_t *dt,
                                      uint32_t *utc_s);

/*
 * 把 UTC 秒换算成日历时间。
 * 整个 uint32_t 范围都能表示，不会因数值越界失败。
 *
 * 返回 KJ_OK 表示成功；dt 为 NULL 时返回 KJ_ERR_NULL。
 */
kj_ret_t kj_timestamp_utc_to_datetime(uint32_t utc_s,
                                      kj_timestamp_datetime_t *dt);

/*
 * 带固定小时时区的日历换算。
 *
 * timezone 为本地时间相对 UTC 的小时偏移，例如东八区为 8，西五区为 -5，
 * 合法范围 -23..23（只支持整小时偏移）。
 *
 * kj_timestamp_datetime_to_utc_with_tz()：
 *   dt 是本地时间，输出对应的 UTC 秒。
 * kj_timestamp_utc_to_datetime_with_tz()：
 *   utc_s 是 UTC 秒，输出对应的本地日历时间。
 *
 * 返回 KJ_OK 表示成功；除各自的 NULL/字段检查外，还可能返回：
 * - KJ_ERR_INVALID_PARAM：timezone 超出 -23..23；
 * - KJ_ERR_DATA_SIZE：换算结果超出 uint32_t 时间戳范围（例如 UTC 时间
 *   减去西时区偏移后早于 1970-01-01 00:00:00 UTC）。
 *
 * 失败时不修改输出参数。
 */
kj_ret_t kj_timestamp_datetime_to_utc_with_tz(const kj_timestamp_datetime_t *dt,
                                              int8_t timezone,
                                              uint32_t *utc_s);
kj_ret_t kj_timestamp_utc_to_datetime_with_tz(uint32_t utc_s,
                                              int8_t timezone,
                                              kj_timestamp_datetime_t *dt);

/*
 * 计算本地时间当天 00:00:00 对应的 UTC 秒。
 *
 * timezone 含义同上。例如东八区、utc_s 为 2024-01-01 08:00:00 UTC 时，
 * 本地当天 00:00:00 对应的 UTC 时间是 2023-12-31 16:00:00。
 *
 * 返回 KJ_OK 表示成功；失败时可能的值：
 * - KJ_ERR_NULL：day_start_utc_s 为 NULL；
 * - KJ_ERR_INVALID_PARAM：timezone 超出 -23..23；
 * - KJ_ERR_DATA_SIZE：换算结果超出 uint32_t 时间戳范围。
 *
 * 失败时不修改 *day_start_utc_s。
 */
kj_ret_t kj_timestamp_utc_of_local_day_start(int8_t timezone,
                                             uint32_t utc_s,
                                             uint32_t *day_start_utc_s);

#ifdef __cplusplus
}
#endif

#endif /* KJ_TIMESTAMP_H */
