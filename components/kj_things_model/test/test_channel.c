#include "unity.h"

#include "kj_tm.h"

#include <string.h>

typedef struct
{
    uint8_t opcode;
    uint8_t tid;
    uint8_t payload[KJ_TM_FRAME_CONTENT_MAX];
    uint16_t payload_len;
} sent_frame_t;

static kj_tm_t m_tm;
static sent_frame_t m_sent[32];
static uint8_t m_sent_count;

static uint8_t m_up_buf[256];
static uint32_t m_up_len;
static uint8_t m_up_writes;
static uint8_t m_up_finish_calls;
static uint8_t m_up_abort_calls;
static enum kj_tm_abort_reason_e m_up_abort_reason;
static enum kj_tm_status_e m_open_status;

static uint8_t m_down_data[150];
static uint8_t m_down_finish_calls;
static uint8_t m_down_abort_calls;
static enum kj_tm_abort_reason_e m_down_abort_reason;

static kj_ret_t test_send(void *ctx, const uint8_t *data, uint16_t len)
{
    uint16_t len_field;
    uint16_t payload_len;

    (void)ctx;
    TEST_ASSERT_TRUE(len >= KJ_TM_FRAME_MIN_SIZE);
    TEST_ASSERT_EQUAL_HEX8(0xA5u, data[0]);
    TEST_ASSERT_EQUAL_HEX8(0x01u, data[1]);
    len_field = (uint16_t)((uint16_t)data[3] | ((uint16_t)data[4] << 8));
    payload_len = (uint16_t)(len_field - 2u);
    TEST_ASSERT_TRUE(payload_len <= KJ_TM_FRAME_CONTENT_MAX);
    TEST_ASSERT_EQUAL_UINT16((uint16_t)(KJ_TM_FRAME_MIN_SIZE + payload_len), len);
    TEST_ASSERT_TRUE(m_sent_count < (uint8_t)(sizeof(m_sent) / sizeof(m_sent[0])));

    m_sent[m_sent_count].opcode = data[5];
    m_sent[m_sent_count].tid = data[6];
    m_sent[m_sent_count].payload_len = payload_len;
    if (payload_len > 0u)
    {
        memcpy(m_sent[m_sent_count].payload, &data[7], payload_len);
    }
    m_sent_count++;
    /* 同步传输：物理发送完成，通知组件 */
    kj_tm_tx_done(&m_tm, KJ_OK);
    return KJ_OK;
}

static void clear_sent(void)
{
    m_sent_count = 0u;
}

static void feed_request(uint8_t opcode, uint8_t tid, const uint8_t *payload, uint16_t len)
{
    uint8_t frame[KJ_TM_FRAME_MAX_SIZE];
    uint16_t total;

    total = kj_tm_frame_encode(frame, (uint16_t)sizeof(frame), opcode, tid, payload, len);
    TEST_ASSERT_TRUE(total > 0u);
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_tm_feed_bytes(&m_tm, frame, total));
}

static void make_start_payload(uint8_t *buf, uint8_t siid, uint8_t ciid, uint8_t dir,
                               uint8_t checksum_type, uint32_t total, uint32_t checksum)
{
    buf[0] = siid;
    buf[1] = ciid;
    buf[2] = dir;
    buf[3] = checksum_type;
    kj_tm_store_le32(&buf[4], total);
    kj_tm_store_le32(&buf[8], checksum);
}

static void feed_start(uint8_t tid, uint8_t siid, uint8_t ciid, uint8_t dir,
                       uint8_t checksum_type, uint32_t total, uint32_t checksum)
{
    uint8_t payload[12];

    make_start_payload(payload, siid, ciid, dir, checksum_type, total, checksum);
    feed_request(KJ_TM_OP_CHANNEL_START_REQ, tid, payload, 12u);
}

static void feed_data(uint8_t tid, uint8_t siid, uint8_t ciid, uint32_t offset,
                      const uint8_t *data, uint16_t len)
{
    uint8_t payload[KJ_TM_FRAME_CONTENT_MAX];

    TEST_ASSERT_TRUE((uint16_t)(6u + len) <= (uint16_t)sizeof(payload));
    payload[0] = siid;
    payload[1] = ciid;
    kj_tm_store_le32(&payload[2], offset);
    if (len > 0u)
    {
        memcpy(&payload[6], data, len);
    }
    feed_request(KJ_TM_OP_CHANNEL_DATA_REQ, tid, payload, (uint16_t)(6u + len));
}

static void feed_read(uint8_t tid, uint8_t siid, uint8_t ciid, uint32_t offset)
{
    uint8_t payload[6];

    payload[0] = siid;
    payload[1] = ciid;
    kj_tm_store_le32(&payload[2], offset);
    feed_request(KJ_TM_OP_CHANNEL_READ_REQ, tid, payload, 6u);
}

static void feed_end(uint8_t tid, uint8_t siid, uint8_t ciid)
{
    uint8_t payload[2] = {siid, ciid};
    feed_request(KJ_TM_OP_CHANNEL_END_REQ, tid, payload, 2u);
}

static void feed_abort(uint8_t tid, uint8_t siid, uint8_t ciid)
{
    uint8_t payload[2] = {siid, ciid};
    feed_request(KJ_TM_OP_CHANNEL_ABORT_REQ, tid, payload, 2u);
}

static enum kj_tm_status_e up_open(kj_tm_t *tm, const kj_tm_channel_t *self,
                              uint32_t total_size, uint8_t checksum_type)
{
    (void)tm;
    (void)self;
    (void)total_size;
    (void)checksum_type;
    m_up_len = 0u;
    m_up_writes = 0u;
    m_up_finish_calls = 0u;
    m_up_abort_calls = 0u;
    return m_open_status;
}

static enum kj_tm_status_e up_write(kj_tm_t *tm, const kj_tm_channel_t *self,
                               uint32_t offset, const uint8_t *data, uint16_t len)
{
    (void)tm;
    (void)self;
    TEST_ASSERT_EQUAL_UINT32(m_up_len, offset);
    TEST_ASSERT_TRUE((uint32_t)offset + (uint32_t)len <= (uint32_t)sizeof(m_up_buf));
    memcpy(&m_up_buf[offset], data, len);
    m_up_len = (uint32_t)(m_up_len + len);
    m_up_writes++;
    return KJ_TM_STATUS_OK;
}

static enum kj_tm_status_e up_finish(kj_tm_t *tm, const kj_tm_channel_t *self)
{
    (void)tm;
    (void)self;
    m_up_finish_calls++;
    return KJ_TM_STATUS_OK;
}

static void up_abort(kj_tm_t *tm, const kj_tm_channel_t *self, enum kj_tm_abort_reason_e reason)
{
    (void)tm;
    (void)self;
    m_up_abort_calls++;
    m_up_abort_reason = reason;
}

static enum kj_tm_status_e down_open(kj_tm_t *tm, const kj_tm_channel_t *self,
                                uint32_t total_size, uint8_t checksum_type)
{
    (void)tm;
    (void)self;
    (void)total_size;
    (void)checksum_type;
    m_down_finish_calls = 0u;
    m_down_abort_calls = 0u;
    return m_open_status;
}

static enum kj_tm_status_e down_read(kj_tm_t *tm, const kj_tm_channel_t *self,
                                uint32_t offset, uint8_t *out, uint16_t cap,
                                uint16_t *len_out)
{
    uint16_t remaining;

    (void)tm;
    (void)self;
    if (offset >= (uint32_t)sizeof(m_down_data))
    {
        *len_out = 0u;
        return KJ_TM_STATUS_OK;
    }
    remaining = (uint16_t)((uint32_t)sizeof(m_down_data) - offset);
    if (remaining > cap)
    {
        remaining = cap;
    }
    memcpy(out, &m_down_data[offset], remaining);
    *len_out = remaining;
    return KJ_TM_STATUS_OK;
}

static enum kj_tm_status_e down_finish(kj_tm_t *tm, const kj_tm_channel_t *self)
{
    (void)tm;
    (void)self;
    m_down_finish_calls++;
    return KJ_TM_STATUS_OK;
}

static void down_abort(kj_tm_t *tm, const kj_tm_channel_t *self,
                       enum kj_tm_abort_reason_e reason)
{
    (void)tm;
    (void)self;
    m_down_abort_calls++;
    m_down_abort_reason = reason;
}

KJ_TM_CHANNEL_DEFINE(2, 1, KJ_TM_CHANNEL_DIR_UPLOAD, KJ_TM_CHECKSUM_CRC32, 256u, 0u,
                     ch_upload, up_open, up_write, NULL, up_finish, up_abort, NULL);
KJ_TM_CHANNEL_DEFINE(2, 2, KJ_TM_CHANNEL_DIR_DOWNLOAD, KJ_TM_CHECKSUM_NONE, 256u, 0u,
                     ch_download, down_open, NULL, down_read, down_finish, down_abort, NULL);

KJ_TM_CHANNEL_ARRAY(channels_s2)
{
    &ch_upload,
    &ch_download,
};

KJ_TM_SERVICE_DEFINE(2, srv_two, NULL, 0u, NULL, 0u, NULL, 0u,
                     channels_s2, (uint8_t)KJ_ARRAY_SIZE(channels_s2));

static const kj_tm_service_t *const m_services[] = {&srv_two};

static void reset_state(void)
{
    kj_tm_cfg_t cfg;
    uint8_t i;

    memset(&cfg, 0, sizeof(cfg));
    cfg.send = test_send;
    cfg.send_ctx = NULL;
    cfg.services = m_services;
    cfg.service_count = (uint8_t)KJ_ARRAY_SIZE(m_services);

    m_sent_count = 0u;
    memset(m_up_buf, 0, sizeof(m_up_buf));
    m_up_len = 0u;
    m_up_writes = 0u;
    m_up_finish_calls = 0u;
    m_up_abort_calls = 0u;
    m_up_abort_reason = KJ_TM_ABORT_BY_REQUEST;
    m_open_status = KJ_TM_STATUS_OK;
    for (i = 0; i < (uint8_t)sizeof(m_down_data); i++)
    {
        m_down_data[i] = i;
    }
    m_down_finish_calls = 0u;
    m_down_abort_calls = 0u;
    m_down_abort_reason = KJ_TM_ABORT_BY_REQUEST;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_tm_init(&m_tm, &cfg));
}

void setUp(void)
{
    reset_state();
}

void tearDown(void)
{
}

static void test_upload_success_with_crc_and_retry(void)
{
    const uint8_t data[] = "helloworld";
    const uint8_t bad[] = "x";

    clear_sent();
    feed_start(0x31u, 2u, 1u, KJ_TM_CHANNEL_DIR_UPLOAD, KJ_TM_CHECKSUM_CRC32, 10u,
               kj_tm_crc32(data, 10u));
    TEST_ASSERT_EQUAL_UINT8(1u, m_sent_count);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_OP_CHANNEL_START_RSP, m_sent[0].opcode);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_OK, m_sent[0].payload[0]);

    /* 通道活跃时普通请求 BUSY */
    clear_sent();
    {
        uint8_t get_req[2] = {1u, 1u};
        feed_request(KJ_TM_OP_GET_PROP_REQ, 0x90u, get_req, 2u);
        TEST_ASSERT_EQUAL_HEX8(KJ_TM_OP_GET_PROP_RSP, m_sent[0].opcode);
        TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_BUSY, m_sent[0].payload[0]);
    }

    /* 不同 tid 的通道请求 BUSY */
    clear_sent();
    feed_data(0x32u, 2u, 1u, 0u, data, 5u);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_OP_CHANNEL_DATA_RSP, m_sent[0].opcode);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_BUSY, m_sent[0].payload[0]);

    /* 同 tid 新 START BUSY */
    clear_sent();
    feed_start(0x31u, 2u, 1u, KJ_TM_CHANNEL_DIR_UPLOAD, KJ_TM_CHECKSUM_CRC32, 10u, 0u);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_BUSY, m_sent[0].payload[0]);

    clear_sent();
    feed_data(0x31u, 2u, 1u, 0u, data, 5u);
    TEST_ASSERT_EQUAL_UINT8(1u, m_sent_count);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_OK, m_sent[0].payload[0]);
    TEST_ASSERT_EQUAL_HEX32(5u, kj_tm_le32(&m_sent[0].payload[3]));
    TEST_ASSERT_EQUAL_UINT8(1u, m_up_writes);
    TEST_ASSERT_EQUAL_UINT32(5u, m_up_len);

    /* 重复块只重发 ACK，不重复写 */
    clear_sent();
    feed_data(0x31u, 2u, 1u, 0u, data, 5u);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_OK, m_sent[0].payload[0]);
    TEST_ASSERT_EQUAL_HEX32(5u, kj_tm_le32(&m_sent[0].payload[3]));
    TEST_ASSERT_EQUAL_UINT8(1u, m_up_writes);

    /* 超过单块上限 */
    clear_sent();
    {
        uint8_t big[KJ_TM_CONFIG_CHANNEL_MAX_CHUNK + 1u];
        memset(big, 0, sizeof(big));
        feed_data(0x31u, 2u, 1u, 5u, big, (uint16_t)sizeof(big));
        TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_LENGTH_ERROR, m_sent[0].payload[0]);
        TEST_ASSERT_EQUAL_HEX32(5u, kj_tm_le32(&m_sent[0].payload[3]));
    }

    /* 越界 offset */
    clear_sent();
    feed_data(0x31u, 2u, 1u, 6u, bad, 1u);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_INVALID_OFFSET, m_sent[0].payload[0]);
    TEST_ASSERT_EQUAL_HEX32(5u, kj_tm_le32(&m_sent[0].payload[3]));

    clear_sent();
    feed_data(0x31u, 2u, 1u, 5u, &data[5], 5u);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_OK, m_sent[0].payload[0]);
    TEST_ASSERT_EQUAL_HEX32(10u, kj_tm_le32(&m_sent[0].payload[3]));

    clear_sent();
    feed_end(0x31u, 2u, 1u);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_OP_CHANNEL_END_RSP, m_sent[0].opcode);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_OK, m_sent[0].payload[0]);
    TEST_ASSERT_EQUAL_UINT8(1u, m_up_finish_calls);
    TEST_ASSERT_EQUAL_UINT8(0u, m_up_abort_calls);
    TEST_ASSERT_EQUAL_UINT32(10u, m_up_len);
    TEST_ASSERT_EQUAL_MEMORY(data, m_up_buf, 10u);

    /* 通道已释放 */
    clear_sent();
    {
        uint8_t get_req[2] = {2u, 1u};
        feed_request(KJ_TM_OP_GET_PROP_REQ, 0x33u, get_req, 2u);
        TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_INVALID_ID, m_sent[0].payload[0]);
    }
}

static void test_upload_checksum_error(void)
{
    const uint8_t data[] = "abcde";
    uint32_t bad_crc = kj_tm_crc32(data, 5u) ^ 1u;

    feed_start(0x34u, 2u, 1u, KJ_TM_CHANNEL_DIR_UPLOAD, KJ_TM_CHECKSUM_CRC32, 5u, bad_crc);
    feed_data(0x34u, 2u, 1u, 0u, data, 5u);
    clear_sent();
    feed_end(0x34u, 2u, 1u);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_OP_CHANNEL_END_RSP, m_sent[0].opcode);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_CHECKSUM_ERROR, m_sent[0].payload[0]);
    TEST_ASSERT_EQUAL_UINT8(1u, m_up_abort_calls);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)KJ_TM_ABORT_ERROR, (uint8_t)m_up_abort_reason);
    TEST_ASSERT_EQUAL_UINT8(0u, m_up_finish_calls);
}

static void test_upload_length_error_and_abort(void)
{
    const uint8_t data[] = "hello";

    feed_start(0x35u, 2u, 1u, KJ_TM_CHANNEL_DIR_UPLOAD, KJ_TM_CHECKSUM_CRC32, 10u, 0u);
    feed_data(0x35u, 2u, 1u, 0u, data, 5u);
    clear_sent();
    feed_end(0x35u, 2u, 1u);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_LENGTH_ERROR, m_sent[0].payload[0]);
    TEST_ASSERT_EQUAL_UINT8(1u, m_up_abort_calls);

    /* 客户端主动 abort */
    feed_start(0x36u, 2u, 1u, KJ_TM_CHANNEL_DIR_UPLOAD, KJ_TM_CHECKSUM_CRC32, 10u, 0u);
    feed_data(0x36u, 2u, 1u, 0u, data, 5u);
    clear_sent();
    feed_abort(0x36u, 2u, 1u);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_OP_CHANNEL_ABORT_RSP, m_sent[0].opcode);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_OK, m_sent[0].payload[0]);
    TEST_ASSERT_EQUAL_UINT8(1u, m_up_abort_calls);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)KJ_TM_ABORT_BY_REQUEST, (uint8_t)m_up_abort_reason);
}

static void test_download_success_and_retry(void)
{
    uint16_t data_len;

    feed_start(0x41u, 2u, 2u, KJ_TM_CHANNEL_DIR_DOWNLOAD, KJ_TM_CHECKSUM_NONE, 150u, 0u);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_OK, m_sent[m_sent_count - 1u].payload[0]);

    clear_sent();
    feed_read(0x41u, 2u, 2u, 0u);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_OP_CHANNEL_READ_RSP, m_sent[0].opcode);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_OK, m_sent[0].payload[0]);
    TEST_ASSERT_EQUAL_HEX32(0u, kj_tm_le32(&m_sent[0].payload[3]));
    data_len = (uint16_t)(m_sent[0].payload_len - 7u);
    TEST_ASSERT_EQUAL_UINT16(KJ_TM_CONFIG_CHANNEL_MAX_CHUNK, data_len);
    TEST_ASSERT_EQUAL_MEMORY(m_down_data, &m_sent[0].payload[7], data_len);

    /* 重试旧 offset 应重新返回同样数据，且不影响进度 */
    clear_sent();
    feed_read(0x41u, 2u, 2u, 0u);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_OK, m_sent[0].payload[0]);
    TEST_ASSERT_EQUAL_UINT16(data_len, (uint16_t)(m_sent[0].payload_len - 7u));

    clear_sent();
    feed_read(0x41u, 2u, 2u, (uint32_t)data_len);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_OK, m_sent[0].payload[0]);
    TEST_ASSERT_EQUAL_UINT16((uint16_t)(150u - data_len),
                             (uint16_t)(m_sent[0].payload_len - 7u));
    TEST_ASSERT_EQUAL_MEMORY(&m_down_data[data_len], &m_sent[0].payload[7],
                             (size_t)(150u - data_len));

    /* offset 大于当前进度 */
    clear_sent();
    feed_read(0x41u, 2u, 2u, 200u);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_INVALID_OFFSET, m_sent[0].payload[0]);

    clear_sent();
    feed_end(0x41u, 2u, 2u);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_OP_CHANNEL_END_RSP, m_sent[0].opcode);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_OK, m_sent[0].payload[0]);
    TEST_ASSERT_EQUAL_UINT8(1u, m_down_finish_calls);
    TEST_ASSERT_EQUAL_UINT8(0u, m_down_abort_calls);
}

static void test_download_partial_end_and_start_errors(void)
{
    feed_start(0x42u, 2u, 2u, KJ_TM_CHANNEL_DIR_DOWNLOAD, KJ_TM_CHECKSUM_NONE, 150u, 0u);
    feed_read(0x42u, 2u, 2u, 0u);
    clear_sent();
    feed_end(0x42u, 2u, 2u);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_LENGTH_ERROR, m_sent[0].payload[0]);
    TEST_ASSERT_EQUAL_UINT8(1u, m_down_abort_calls);

    /* 方向不匹配 */
    clear_sent();
    feed_start(0x43u, 2u, 1u, KJ_TM_CHANNEL_DIR_DOWNLOAD, KJ_TM_CHECKSUM_NONE, 5u, 0u);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_INVALID_ARGUMENT, m_sent[0].payload[0]);

    /* 校验算法不匹配 */
    clear_sent();
    feed_start(0x44u, 2u, 2u, KJ_TM_CHANNEL_DIR_DOWNLOAD, KJ_TM_CHECKSUM_CRC32, 5u, 0u);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_NOT_SUPPORTED, m_sent[0].payload[0]);

    /* 超过 max_size */
    clear_sent();
    feed_start(0x45u, 2u, 2u, KJ_TM_CHANNEL_DIR_DOWNLOAD, KJ_TM_CHECKSUM_NONE, 300u, 0u);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_LENGTH_ERROR, m_sent[0].payload[0]);

    /* 通道不存在 */
    clear_sent();
    feed_start(0x46u, 2u, 9u, KJ_TM_CHANNEL_DIR_DOWNLOAD, KJ_TM_CHECKSUM_NONE, 5u, 0u);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_INVALID_ID, m_sent[0].payload[0]);

    /* on_open 失败不进入活跃状态 */
    m_open_status = KJ_TM_STATUS_VALUE_ERROR;
    clear_sent();
    feed_start(0x47u, 2u, 2u, KJ_TM_CHANNEL_DIR_DOWNLOAD, KJ_TM_CHECKSUM_NONE, 5u, 0u);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_VALUE_ERROR, m_sent[0].payload[0]);
    clear_sent();
    {
        uint8_t get_req[2] = {2u, 1u};
        feed_request(KJ_TM_OP_GET_PROP_REQ, 0x48u, get_req, 2u);
        TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_INVALID_ID, m_sent[0].payload[0]);
    }
}

static void test_channel_timeout_and_reset(void)
{
    const uint8_t data[] = "hello";

    kj_tm_tick(&m_tm, 1000u);
    feed_start(0x51u, 2u, 1u, KJ_TM_CHANNEL_DIR_UPLOAD, KJ_TM_CHECKSUM_CRC32, 5u,
               kj_tm_crc32(data, 5u));
    feed_data(0x51u, 2u, 1u, 0u, data, 5u);

    kj_tm_tick(&m_tm, 1000u + KJ_TM_CONFIG_CHANNEL_TIMEOUT_MS - 1u);
    TEST_ASSERT_EQUAL_UINT8(0u, m_up_abort_calls);

    kj_tm_tick(&m_tm, 1000u + KJ_TM_CONFIG_CHANNEL_TIMEOUT_MS);
    TEST_ASSERT_EQUAL_UINT8(1u, m_up_abort_calls);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)KJ_TM_ABORT_TIMEOUT, (uint8_t)m_up_abort_reason);

    /* 复位请求清理活跃通道 */
    m_up_abort_calls = 0u;
    feed_start(0x52u, 2u, 1u, KJ_TM_CHANNEL_DIR_UPLOAD, KJ_TM_CHECKSUM_CRC32, 5u, 0u);
    clear_sent();
    feed_request(KJ_TM_OP_RESET_REQ, 0x53u, NULL, 0u);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_OP_RESET_RSP, m_sent[0].opcode);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_OK, m_sent[0].payload[0]);
    TEST_ASSERT_EQUAL_UINT8(1u, m_up_abort_calls);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)KJ_TM_ABORT_LINK_RESET, (uint8_t)m_up_abort_reason);

    /* 复位后通道可用 */
    clear_sent();
    feed_start(0x54u, 2u, 2u, KJ_TM_CHANNEL_DIR_DOWNLOAD, KJ_TM_CHECKSUM_NONE, 5u, 0u);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_OK, m_sent[0].payload[0]);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_upload_success_with_crc_and_retry);
    RUN_TEST(test_upload_checksum_error);
    RUN_TEST(test_upload_length_error_and_abort);
    RUN_TEST(test_download_success_and_retry);
    RUN_TEST(test_download_partial_end_and_start_errors);
    RUN_TEST(test_channel_timeout_and_reset);
    return UNITY_END();
}
