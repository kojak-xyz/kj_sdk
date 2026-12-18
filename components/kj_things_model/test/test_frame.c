#include "unity.h"

#include "kj_tm_protocol.h"

#include <string.h>

typedef struct
{
    uint8_t opcode;
    uint8_t tid;
    uint8_t payload[KJ_TM_FRAME_CONTENT_MAX];
    uint16_t payload_len;
    uint16_t count;
} frame_capture_t;

static void capture_handler(void *ctx, const kj_tm_frame_view_t *frame)
{
    frame_capture_t *cap = (frame_capture_t *)ctx;

    cap->opcode = frame->opcode;
    cap->tid = frame->tid;
    cap->payload_len = frame->payload_len;
    if (frame->payload_len > 0u)
    {
        memcpy(cap->payload, frame->payload, frame->payload_len);
    }
    cap->count++;
}

void setUp(void)
{
}

void tearDown(void)
{
}

static void test_crc16_known_vector(void)
{
    const uint8_t data[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};

    TEST_ASSERT_EQUAL_HEX16(0x29B1u, kj_tm_crc16_ccitt(data, (uint16_t)sizeof(data)));
}

static void test_crc32_known_vector(void)
{
    const uint8_t data[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};

    TEST_ASSERT_EQUAL_HEX32(0xCBF43926u, kj_tm_crc32(data, (uint16_t)sizeof(data)));
}

static void test_frame_encode_layout(void)
{
    uint8_t payload[] = {0x11u, 0x22u, 0x33u};
    uint8_t frame[KJ_TM_FRAME_MAX_SIZE];
    uint16_t total;
    uint16_t crc;

    total = kj_tm_frame_encode(frame, (uint16_t)sizeof(frame), 0x03u, 0x07u,
                               payload, (uint16_t)sizeof(payload));

    TEST_ASSERT_EQUAL_UINT16(12u, total);
    TEST_ASSERT_EQUAL_HEX8(0xA5u, frame[0]);
    TEST_ASSERT_EQUAL_HEX8(0x01u, frame[1]);
    TEST_ASSERT_EQUAL_HEX8(0x00u, frame[2]);
    TEST_ASSERT_EQUAL_HEX8(0x05u, frame[3]);
    TEST_ASSERT_EQUAL_HEX8(0x00u, frame[4]);
    TEST_ASSERT_EQUAL_HEX8(0x03u, frame[5]);
    TEST_ASSERT_EQUAL_HEX8(0x07u, frame[6]);
    TEST_ASSERT_EQUAL_HEX8(0x11u, frame[7]);
    TEST_ASSERT_EQUAL_HEX8(0x22u, frame[8]);
    TEST_ASSERT_EQUAL_HEX8(0x33u, frame[9]);
    crc = kj_tm_crc16_ccitt(&frame[1], 9u);
    TEST_ASSERT_EQUAL_HEX8((uint8_t)(crc & 0xFFu), frame[10]);
    TEST_ASSERT_EQUAL_HEX8((uint8_t)(crc >> 8), frame[11]);
}

static void test_frame_encode_rejects_oversize(void)
{
    uint8_t payload[KJ_TM_FRAME_CONTENT_MAX + 1u] = {0};
    uint8_t frame[KJ_TM_FRAME_MAX_SIZE];

    TEST_ASSERT_EQUAL_UINT16(0u, kj_tm_frame_encode(frame, (uint16_t)sizeof(frame), 1u, 1u,
                                                    payload,
                                                    (uint16_t)sizeof(payload)));
    TEST_ASSERT_EQUAL_UINT16(0u, kj_tm_frame_encode(frame, 10u, 1u, 1u, payload, 5u));
}

static void test_parser_reassembles_split_frame(void)
{
    uint8_t payload[] = {0xAAu, 0xBBu, 0xCCu};
    uint8_t frame[KJ_TM_FRAME_MAX_SIZE];
    uint16_t total;
    kj_tm_parser_t parser;
    frame_capture_t cap;
    uint16_t i;

    memset(&cap, 0, sizeof(cap));
    total = kj_tm_frame_encode(frame, (uint16_t)sizeof(frame), 0x09u, 0x5Au,
                               payload, (uint16_t)sizeof(payload));
    TEST_ASSERT_EQUAL_UINT16(12u, total);

    kj_tm_parser_init(&parser);
    for (i = 0; i < total; i++)
    {
        kj_tm_parser_feed(&parser, &frame[i], 1u, capture_handler, &cap);
    }

    TEST_ASSERT_EQUAL_UINT16(1u, cap.count);
    TEST_ASSERT_EQUAL_HEX8(0x09u, cap.opcode);
    TEST_ASSERT_EQUAL_HEX8(0x5Au, cap.tid);
    TEST_ASSERT_EQUAL_UINT16(3u, cap.payload_len);
    TEST_ASSERT_EQUAL_MEMORY(payload, cap.payload, sizeof(payload));
}

static void test_parser_drops_bad_crc(void)
{
    uint8_t payload[] = {0x01u};
    uint8_t frame[KJ_TM_FRAME_MAX_SIZE];
    uint16_t total;
    kj_tm_parser_t parser;
    frame_capture_t cap;

    memset(&cap, 0, sizeof(cap));
    total = kj_tm_frame_encode(frame, (uint16_t)sizeof(frame), 0x01u, 0x02u,
                               payload, (uint16_t)sizeof(payload));
    frame[total - 1u] ^= 0xFFu;

    kj_tm_parser_init(&parser);
    kj_tm_parser_feed(&parser, frame, total, capture_handler, &cap);
    TEST_ASSERT_EQUAL_UINT16(0u, cap.count);
}

static void test_parser_drops_unknown_version(void)
{
    uint8_t payload[] = {0x01u};
    uint8_t frame[KJ_TM_FRAME_MAX_SIZE];
    uint16_t total;
    uint16_t crc;
    kj_tm_parser_t parser;
    frame_capture_t cap;

    memset(&cap, 0, sizeof(cap));
    total = kj_tm_frame_encode(frame, (uint16_t)sizeof(frame), 0x01u, 0x02u,
                               payload, (uint16_t)sizeof(payload));
    frame[1] = 0x02u;
    crc = kj_tm_crc16_ccitt(&frame[1], (uint16_t)(total - 3u));
    frame[total - 2u] = (uint8_t)(crc & 0xFFu);
    frame[total - 1u] = (uint8_t)(crc >> 8);

    kj_tm_parser_init(&parser);
    kj_tm_parser_feed(&parser, frame, total, capture_handler, &cap);
    TEST_ASSERT_EQUAL_UINT16(0u, cap.count);
}

static void test_parser_skips_garbage_before_sync(void)
{
    uint8_t payload[] = {0x42u};
    uint8_t frame[KJ_TM_FRAME_MAX_SIZE];
    uint8_t stream[KJ_TM_FRAME_MAX_SIZE + 4u];
    uint16_t total;
    kj_tm_parser_t parser;
    frame_capture_t cap;

    memset(&cap, 0, sizeof(cap));
    total = kj_tm_frame_encode(frame, (uint16_t)sizeof(frame), 0x03u, 0x01u,
                               payload, (uint16_t)sizeof(payload));
    stream[0] = 0x00u;
    stream[1] = 0xFFu;
    stream[2] = 0x12u;
    stream[3] = 0xA5u; /* 后面紧跟非法长度，应被忽略 */
    memcpy(&stream[4], frame, total);

    kj_tm_parser_init(&parser);
    kj_tm_parser_feed(&parser, stream, (uint16_t)(4u + total), capture_handler, &cap);
    TEST_ASSERT_EQUAL_UINT16(1u, cap.count);
    TEST_ASSERT_EQUAL_HEX8(0x03u, cap.opcode);
    TEST_ASSERT_EQUAL_HEX8(0x42u, cap.payload[0]);
}

static void test_value_encode_parse_roundtrip(void)
{
    uint8_t buf[8];
    const uint8_t *p;
    uint16_t remaining;
    kj_tm_value_view_t out;
    kj_tm_value_view_t in;

    in.data_type = (uint8_t)KJ_TM_DATA_TYPE_UINT16;
    in.len = 2u;
    in.data = buf;
    kj_tm_store_le16(buf, 0x1234u);
    {
        uint8_t encoded[16];
        uint16_t len = kj_tm_value_encode(encoded, (uint16_t)sizeof(encoded), &in);
        TEST_ASSERT_EQUAL_UINT16(4u, len);
        TEST_ASSERT_EQUAL_HEX8(KJ_TM_DATA_TYPE_UINT16, encoded[0]);
        TEST_ASSERT_EQUAL_HEX8(2u, encoded[1]);
        TEST_ASSERT_EQUAL_HEX8(0x34u, encoded[2]);
        TEST_ASSERT_EQUAL_HEX8(0x12u, encoded[3]);

        p = encoded;
        remaining = len;
        TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_tm_value_parse(&p, &remaining, &out));
        TEST_ASSERT_EQUAL_UINT32(0u, remaining);
        TEST_ASSERT_EQUAL_HEX8(KJ_TM_DATA_TYPE_UINT16, out.data_type);
        TEST_ASSERT_EQUAL_UINT16(2u, out.len);
        TEST_ASSERT_EQUAL_HEX16(0x1234u, kj_tm_le16(out.data));
    }
}

static void test_value_rejects_invalid_type_and_length(void)
{
    uint8_t encoded[] = {0xFFu, 1u, 0u};
    const uint8_t *p = encoded;
    uint16_t remaining = (uint16_t)sizeof(encoded);
    kj_tm_value_view_t out;
    uint8_t data[4] = {0};
    kj_tm_value_view_t view;

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_DATA, kj_tm_value_parse(&p, &remaining, &out));

    view.data_type = (uint8_t)KJ_TM_DATA_TYPE_UINT32;
    view.len = 2u;
    view.data = data;
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_LENGTH, kj_tm_value_validate(&view));
}

static void test_args_builder_and_parse(void)
{
    uint8_t buf[KJ_TM_CONFIG_ARGS_MAX_BYTES];
    uint8_t payload[1 + KJ_TM_CONFIG_ARGS_MAX_BYTES];
    kj_tm_args_builder_t builder;
    kj_tm_args_view_t parsed;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_tm_args_builder_init(&builder, buf,
                                                            (uint16_t)sizeof(buf)));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_tm_args_builder_put_u16(&builder, 1u, 0xABCDu));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_tm_args_builder_put_bool(&builder, 2u, true));

    payload[0] = builder.count;
    memcpy(&payload[1], buf, builder.len);

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_tm_args_parse(payload,
                                                     (uint16_t)(1u + builder.len), &parsed));
    TEST_ASSERT_EQUAL_UINT8(2u, parsed.count);
    TEST_ASSERT_EQUAL_UINT8(1u, parsed.items[0].id);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_DATA_TYPE_UINT16, parsed.items[0].value.data_type);
    TEST_ASSERT_EQUAL_HEX16(0xABCDu, kj_tm_le16(parsed.items[0].value.data));
    TEST_ASSERT_EQUAL_UINT8(2u, parsed.items[1].id);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_DATA_TYPE_BOOL, parsed.items[1].value.data_type);
    TEST_ASSERT_EQUAL_UINT8(1u, parsed.items[1].value.data[0]);
}

static void test_args_rejects_too_many(void)
{
    uint8_t buf[KJ_TM_CONFIG_ARGS_MAX_BYTES];
    uint8_t payload[1 + KJ_TM_CONFIG_ARGS_MAX_BYTES];
    kj_tm_args_builder_t builder;
    kj_tm_args_view_t parsed;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_tm_args_builder_init(&builder, buf,
                                                            (uint16_t)sizeof(buf)));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_tm_args_builder_put_u8(&builder, 1u, 1u));
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_tm_args_builder_put_u8(&builder, 2u, 2u));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_DATA_SIZE,
                             kj_tm_args_builder_put_u8(&builder, 3u, 3u));

    payload[0] = 3u;
    memset(&payload[1], 0, 3u + 2u);
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_DATA,
                             kj_tm_args_parse(payload, 4u, &parsed));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_crc16_known_vector);
    RUN_TEST(test_crc32_known_vector);
    RUN_TEST(test_frame_encode_layout);
    RUN_TEST(test_frame_encode_rejects_oversize);
    RUN_TEST(test_parser_reassembles_split_frame);
    RUN_TEST(test_parser_drops_bad_crc);
    RUN_TEST(test_parser_drops_unknown_version);
    RUN_TEST(test_parser_skips_garbage_before_sync);
    RUN_TEST(test_value_encode_parse_roundtrip);
    RUN_TEST(test_value_rejects_invalid_type_and_length);
    RUN_TEST(test_args_builder_and_parse);
    RUN_TEST(test_args_rejects_too_many);
    return UNITY_END();
}
