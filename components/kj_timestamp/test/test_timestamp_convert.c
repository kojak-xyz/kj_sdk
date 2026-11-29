#include "unity.h"

#include "kj_timestamp.h"

#include <stddef.h>

/*
 * UTC 与日历时间互转测试：已知时间点、闰年、往返换算、时区和边界。
 */

static kj_timestamp_datetime_t make_dt(uint16_t year,
                                       uint8_t month,
                                       uint8_t day,
                                       uint8_t hour,
                                       uint8_t minute,
                                       uint8_t second)
{
    kj_timestamp_datetime_t dt;

    dt.year = year;
    dt.month = month;
    dt.day = day;
    dt.hour = hour;
    dt.minute = minute;
    dt.second = second;

    return dt;
}

static void assert_datetime_equal(kj_timestamp_datetime_t expected,
                                  kj_timestamp_datetime_t actual)
{
    TEST_ASSERT_EQUAL_UINT16(expected.year, actual.year);
    TEST_ASSERT_EQUAL_UINT8(expected.month, actual.month);
    TEST_ASSERT_EQUAL_UINT8(expected.day, actual.day);
    TEST_ASSERT_EQUAL_UINT8(expected.hour, actual.hour);
    TEST_ASSERT_EQUAL_UINT8(expected.minute, actual.minute);
    TEST_ASSERT_EQUAL_UINT8(expected.second, actual.second);
}

void setUp(void)
{
}

void tearDown(void)
{
}

static void test_epoch_start(void)
{
    kj_timestamp_datetime_t dt = make_dt(1970u, 1u, 1u, 0u, 0u, 0u);
    kj_timestamp_datetime_t out;
    uint32_t utc_s = 1u;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_timestamp_datetime_to_utc(&dt, &utc_s));
    TEST_ASSERT_EQUAL_UINT32(0u, utc_s);

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_timestamp_utc_to_datetime(0u, &out));
    assert_datetime_equal(dt, out);
}

static void test_known_dates(void)
{
    struct
    {
        kj_timestamp_datetime_t dt;
        uint32_t utc_s;
    } cases[] = {
        {{2000u, 1u, 1u, 0u, 0u, 0u}, 946684800u},
        {{2024u, 1u, 1u, 0u, 0u, 0u}, 1704067200u},
        {{2024u, 2u, 29u, 0u, 0u, 0u}, 1709164800u},
        {{2000u, 2u, 29u, 0u, 0u, 0u}, 951782400u},
        {{2024u, 2u, 29u, 12u, 34u, 56u}, 1709210096u},
        {{2106u, 2u, 7u, 6u, 28u, 15u}, 0xFFFFFFFFu},
    };
    kj_timestamp_datetime_t out;
    uint32_t utc_s;
    size_t i;

    for (i = 0u; i < (sizeof(cases) / sizeof(cases[0])); i++)
    {
        TEST_ASSERT_EQUAL_UINT32(KJ_OK,
                                 kj_timestamp_datetime_to_utc(&cases[i].dt,
                                                              &utc_s));
        TEST_ASSERT_EQUAL_UINT32(cases[i].utc_s, utc_s);

        TEST_ASSERT_EQUAL_UINT32(KJ_OK,
                                 kj_timestamp_utc_to_datetime(cases[i].utc_s,
                                                              &out));
        assert_datetime_equal(cases[i].dt, out);
    }
}

static void test_round_trip_sample_timestamps(void)
{
    static const uint32_t m_sample_utc[] = {
        0u, 1u, 59u, 60u, 3599u, 3600u, 86399u, 86400u,
        951782400u, 1704067200u, 1709164800u, 0xFFFFFFFFu,
    };
    kj_timestamp_datetime_t dt;
    uint32_t utc_s;
    size_t i;

    for (i = 0u; i < (sizeof(m_sample_utc) / sizeof(m_sample_utc[0])); i++)
    {
        TEST_ASSERT_EQUAL_UINT32(KJ_OK,
                                 kj_timestamp_utc_to_datetime(m_sample_utc[i],
                                                              &dt));
        TEST_ASSERT_EQUAL_UINT32(KJ_OK,
                                 kj_timestamp_datetime_to_utc(&dt, &utc_s));
        TEST_ASSERT_EQUAL_UINT32(m_sample_utc[i], utc_s);
    }
}

static void test_leap_year_rules(void)
{
    kj_timestamp_datetime_t dt;
    uint32_t utc_s;

    /* 2000 是闰年，2 月 29 日合法。 */
    dt = make_dt(2000u, 2u, 29u, 0u, 0u, 0u);
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_timestamp_datetime_to_utc(&dt, &utc_s));

    /* 2023 不是闰年。 */
    dt = make_dt(2023u, 2u, 29u, 0u, 0u, 0u);
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_PARAM,
                             kj_timestamp_datetime_to_utc(&dt, &utc_s));

    /* 2100 能被 100 整除但不能被 400 整除，不是闰年。 */
    dt = make_dt(2100u, 2u, 29u, 0u, 0u, 0u);
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_PARAM,
                             kj_timestamp_datetime_to_utc(&dt, &utc_s));
}

static void test_invalid_datetime_fields(void)
{
    kj_timestamp_datetime_t dt;
    uint32_t utc_s;

    dt = make_dt(1969u, 12u, 31u, 23u, 59u, 59u);
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_PARAM,
                             kj_timestamp_datetime_to_utc(&dt, &utc_s));

    dt = make_dt(2024u, 0u, 1u, 0u, 0u, 0u);
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_PARAM,
                             kj_timestamp_datetime_to_utc(&dt, &utc_s));

    dt = make_dt(2024u, 13u, 1u, 0u, 0u, 0u);
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_PARAM,
                             kj_timestamp_datetime_to_utc(&dt, &utc_s));

    dt = make_dt(2024u, 1u, 0u, 0u, 0u, 0u);
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_PARAM,
                             kj_timestamp_datetime_to_utc(&dt, &utc_s));

    dt = make_dt(2024u, 1u, 32u, 0u, 0u, 0u);
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_PARAM,
                             kj_timestamp_datetime_to_utc(&dt, &utc_s));

    dt = make_dt(2024u, 1u, 1u, 24u, 0u, 0u);
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_PARAM,
                             kj_timestamp_datetime_to_utc(&dt, &utc_s));

    dt = make_dt(2024u, 1u, 1u, 0u, 60u, 0u);
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_PARAM,
                             kj_timestamp_datetime_to_utc(&dt, &utc_s));

    dt = make_dt(2024u, 1u, 1u, 0u, 0u, 60u);
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_PARAM,
                             kj_timestamp_datetime_to_utc(&dt, &utc_s));
}

static void test_datetime_to_utc_rejects_null(void)
{
    kj_timestamp_datetime_t dt = make_dt(2024u, 1u, 1u, 0u, 0u, 0u);
    uint32_t utc_s;

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL,
                             kj_timestamp_datetime_to_utc(NULL, &utc_s));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL,
                             kj_timestamp_datetime_to_utc(&dt, NULL));
}

static void test_utc_to_datetime_rejects_null(void)
{
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL,
                             kj_timestamp_utc_to_datetime(0u, NULL));
}

static void test_datetime_to_utc_rejects_out_of_range(void)
{
    kj_timestamp_datetime_t dt;
    uint32_t utc_s = 0u;

    /* uint32_t 最大只能表示到 2106-02-07 06:28:15，2106 年末会溢出。 */
    dt = make_dt(2106u, 12u, 31u, 23u, 59u, 59u);
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_DATA_SIZE,
                             kj_timestamp_datetime_to_utc(&dt, &utc_s));
    TEST_ASSERT_EQUAL_UINT32(0u, utc_s);

    dt = make_dt(65535u, 12u, 31u, 23u, 59u, 59u);
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_DATA_SIZE,
                             kj_timestamp_datetime_to_utc(&dt, &utc_s));
}

static void test_timezone_positive(void)
{
    kj_timestamp_datetime_t dt;
    kj_timestamp_datetime_t out;
    uint32_t utc_s;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
                             kj_timestamp_utc_to_datetime_with_tz(1704067200u,
                                                                  8, &out));
    assert_datetime_equal(make_dt(2024u, 1u, 1u, 8u, 0u, 0u), out);

    dt = make_dt(2024u, 1u, 1u, 8u, 0u, 0u);
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
                             kj_timestamp_datetime_to_utc_with_tz(&dt, 8,
                                                                  &utc_s));
    TEST_ASSERT_EQUAL_UINT32(1704067200u, utc_s);
}

static void test_timezone_negative(void)
{
    kj_timestamp_datetime_t dt;
    kj_timestamp_datetime_t out;
    uint32_t utc_s;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
                             kj_timestamp_utc_to_datetime_with_tz(1704067200u,
                                                                  -5, &out));
    assert_datetime_equal(make_dt(2023u, 12u, 31u, 19u, 0u, 0u), out);

    dt = make_dt(2023u, 12u, 31u, 19u, 0u, 0u);
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
                             kj_timestamp_datetime_to_utc_with_tz(&dt, -5,
                                                                  &utc_s));
    TEST_ASSERT_EQUAL_UINT32(1704067200u, utc_s);
}

static void test_timezone_out_of_range(void)
{
    kj_timestamp_datetime_t dt = make_dt(2024u, 1u, 1u, 0u, 0u, 0u);
    kj_timestamp_datetime_t out;
    uint32_t utc_s;
    uint32_t day_start;

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_PARAM,
                             kj_timestamp_datetime_to_utc_with_tz(&dt, 24,
                                                                  &utc_s));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_PARAM,
                             kj_timestamp_datetime_to_utc_with_tz(&dt, -24,
                                                                  &utc_s));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_PARAM,
                             kj_timestamp_utc_to_datetime_with_tz(0u, 24,
                                                                  &out));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_PARAM,
                             kj_timestamp_utc_to_datetime_with_tz(0u, -24,
                                                                  &out));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_PARAM,
                             kj_timestamp_utc_of_local_day_start(24, 0u,
                                                                 &day_start));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_PARAM,
                             kj_timestamp_utc_of_local_day_start(-24, 0u,
                                                                 &day_start));
}

static void test_timezone_underflow(void)
{
    kj_timestamp_datetime_t dt = make_dt(1970u, 1u, 1u, 0u, 0u, 0u);
    kj_timestamp_datetime_t out;
    uint32_t utc_s;
    uint32_t day_start;

    /* UTC 0 点的本地时间在西时区会早于 1970-01-01。 */
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_DATA_SIZE,
                             kj_timestamp_utc_to_datetime_with_tz(0u, -1,
                                                                  &out));

    /* 本地 1970-01-01 00:00 在东时区对应 UTC 前一天。 */
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_DATA_SIZE,
                             kj_timestamp_datetime_to_utc_with_tz(&dt, 1,
                                                                  &utc_s));

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_DATA_SIZE,
                             kj_timestamp_utc_of_local_day_start(-1, 0u,
                                                                 &day_start));
}

static void test_timezone_with_tz_rejects_null(void)
{
    kj_timestamp_datetime_t dt = make_dt(2024u, 1u, 1u, 0u, 0u, 0u);
    uint32_t utc_s;

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL,
                             kj_timestamp_datetime_to_utc_with_tz(NULL, 8,
                                                                  &utc_s));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL,
                             kj_timestamp_datetime_to_utc_with_tz(&dt, 8,
                                                                  NULL));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL,
                             kj_timestamp_utc_to_datetime_with_tz(0u, 8,
                                                                  NULL));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL,
                             kj_timestamp_utc_of_local_day_start(8, 0u,
                                                                 NULL));
}

static void test_utc_of_local_day_start(void)
{
    uint32_t day_start;

    /* 东八区：UTC 2024-01-01 00:00 是本地 08:00，当天 0 点 = UTC 前一天 16:00。 */
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
                             kj_timestamp_utc_of_local_day_start(8, 1704067200u,
                                                                 &day_start));
    TEST_ASSERT_EQUAL_UINT32(1704038400u, day_start);

    /* 西五区：UTC 2024-01-01 00:00 是本地 2023-12-31 19:00，当天 0 点 = UTC 05:00。 */
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
                             kj_timestamp_utc_of_local_day_start(-5,
                                                                 1704067200u,
                                                                 &day_start));
    TEST_ASSERT_EQUAL_UINT32(1703998800u, day_start);

    /* UTC：当天 0 点就是当天 UTC 0 点。 */
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
                             kj_timestamp_utc_of_local_day_start(0, 1704100000u,
                                                                 &day_start));
    TEST_ASSERT_EQUAL_UINT32(1704067200u, day_start);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_epoch_start);
    RUN_TEST(test_known_dates);
    RUN_TEST(test_round_trip_sample_timestamps);
    RUN_TEST(test_leap_year_rules);
    RUN_TEST(test_invalid_datetime_fields);
    RUN_TEST(test_datetime_to_utc_rejects_null);
    RUN_TEST(test_utc_to_datetime_rejects_null);
    RUN_TEST(test_datetime_to_utc_rejects_out_of_range);
    RUN_TEST(test_timezone_positive);
    RUN_TEST(test_timezone_negative);
    RUN_TEST(test_timezone_out_of_range);
    RUN_TEST(test_timezone_underflow);
    RUN_TEST(test_timezone_with_tz_rejects_null);
    RUN_TEST(test_utc_of_local_day_start);
    return UNITY_END();
}
