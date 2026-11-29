/**
 * @file kj_timestamp.c
 * @brief kj_timestamp：计时逻辑与 UTC/日历换算。
 */

#include "kj_timestamp.h"

#include <stdbool.h>
#include <stddef.h>

/* 已注册的计时器端口。retention 属性由配置头决定。 */
KJ_TIMESTAMP_CONFIG_RETENTION static kj_timestamp_port_t m_port;

static const uint8_t m_days_in_month[12] =
    {31u, 28u, 31u, 30u, 31u, 30u, 31u, 31u, 30u, 31u, 30u, 31u};

static bool kj_timestamp_is_leap_year(uint32_t year)
{
    return ((year % 4u == 0u) && (year % 100u != 0u)) || (year % 400u == 0u);
}

static uint8_t kj_timestamp_month_days(uint32_t year, uint32_t month)
{
    if ((month == 2u) && kj_timestamp_is_leap_year(year))
    {
        return 29u;
    }

    return m_days_in_month[month - 1u];
}

static kj_ret_t kj_timestamp_validate_datetime(const kj_timestamp_datetime_t *dt)
{
    if (dt->year < 1970u)
    {
        return KJ_ERR_INVALID_PARAM;
    }

    if ((dt->month < 1u) || (dt->month > 12u))
    {
        return KJ_ERR_INVALID_PARAM;
    }

    if ((dt->day < 1u) || (dt->day > kj_timestamp_month_days(dt->year, dt->month)))
    {
        return KJ_ERR_INVALID_PARAM;
    }

    if (dt->hour > 23u)
    {
        return KJ_ERR_INVALID_PARAM;
    }

    if (dt->minute > 59u)
    {
        return KJ_ERR_INVALID_PARAM;
    }

    if (dt->second > 59u)
    {
        return KJ_ERR_INVALID_PARAM;
    }

    return KJ_OK;
}

static bool kj_timestamp_timezone_valid(int8_t timezone)
{
    return (timezone >= -23) && (timezone <= 23);
}

/*
 * 计算日历时间对应的 UTC 秒，不做合法性检查。
 * 算法来自 Linux 内核 mktime64，1、2 月挪到上一年的年末处理闰日。
 */
static uint64_t kj_timestamp_datetime_to_seconds(const kj_timestamp_datetime_t *dt)
{
    uint32_t year = dt->year;
    uint32_t month = dt->month;
    uint64_t days;

    if (month <= 2u)
    {
        month += 10u;
        year -= 1u;
    }
    else
    {
        month -= 2u;
    }

    days = ((uint64_t)year * 365u)
           + ((uint64_t)year / 4u)
           - ((uint64_t)year / 100u)
           + ((uint64_t)year / 400u)
           + ((367u * (uint64_t)month) / 12u)
           + (uint64_t)dt->day
           - 719499u;

    return (((days * 24u) + (uint64_t)dt->hour) * 60u + (uint64_t)dt->minute)
               * 60u
           + (uint64_t)dt->second;
}

static kj_ret_t kj_timestamp_store_utc(uint64_t seconds, uint32_t *utc_s)
{
    if (seconds > 0xFFFFFFFFu)
    {
        return KJ_ERR_DATA_SIZE;
    }

    *utc_s = (uint32_t)seconds;

    return KJ_OK;
}

kj_ret_t kj_timestamp_init(const kj_timestamp_port_t *port)
{
    if (port == NULL)
    {
        return KJ_ERR_NULL;
    }

    if ((port->ms_tick == NULL) || (port->us_tick == NULL))
    {
        return KJ_ERR_INVALID_PARAM;
    }

    m_port = *port;

    return KJ_OK;
}

void kj_timestamp_deinit(void)
{
    m_port.ms_tick = NULL;
    m_port.ms_ctx = NULL;
    m_port.us_tick = NULL;
    m_port.us_ctx = NULL;
}

uint32_t kj_timestamp_get_ms(void)
{
    if (m_port.ms_tick == NULL)
    {
        return 0u;
    }

    return m_port.ms_tick(m_port.ms_ctx);
}

uint32_t kj_timestamp_get_us(void)
{
    if (m_port.us_tick == NULL)
    {
        return 0u;
    }

    return m_port.us_tick(m_port.us_ctx);
}

uint32_t kj_timestamp_elapsed_ms(uint32_t start_ms)
{
    if (m_port.ms_tick == NULL)
    {
        return 0u;
    }

    return m_port.ms_tick(m_port.ms_ctx) - start_ms;
}

uint32_t kj_timestamp_elapsed_us(uint32_t start_us)
{
    if (m_port.us_tick == NULL)
    {
        return 0u;
    }

    return m_port.us_tick(m_port.us_ctx) - start_us;
}

void kj_timestamp_delay_ms(uint32_t ms)
{
    kj_timestamp_tick_fn_t tick;
    void *ctx;
    uint32_t start_ms;

    if ((ms == 0u) || (m_port.ms_tick == NULL))
    {
        return;
    }

    tick = m_port.ms_tick;
    ctx = m_port.ms_ctx;
    start_ms = tick(ctx);

    while ((tick(ctx) - start_ms) < ms)
    {
    }
}

void kj_timestamp_delay_us(uint32_t us)
{
    kj_timestamp_tick_fn_t tick;
    void *ctx;
    uint32_t start_us;

    if ((us == 0u) || (m_port.us_tick == NULL))
    {
        return;
    }

    tick = m_port.us_tick;
    ctx = m_port.us_ctx;
    start_us = tick(ctx);

    while ((tick(ctx) - start_us) < us)
    {
    }
}

kj_ret_t kj_timestamp_datetime_to_utc(const kj_timestamp_datetime_t *dt,
                                      uint32_t *utc_s)
{
    kj_ret_t ret;

    if ((dt == NULL) || (utc_s == NULL))
    {
        return KJ_ERR_NULL;
    }

    ret = kj_timestamp_validate_datetime(dt);
    if (ret != KJ_OK)
    {
        return ret;
    }

    return kj_timestamp_store_utc(kj_timestamp_datetime_to_seconds(dt), utc_s);
}

kj_ret_t kj_timestamp_utc_to_datetime(uint32_t utc_s,
                                      kj_timestamp_datetime_t *dt)
{
    uint32_t seconds;
    uint32_t days;
    uint32_t year;
    uint32_t year_days;
    uint32_t month;
    uint32_t month_days;

    if (dt == NULL)
    {
        return KJ_ERR_NULL;
    }

    seconds = utc_s;
    dt->second = (uint8_t)(seconds % 60u);
    seconds /= 60u;
    dt->minute = (uint8_t)(seconds % 60u);
    seconds /= 60u;
    dt->hour = (uint8_t)(seconds % 24u);
    seconds /= 24u;

    days = seconds;

    year = 1970u;
    year_days = kj_timestamp_is_leap_year(year) ? 366u : 365u;
    while (days >= year_days)
    {
        days -= year_days;
        year++;
        year_days = kj_timestamp_is_leap_year(year) ? 366u : 365u;
    }
    dt->year = (uint16_t)year;

    month = 1u;
    month_days = kj_timestamp_month_days(year, month);
    while (days >= month_days)
    {
        days -= month_days;
        month++;
        month_days = kj_timestamp_month_days(year, month);
    }
    dt->month = (uint8_t)month;
    dt->day = (uint8_t)(days + 1u);

    return KJ_OK;
}

kj_ret_t kj_timestamp_datetime_to_utc_with_tz(const kj_timestamp_datetime_t *dt,
                                              int8_t timezone,
                                              uint32_t *utc_s)
{
    int64_t local_seconds;
    int64_t utc_seconds;
    kj_ret_t ret;

    if ((dt == NULL) || (utc_s == NULL))
    {
        return KJ_ERR_NULL;
    }

    if (!kj_timestamp_timezone_valid(timezone))
    {
        return KJ_ERR_INVALID_PARAM;
    }

    ret = kj_timestamp_validate_datetime(dt);
    if (ret != KJ_OK)
    {
        return ret;
    }

    local_seconds = (int64_t)kj_timestamp_datetime_to_seconds(dt);
    utc_seconds = local_seconds - ((int64_t)timezone * 3600);

    if ((utc_seconds < 0) || (utc_seconds > 0xFFFFFFFFLL))
    {
        return KJ_ERR_DATA_SIZE;
    }

    *utc_s = (uint32_t)utc_seconds;

    return KJ_OK;
}

kj_ret_t kj_timestamp_utc_to_datetime_with_tz(uint32_t utc_s,
                                              int8_t timezone,
                                              kj_timestamp_datetime_t *dt)
{
    int64_t local_seconds;

    if (dt == NULL)
    {
        return KJ_ERR_NULL;
    }

    if (!kj_timestamp_timezone_valid(timezone))
    {
        return KJ_ERR_INVALID_PARAM;
    }

    local_seconds = (int64_t)utc_s + ((int64_t)timezone * 3600);

    if ((local_seconds < 0) || (local_seconds > 0xFFFFFFFFLL))
    {
        return KJ_ERR_DATA_SIZE;
    }

    return kj_timestamp_utc_to_datetime((uint32_t)local_seconds, dt);
}

kj_ret_t kj_timestamp_utc_of_local_day_start(int8_t timezone,
                                             uint32_t utc_s,
                                             uint32_t *day_start_utc_s)
{
    kj_timestamp_datetime_t dt;
    kj_ret_t ret;

    if (day_start_utc_s == NULL)
    {
        return KJ_ERR_NULL;
    }

    if (!kj_timestamp_timezone_valid(timezone))
    {
        return KJ_ERR_INVALID_PARAM;
    }

    ret = kj_timestamp_utc_to_datetime_with_tz(utc_s, timezone, &dt);
    if (ret != KJ_OK)
    {
        return ret;
    }

    dt.hour = 0u;
    dt.minute = 0u;
    dt.second = 0u;

    return kj_timestamp_datetime_to_utc_with_tz(&dt, timezone, day_start_utc_s);
}
