#include "unity.h"

#include "kj_tm.h"

#include <string.h>

#define MAX_SENT 64

typedef struct
{
    uint8_t bytes[KJ_TM_FRAME_MAX_SIZE];
    uint16_t len;
} sent_frame_t;

static kj_tm_t m_tm;
static sent_frame_t m_sent[MAX_SENT];
static uint8_t m_sent_count;
static kj_ret_t m_send_result;

static uint8_t m_act_calls;
static uint8_t m_pending_calls;
static kj_tm_pending_t m_pending_handle;
static bool m_has_pending_handle;

static uint8_t m_down_read_calls;
static uint8_t m_down_finish_calls;
static uint8_t m_down_abort_calls;
static uint8_t m_down_data[200];

static kj_ret_t test_send(void *ctx, const uint8_t *data, uint16_t len)
{
    (void)ctx;
    TEST_ASSERT_TRUE(len >= KJ_TM_FRAME_MIN_SIZE);
    TEST_ASSERT_TRUE(len <= KJ_TM_FRAME_MAX_SIZE);
    TEST_ASSERT_TRUE(m_sent_count < (uint8_t)MAX_SENT);
    memcpy(m_sent[m_sent_count].bytes, data, len);
    m_sent[m_sent_count].len = len;
    m_sent_count++;
    return m_send_result;
}

static uint8_t sent_opcode(uint8_t index)
{
    return m_sent[index].bytes[KJ_TM_FRAME_OFF_OPCODE];
}

static uint8_t sent_tid(uint8_t index)
{
    return m_sent[index].bytes[KJ_TM_FRAME_OFF_TID];
}

static uint16_t sent_payload_len(uint8_t index)
{
    uint16_t len_field = kj_tm_le16(&m_sent[index].bytes[KJ_TM_FRAME_OFF_LEN_LO]);
    return (uint16_t)(len_field - 2u);
}

static const uint8_t *sent_payload(uint8_t index)
{
    return &m_sent[index].bytes[KJ_TM_FRAME_OFF_PAYLOAD];
}

static enum kj_tm_call_result_e on_act_one(kj_tm_t *tm, const kj_tm_action_t *self,
                                      const kj_tm_args_view_t *args,
                                      kj_tm_args_builder_t *args_out,
                                      enum kj_tm_status_e *status_out,
                                      kj_tm_pending_t *pending_out)
{
    (void)tm;
    (void)self;
    (void)args;
    (void)args_out;
    (void)pending_out;
    m_act_calls++;
    *status_out = KJ_TM_STATUS_OK;
    return KJ_TM_CALL_DONE;
}

static enum kj_tm_call_result_e on_act_pending(kj_tm_t *tm, const kj_tm_action_t *self,
                                          const kj_tm_args_view_t *args,
                                          kj_tm_args_builder_t *args_out,
                                          enum kj_tm_status_e *status_out,
                                          kj_tm_pending_t *pending_out)
{
    (void)tm;
    (void)self;
    (void)args;
    (void)args_out;
    (void)status_out;
    m_pending_calls++;
    m_pending_handle = *pending_out;
    m_has_pending_handle = true;
    return KJ_TM_CALL_PENDING;
}

static enum kj_tm_status_e down_open(kj_tm_t *tm, const kj_tm_channel_t *self,
                                 uint32_t total_size, uint8_t checksum_type)
{
    (void)tm;
    (void)self;
    (void)total_size;
    (void)checksum_type;
    return KJ_TM_STATUS_OK;
}

static enum kj_tm_status_e down_read(kj_tm_t *tm, const kj_tm_channel_t *self,
                                 uint32_t offset, uint8_t *out, uint16_t cap,
                                 uint16_t *len_out)
{
    uint16_t len;

    (void)tm;
    (void)self;
    m_down_read_calls++;
    if (offset >= (uint32_t)sizeof(m_down_data))
    {
        *len_out = 0u;
        return KJ_TM_STATUS_OK;
    }
    len = (uint16_t)(sizeof(m_down_data) - offset);
    if (len > cap)
    {
        len = cap;
    }
    memcpy(out, &m_down_data[offset], len);
    *len_out = len;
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
    (void)reason;
    m_down_abort_calls++;
}

KJ_TM_PROP_DEFINE_UINT8(1, 1, prop_u8, 0x42u, NULL, NULL, NULL,
                        KJ_TM_PERM_READ | KJ_TM_PERM_WRITE | KJ_TM_PERM_POST,
                        KJ_TM_POST_NEVER, NULL);

KJ_TM_PROP_ARRAY(props_s1)
{
    &prop_u8,
};

KJ_TM_ACTION_DEFINE(1, 1, act_one, on_act_one, NULL);
KJ_TM_ACTION_DEFINE(1, 2, act_pending, on_act_pending, NULL);

KJ_TM_ACTION_ARRAY(actions_s1)
{
    &act_one,
    &act_pending,
};

KJ_TM_EVENT_DEFINE(1, 1, evt_one, NULL, NULL);

KJ_TM_EVENT_ARRAY(events_s1)
{
    &evt_one,
};

KJ_TM_CHANNEL_DEFINE(1, 1, KJ_TM_CHANNEL_DIR_DOWNLOAD, KJ_TM_CHECKSUM_NONE, 256u, 0u,
                     ch_download, down_open, NULL, down_read, down_finish, down_abort, NULL);

KJ_TM_CHANNEL_ARRAY(channels_s1)
{
    &ch_download,
};

KJ_TM_SERVICE_DEFINE(1, srv_one, props_s1, (uint8_t)KJ_ARRAY_SIZE(props_s1),
                     actions_s1, (uint8_t)KJ_ARRAY_SIZE(actions_s1),
                     events_s1, (uint8_t)KJ_ARRAY_SIZE(events_s1),
                     channels_s1, (uint8_t)KJ_ARRAY_SIZE(channels_s1));

static const kj_tm_service_t *const g_services[] = {&srv_one};

static void reset_state(void)
{
    kj_tm_cfg_t cfg;
    uint8_t i;

    memset(&cfg, 0, sizeof(cfg));
    cfg.send = test_send;
    cfg.send_ctx = NULL;
    cfg.services = g_services;
    cfg.service_count = (uint8_t)KJ_ARRAY_SIZE(g_services);

    m_sent_count = 0u;
    m_send_result = KJ_OK;
    m_act_calls = 0u;
    m_pending_calls = 0u;
    m_has_pending_handle = false;
    memset(&m_pending_handle, 0, sizeof(m_pending_handle));
    m_down_read_calls = 0u;
    m_down_finish_calls = 0u;
    m_down_abort_calls = 0u;
    for (i = 0; i < (uint8_t)sizeof(m_down_data); i++)
    {
        m_down_data[i] = i;
    }

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_tm_init(&m_tm, &cfg));
    TEST_ASSERT_EQUAL_UINT32(KJ_TM_STATUS_OK,
        kj_tm_prop_write_uint8(&m_tm, &prop_u8, 0x42u, KJ_TM_NO_POST));
    m_sent_count = 0u;
}

void setUp(void)
{
    reset_state();
}

void tearDown(void)
{
}

static uint16_t encode_req(uint8_t opcode, uint8_t tid, const uint8_t *payload,
                           uint16_t payload_len, uint8_t *out)
{
    uint16_t total = kj_tm_frame_encode(out, KJ_TM_FRAME_MAX_SIZE, opcode, tid,
                                        payload, payload_len);
    TEST_ASSERT_TRUE(total >= KJ_TM_FRAME_MIN_SIZE);
    return total;
}

static uint16_t build_action_frame(uint8_t tid, uint8_t aiid, bool with_arg, uint8_t *out)
{
    uint8_t payload[16];
    uint16_t len;

    payload[0] = 1u;
    payload[1] = aiid;
    if (with_arg)
    {
        payload[2] = 1u;
        payload[3] = 1u;
        payload[4] = (uint8_t)KJ_TM_DATA_TYPE_UINT8;
        payload[5] = 1u;
        payload[6] = 0x99u;
        len = 7u;
    }
    else
    {
        payload[2] = 0u;
        len = 3u;
    }
    return encode_req((uint8_t)KJ_TM_OP_INVOKE_ACTION_REQ, tid, payload, len, out);
}

static uint16_t build_get_prop_frame(uint8_t tid, uint8_t *out)
{
    uint8_t payload[2] = {1u, 1u};
    return encode_req((uint8_t)KJ_TM_OP_GET_PROP_REQ, tid, payload, 2u, out);
}

static uint16_t build_read_frame(uint8_t tid, uint32_t offset, uint8_t *out)
{
    uint8_t payload[6];
    payload[0] = 1u;
    payload[1] = 1u;
    kj_tm_store_le32(&payload[2], offset);
    return encode_req((uint8_t)KJ_TM_OP_CHANNEL_READ_REQ, tid, payload, 6u, out);
}

static uint16_t build_start_download_frame(uint8_t tid, uint32_t total, uint8_t *out)
{
    uint8_t payload[12];
    payload[0] = 1u;
    payload[1] = 1u;
    payload[2] = (uint8_t)KJ_TM_CHANNEL_DIR_DOWNLOAD;
    payload[3] = (uint8_t)KJ_TM_CHECKSUM_NONE;
    kj_tm_store_le32(&payload[4], total);
    kj_tm_store_le32(&payload[8], 0u);
    return encode_req((uint8_t)KJ_TM_OP_CHANNEL_START_REQ, tid, payload, 12u, out);
}

static uint16_t build_end_frame(uint8_t tid, uint8_t *out)
{
    uint8_t payload[2] = {1u, 1u};
    return encode_req((uint8_t)KJ_TM_OP_CHANNEL_END_REQ, tid, payload, 2u, out);
}

static void feed_and_complete(const uint8_t *frame, uint16_t len)
{
    uint16_t consumed = 0u;
    uint16_t flen = len;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_tm_feed_stream(&m_tm, frame, flen, &consumed));
    TEST_ASSERT_EQUAL_UINT16(flen, consumed);
    TEST_ASSERT_TRUE(kj_tm_tx_busy(&m_tm));
    kj_tm_tx_done(&m_tm, KJ_OK);
    TEST_ASSERT_FALSE(kj_tm_tx_busy(&m_tm));
}

static void test_rx_reset_and_link_reset_discard_half_frame(void)
{
    uint8_t frame[KJ_TM_FRAME_MAX_SIZE];
    uint16_t flen;
    uint16_t consumed = 0u;
    uint16_t c2 = 123u;

    flen = build_action_frame(0x11u, 1u, false, frame);
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_tm_feed_stream(&m_tm, frame, (uint16_t)(flen / 2u), &consumed));
    TEST_ASSERT_EQUAL_UINT16((uint16_t)(flen / 2u), consumed);
    TEST_ASSERT_FALSE(kj_tm_tx_busy(&m_tm));
    TEST_ASSERT_EQUAL_UINT8(0u, m_sent_count);

    kj_tm_link_reset(&m_tm);
    feed_and_complete(frame, flen);
    TEST_ASSERT_EQUAL_UINT8(1u, m_sent_count);
    TEST_ASSERT_EQUAL_UINT8(1u, m_act_calls);

    m_sent_count = 0u;
    m_act_calls = 0u;
    flen = build_action_frame(0x12u, 1u, false, frame);
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_tm_feed_stream(&m_tm, frame, (uint16_t)(flen / 2u), &consumed));
    kj_tm_rx_reset(&m_tm);
    feed_and_complete(frame, flen);
    TEST_ASSERT_EQUAL_UINT8(1u, m_sent_count);
    TEST_ASSERT_EQUAL_UINT8(1u, m_act_calls);

    kj_tm_rx_reset(NULL);
    kj_tm_link_reset(NULL);
    kj_tm_tx_done(NULL, KJ_OK);
    TEST_ASSERT_FALSE(kj_tm_tx_busy(NULL));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL, kj_tm_feed_stream(NULL, frame, flen, &c2));
    TEST_ASSERT_EQUAL_UINT16(0u, c2);
}

static void test_rx_reset_keeps_pending_and_channel(void)
{
    uint8_t frame[KJ_TM_FRAME_MAX_SIZE];
    uint8_t start_frame[KJ_TM_FRAME_MAX_SIZE];
    uint8_t read_frame[KJ_TM_FRAME_MAX_SIZE];
    uint8_t end_frame[KJ_TM_FRAME_MAX_SIZE];
    uint16_t flen;
    uint16_t start_len;
    uint16_t read_len;
    uint16_t end_len;
    uint16_t consumed = 0u;
    kj_tm_arg_view_t out_arg;
    uint8_t out_val = 0x77u;

    /* 挂起动作进行中 rx_reset 不影响挂起上下文 */
    flen = build_action_frame(0x21u, 2u, false, frame);
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_tm_feed_stream(&m_tm, frame, flen, &consumed));
    TEST_ASSERT_EQUAL_UINT16(flen, consumed);
    TEST_ASSERT_FALSE(kj_tm_tx_busy(&m_tm));
    TEST_ASSERT_EQUAL_UINT8(0u, m_sent_count);
    TEST_ASSERT_TRUE(m_has_pending_handle);

    kj_tm_rx_reset(&m_tm);
    flen = build_get_prop_frame(0x22u, frame);
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_tm_feed_stream(&m_tm, frame, flen, &consumed));
    TEST_ASSERT_EQUAL_UINT16(flen, consumed);
    TEST_ASSERT_TRUE(kj_tm_tx_busy(&m_tm));
    TEST_ASSERT_EQUAL_UINT8(1u, m_sent_count);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_OP_GET_PROP_RSP, sent_opcode(0u));
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_BUSY, sent_payload(0u)[0]);
    kj_tm_tx_done(&m_tm, KJ_OK);

    out_arg.id = 3u;
    out_arg.value.data_type = (uint8_t)KJ_TM_DATA_TYPE_UINT8;
    out_arg.value.len = 1u;
    out_arg.value.data = &out_val;
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_tm_resp_action(m_pending_handle, KJ_TM_STATUS_OK, &out_arg, 1u));
    TEST_ASSERT_TRUE(kj_tm_tx_busy(&m_tm));
    kj_tm_tx_done(&m_tm, KJ_OK);
    TEST_ASSERT_EQUAL_UINT8(1u, m_pending_calls);
    TEST_ASSERT_EQUAL_UINT8(0u, m_act_calls);

    /* 通道活跃时 rx_reset 不触发 on_abort，通道可继续读 */
    reset_state();
    start_len = build_start_download_frame(0x31u, 96u, start_frame);
    feed_and_complete(start_frame, start_len);
    TEST_ASSERT_EQUAL_UINT8(1u, m_sent_count);
    kj_tm_rx_reset(&m_tm);
    TEST_ASSERT_EQUAL_UINT8(0u, m_down_abort_calls);

    read_len = build_read_frame(0x31u, 0u, read_frame);
    feed_and_complete(read_frame, read_len);
    TEST_ASSERT_EQUAL_UINT8(1u, m_down_read_calls);
    TEST_ASSERT_EQUAL_UINT8(2u, m_sent_count);

    end_len = build_end_frame(0x31u, end_frame);
    feed_and_complete(end_frame, end_len);
    TEST_ASSERT_EQUAL_UINT8(1u, m_down_finish_calls);
    TEST_ASSERT_EQUAL_UINT8(0u, m_down_abort_calls);
    TEST_ASSERT_EQUAL_UINT8(3u, m_sent_count);
}

static void test_tx_busy_blocks_and_feed_stream_two_frames(void)
{
    uint8_t frame1[KJ_TM_FRAME_MAX_SIZE];
    uint8_t frame2[KJ_TM_FRAME_MAX_SIZE];
    uint8_t both[KJ_TM_FRAME_MAX_SIZE * 2u];
    uint16_t len1;
    uint16_t len2;
    uint16_t consumed = 0u;

    len1 = build_action_frame(0x41u, 1u, false, frame1);
    len2 = build_get_prop_frame(0x42u, frame2);
    memcpy(both, frame1, len1);
    memcpy(&both[len1], frame2, len2);

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_tm_feed_stream(&m_tm, both, (uint16_t)(len1 + len2), &consumed));
    TEST_ASSERT_EQUAL_UINT16(len1, consumed);
    TEST_ASSERT_TRUE(kj_tm_tx_busy(&m_tm));
    TEST_ASSERT_EQUAL_UINT8(1u, m_sent_count);
    TEST_ASSERT_EQUAL_UINT8(1u, m_act_calls);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_OP_INVOKE_ACTION_RSP, sent_opcode(0u));
    TEST_ASSERT_EQUAL_HEX8(0x41u, sent_tid(0u));

    consumed = 0xFFFFu;
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_BUSY,
        kj_tm_feed_stream(&m_tm, &both[len1], len2, &consumed));
    TEST_ASSERT_EQUAL_UINT16(0u, consumed);
    TEST_ASSERT_EQUAL_UINT8(1u, m_sent_count);

    kj_tm_tx_done(&m_tm, KJ_OK);
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_tm_feed_stream(&m_tm, &both[len1], len2, &consumed));
    TEST_ASSERT_EQUAL_UINT16(len2, consumed);
    TEST_ASSERT_TRUE(kj_tm_tx_busy(&m_tm));
    TEST_ASSERT_EQUAL_UINT8(2u, m_sent_count);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_OP_GET_PROP_RSP, sent_opcode(1u));
    kj_tm_tx_done(&m_tm, KJ_OK);

    /* feed_bytes 异步单帧兼容：整帧消费完返回 OK */
    m_sent_count = 0u;
    len1 = build_action_frame(0x43u, 1u, false, frame1);
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_tm_feed_bytes(&m_tm, frame1, len1));
    TEST_ASSERT_TRUE(kj_tm_tx_busy(&m_tm));
    TEST_ASSERT_EQUAL_UINT8(1u, m_sent_count);
    kj_tm_tx_done(&m_tm, KJ_OK);

    /* feed_bytes 一次粘两帧：中途遇到 tx_busy，返回 BUSY */
    m_sent_count = 0u;
    len1 = build_action_frame(0x44u, 1u, false, frame1);
    len2 = build_get_prop_frame(0x45u, frame2);
    memcpy(both, frame1, len1);
    memcpy(&both[len1], frame2, len2);
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_BUSY,
        kj_tm_feed_bytes(&m_tm, both, (uint16_t)(len1 + len2)));
    TEST_ASSERT_TRUE(kj_tm_tx_busy(&m_tm));
    TEST_ASSERT_EQUAL_UINT8(1u, m_sent_count);
    kj_tm_tx_done(&m_tm, KJ_OK);
}

static void test_resp_action_busy_and_send_error(void)
{
    uint8_t frame[KJ_TM_FRAME_MAX_SIZE];
    uint16_t flen;
    uint16_t consumed = 0u;
    kj_tm_arg_view_t out_arg;
    uint8_t out_val = 0x77u;

    flen = build_action_frame(0x51u, 2u, false, frame);
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_tm_feed_stream(&m_tm, frame, flen, &consumed));
    TEST_ASSERT_TRUE(m_has_pending_handle);

    /* 用属性通知占用 TX */
    TEST_ASSERT_EQUAL_UINT32(KJ_TM_STATUS_OK, kj_tm_prop_notify(&m_tm, &prop_u8));
    TEST_ASSERT_TRUE(kj_tm_tx_busy(&m_tm));
    m_sent_count = 0u;

    out_arg.id = 3u;
    out_arg.value.data_type = (uint8_t)KJ_TM_DATA_TYPE_UINT8;
    out_arg.value.len = 1u;
    out_arg.value.data = &out_val;

    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_BUSY,
        kj_tm_resp_action(m_pending_handle, KJ_TM_STATUS_OK, &out_arg, 1u));
    TEST_ASSERT_EQUAL_UINT8(0u, m_sent_count);
    TEST_ASSERT_TRUE(kj_tm_tx_busy(&m_tm));
    kj_tm_tx_done(&m_tm, KJ_OK);

    /* send 失败：返回错误且挂起上下文保持有效 */
    m_send_result = KJ_ERR_INTERNAL;
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INTERNAL,
        kj_tm_resp_action(m_pending_handle, KJ_TM_STATUS_OK, &out_arg, 1u));
    TEST_ASSERT_FALSE(kj_tm_tx_busy(&m_tm));
    TEST_ASSERT_EQUAL_UINT8(1u, m_sent_count);

    m_send_result = KJ_OK;
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_tm_resp_action(m_pending_handle, KJ_TM_STATUS_OK, &out_arg, 1u));
    TEST_ASSERT_TRUE(kj_tm_tx_busy(&m_tm));
    TEST_ASSERT_EQUAL_UINT8(2u, m_sent_count);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_OP_INVOKE_ACTION_RSP, sent_opcode(1u));
    TEST_ASSERT_EQUAL_HEX8(0x51u, sent_tid(1u));
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_OK, sent_payload(1u)[0]);
    kj_tm_tx_done(&m_tm, KJ_OK);

    /* 成功后旧句柄失效 */
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_STATE,
        kj_tm_resp_action(m_pending_handle, KJ_TM_STATUS_OK, &out_arg, 1u));
}

static void test_tick_timeout_defer_and_notify_busy(void)
{
    uint8_t frame[KJ_TM_FRAME_MAX_SIZE];
    uint16_t flen;
    uint16_t consumed = 0u;

    kj_tm_tick(&m_tm, 1000u);
    flen = build_action_frame(0x61u, 2u, false, frame);
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_tm_feed_stream(&m_tm, frame, flen, &consumed));
    TEST_ASSERT_TRUE(m_has_pending_handle);
    TEST_ASSERT_EQUAL_UINT8(0u, m_sent_count);

    /* 通知占用 TX，使超时到期时不能发送 */
    TEST_ASSERT_EQUAL_UINT32(KJ_TM_STATUS_OK, kj_tm_prop_notify(&m_tm, &prop_u8));
    TEST_ASSERT_EQUAL_UINT8(1u, m_sent_count);
    TEST_ASSERT_TRUE(kj_tm_tx_busy(&m_tm));

    kj_tm_tick(&m_tm, 1000u + KJ_TM_CONFIG_PENDING_TIMEOUT_MS);
    TEST_ASSERT_EQUAL_UINT8(1u, m_sent_count);
    kj_tm_tx_done(&m_tm, KJ_OK);

    kj_tm_tick(&m_tm, 1000u + KJ_TM_CONFIG_PENDING_TIMEOUT_MS);
    TEST_ASSERT_EQUAL_UINT8(2u, m_sent_count);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_OP_INVOKE_ACTION_RSP, sent_opcode(1u));
    TEST_ASSERT_EQUAL_HEX8(0x61u, sent_tid(1u));
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_TIMEOUT, sent_payload(1u)[0]);
    TEST_ASSERT_TRUE(kj_tm_tx_busy(&m_tm));
    kj_tm_tx_done(&m_tm, KJ_OK);
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_STATE,
        kj_tm_resp_action(m_pending_handle, KJ_TM_STATUS_OK, NULL, 0u));

    /* 通知接口在 TX 忙时返回 BUSY */
    m_sent_count = 0u;
    TEST_ASSERT_EQUAL_UINT32(KJ_TM_STATUS_OK, kj_tm_prop_notify(&m_tm, &prop_u8));
    TEST_ASSERT_EQUAL_UINT8(1u, m_sent_count);
    TEST_ASSERT_EQUAL_UINT32(KJ_TM_STATUS_BUSY, kj_tm_prop_notify(&m_tm, &prop_u8));
    TEST_ASSERT_EQUAL_UINT32(KJ_TM_STATUS_BUSY,
        kj_tm_event_notify(&m_tm, &evt_one, NULL, 0u, 0x11223344u, 1u));
    TEST_ASSERT_EQUAL_UINT8(1u, m_sent_count);
    kj_tm_tx_done(&m_tm, KJ_OK);

    TEST_ASSERT_EQUAL_UINT32(KJ_TM_STATUS_OK, kj_tm_prop_notify(&m_tm, &prop_u8));
    TEST_ASSERT_EQUAL_UINT8(2u, m_sent_count);
    kj_tm_tx_done(&m_tm, KJ_OK);
    TEST_ASSERT_EQUAL_UINT32(KJ_TM_STATUS_OK,
        kj_tm_event_notify(&m_tm, &evt_one, NULL, 0u, 0x11223344u, 1u));
    TEST_ASSERT_EQUAL_UINT8(3u, m_sent_count);
    kj_tm_tx_done(&m_tm, KJ_OK);
}

static void test_link_reset_clears_tx_busy_and_old_tx_done_safe(void)
{
    uint8_t frame[KJ_TM_FRAME_MAX_SIZE];
    uint16_t flen;
    uint16_t consumed = 0u;

    flen = build_action_frame(0x71u, 1u, false, frame);
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_tm_feed_stream(&m_tm, frame, flen, &consumed));
    TEST_ASSERT_TRUE(kj_tm_tx_busy(&m_tm));
    kj_tm_link_reset(&m_tm);
    TEST_ASSERT_FALSE(kj_tm_tx_busy(&m_tm));
    kj_tm_tx_done(&m_tm, KJ_ERR_TIMEOUT);
    TEST_ASSERT_FALSE(kj_tm_tx_busy(&m_tm));

    /* link_reset 后新请求正常，旧请求缓存已清 */
    flen = build_action_frame(0x72u, 1u, false, frame);
    feed_and_complete(frame, flen);
    TEST_ASSERT_EQUAL_UINT8(2u, m_act_calls);

    /* link_reset 失效挂起上下文 */
    reset_state();
    flen = build_action_frame(0x73u, 2u, false, frame);
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_tm_feed_stream(&m_tm, frame, flen, &consumed));
    TEST_ASSERT_TRUE(m_has_pending_handle);
    kj_tm_link_reset(&m_tm);
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_STATE,
        kj_tm_resp_action(m_pending_handle, KJ_TM_STATUS_OK, NULL, 0u));
}

static void test_channel_large_read_feed_stream_gating(void)
{
    uint8_t start_frame[KJ_TM_FRAME_MAX_SIZE];
    uint8_t read_frame[KJ_TM_FRAME_MAX_SIZE];
    uint8_t get_frame[KJ_TM_FRAME_MAX_SIZE];
    uint8_t both[KJ_TM_FRAME_MAX_SIZE * 2u];
    uint16_t start_len;
    uint16_t read_len;
    uint16_t get_len;
    uint16_t consumed = 0u;

    start_len = build_start_download_frame(0x81u, 200u, start_frame);
    feed_and_complete(start_frame, start_len);
    m_sent_count = 0u;

    read_len = build_read_frame(0x81u, 0u, read_frame);
    get_len = build_get_prop_frame(0x82u, get_frame);
    memcpy(both, read_frame, read_len);
    memcpy(&both[read_len], get_frame, get_len);

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_tm_feed_stream(&m_tm, both, (uint16_t)(read_len + get_len), &consumed));
    TEST_ASSERT_EQUAL_UINT16(read_len, consumed);
    TEST_ASSERT_TRUE(kj_tm_tx_busy(&m_tm));
    TEST_ASSERT_EQUAL_UINT8(1u, m_sent_count);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_OP_CHANNEL_READ_RSP, sent_opcode(0u));
    TEST_ASSERT_EQUAL_UINT16(103u, sent_payload_len(0u));
    TEST_ASSERT_EQUAL_UINT8(1u, m_down_read_calls);
    kj_tm_tx_done(&m_tm, KJ_OK);

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_tm_feed_stream(&m_tm, &both[read_len], get_len, &consumed));
    TEST_ASSERT_EQUAL_UINT16(get_len, consumed);
    TEST_ASSERT_TRUE(kj_tm_tx_busy(&m_tm));
    TEST_ASSERT_EQUAL_UINT8(2u, m_sent_count);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_OP_GET_PROP_RSP, sent_opcode(1u));
    kj_tm_tx_done(&m_tm, KJ_OK);
}

static void test_replay_action_and_new_request_clears(void)
{
    uint8_t frame[KJ_TM_FRAME_MAX_SIZE];
    uint8_t frame2[KJ_TM_FRAME_MAX_SIZE];
    uint8_t saved[KJ_TM_FRAME_MAX_SIZE];
    uint16_t saved_len;
    uint16_t flen;
    uint16_t flen2;
    uint16_t consumed = 0u;

    flen = build_action_frame(0x07u, 1u, false, frame);
    feed_and_complete(frame, flen);
    TEST_ASSERT_EQUAL_UINT8(1u, m_sent_count);
    TEST_ASSERT_EQUAL_UINT8(1u, m_act_calls);
    saved_len = m_sent[0].len;
    memcpy(saved, m_sent[0].bytes, saved_len);

    /* 同 tid 相同 payload：重放缓存整帧，不调用钩子 */
    m_sent_count = 0u;
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_tm_feed_stream(&m_tm, frame, flen, &consumed));
    TEST_ASSERT_EQUAL_UINT16(flen, consumed);
    TEST_ASSERT_TRUE(kj_tm_tx_busy(&m_tm));
    TEST_ASSERT_EQUAL_UINT8(1u, m_sent_count);
    TEST_ASSERT_EQUAL_UINT8(1u, m_act_calls);
    TEST_ASSERT_EQUAL_UINT16(saved_len, m_sent[0].len);
    TEST_ASSERT_EQUAL_MEMORY(saved, m_sent[0].bytes, saved_len);
    kj_tm_tx_done(&m_tm, KJ_OK);

    /* 同 tid 不同 payload：正常执行 */
    m_sent_count = 0u;
    flen2 = build_action_frame(0x07u, 1u, true, frame2);
    feed_and_complete(frame2, flen2);
    TEST_ASSERT_EQUAL_UINT8(2u, m_act_calls);
    TEST_ASSERT_EQUAL_UINT8(1u, m_sent_count);

    /* 同 payload 不同 tid：正常执行 */
    m_sent_count = 0u;
    flen2 = build_action_frame(0x08u, 1u, false, frame2);
    feed_and_complete(frame2, flen2);
    TEST_ASSERT_EQUAL_UINT8(3u, m_act_calls);

    /* 新请求清空旧缓存：发不同请求后再重发原请求会重新执行 */
    m_sent_count = 0u;
    flen = build_action_frame(0x14u, 1u, false, frame);
    feed_and_complete(frame, flen);
    TEST_ASSERT_EQUAL_UINT8(4u, m_act_calls);
    m_sent_count = 0u;
    flen2 = build_get_prop_frame(0x15u, frame2);
    feed_and_complete(frame2, flen2);
    m_sent_count = 0u;
    feed_and_complete(frame, flen);
    TEST_ASSERT_EQUAL_UINT8(5u, m_act_calls);
}

static void test_replay_ttl_linkreset_and_reset_req(void)
{
    uint8_t frame[KJ_TM_FRAME_MAX_SIZE];
    uint8_t frame2[KJ_TM_FRAME_MAX_SIZE];
    uint8_t reset_payload[1];
    uint16_t flen;
    uint16_t reset_len;

    kj_tm_tick(&m_tm, 1000u);
    flen = build_action_frame(0x07u, 1u, false, frame);
    feed_and_complete(frame, flen);
    TEST_ASSERT_EQUAL_UINT8(1u, m_act_calls);

    /* 恰好等于 TTL 仍可重放 */
    kj_tm_tick(&m_tm, 1000u + KJ_TM_CONFIG_DUP_REPLAY_TIMEOUT_MS);
    m_sent_count = 0u;
    feed_and_complete(frame, flen);
    TEST_ASSERT_EQUAL_UINT8(1u, m_act_calls);
    TEST_ASSERT_EQUAL_UINT8(1u, m_sent_count);

    /* 超过 TTL 后重新执行 */
    kj_tm_tick(&m_tm, 1000u + KJ_TM_CONFIG_DUP_REPLAY_TIMEOUT_MS + 1u);
    m_sent_count = 0u;
    feed_and_complete(frame, flen);
    TEST_ASSERT_EQUAL_UINT8(2u, m_act_calls);

    /* link_reset 清缓存 */
    flen = build_action_frame(0x08u, 1u, false, frame);
    feed_and_complete(frame, flen);
    TEST_ASSERT_EQUAL_UINT8(3u, m_act_calls);
    kj_tm_link_reset(&m_tm);
    m_sent_count = 0u;
    feed_and_complete(frame, flen);
    TEST_ASSERT_EQUAL_UINT8(4u, m_act_calls);

    /* RESET_REQ 后原请求重新执行 */
    flen = build_action_frame(0x09u, 1u, false, frame);
    feed_and_complete(frame, flen);
    TEST_ASSERT_EQUAL_UINT8(5u, m_act_calls);
    reset_payload[0] = 0u;
    reset_len = encode_req((uint8_t)KJ_TM_OP_RESET_REQ, 0x0Au, reset_payload, 0u, frame2);
    m_sent_count = 0u;
    feed_and_complete(frame2, reset_len);
    TEST_ASSERT_EQUAL_UINT8(1u, m_sent_count);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_OP_RESET_RSP, sent_opcode(0u));
    m_sent_count = 0u;
    feed_and_complete(frame, flen);
    TEST_ASSERT_EQUAL_UINT8(6u, m_act_calls);
}

static void test_replay_pending_busy_then_final_replay(void)
{
    uint8_t frame[KJ_TM_FRAME_MAX_SIZE];
    uint8_t saved[KJ_TM_FRAME_MAX_SIZE];
    uint16_t saved_len;
    uint16_t flen;
    uint16_t consumed = 0u;
    kj_tm_arg_view_t out_arg;
    uint8_t out_val = 0x77u;

    kj_tm_tick(&m_tm, 500u);
    flen = build_action_frame(0x09u, 2u, false, frame);
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_tm_feed_stream(&m_tm, frame, flen, &consumed));
    TEST_ASSERT_EQUAL_UINT16(flen, consumed);
    TEST_ASSERT_FALSE(kj_tm_tx_busy(&m_tm));
    TEST_ASSERT_EQUAL_UINT8(0u, m_sent_count);
    TEST_ASSERT_EQUAL_UINT8(1u, m_pending_calls);
    TEST_ASSERT_TRUE(m_has_pending_handle);

    /* 挂起期间重发同请求：得到 BUSY 并被缓存 */
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_tm_feed_stream(&m_tm, frame, flen, &consumed));
    TEST_ASSERT_EQUAL_UINT16(flen, consumed);
    TEST_ASSERT_TRUE(kj_tm_tx_busy(&m_tm));
    TEST_ASSERT_EQUAL_UINT8(1u, m_sent_count);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_OP_INVOKE_ACTION_RSP, sent_opcode(0u));
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_BUSY, sent_payload(0u)[0]);
    TEST_ASSERT_EQUAL_UINT8(1u, m_pending_calls);
    kj_tm_tx_done(&m_tm, KJ_OK);

    /* 最终应答覆盖缓存 */
    out_arg.id = 3u;
    out_arg.value.data_type = (uint8_t)KJ_TM_DATA_TYPE_UINT8;
    out_arg.value.len = 1u;
    out_arg.value.data = &out_val;
    m_sent_count = 0u;
    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_tm_resp_action(m_pending_handle, KJ_TM_STATUS_OK, &out_arg, 1u));
    TEST_ASSERT_TRUE(kj_tm_tx_busy(&m_tm));
    TEST_ASSERT_EQUAL_UINT8(1u, m_sent_count);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_OK, sent_payload(0u)[0]);
    saved_len = m_sent[0].len;
    memcpy(saved, m_sent[0].bytes, saved_len);
    kj_tm_tx_done(&m_tm, KJ_OK);

    /* 再次重发：重放最终应答，钩子计数不变 */
    m_sent_count = 0u;
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_tm_feed_stream(&m_tm, frame, flen, &consumed));
    TEST_ASSERT_EQUAL_UINT16(flen, consumed);
    TEST_ASSERT_TRUE(kj_tm_tx_busy(&m_tm));
    TEST_ASSERT_EQUAL_UINT8(1u, m_sent_count);
    TEST_ASSERT_EQUAL_UINT32((uint32_t)saved_len, (uint32_t)m_sent[0].len);
    TEST_ASSERT_EQUAL_MEMORY(saved, m_sent[0].bytes, saved_len);
    TEST_ASSERT_EQUAL_UINT8(1u, m_pending_calls);
    kj_tm_tx_done(&m_tm, KJ_OK);
}

static void test_replay_large_response_not_cached(void)
{
    uint8_t start_frame[KJ_TM_FRAME_MAX_SIZE];
    uint8_t read_frame[KJ_TM_FRAME_MAX_SIZE];
    uint16_t start_len;
    uint16_t read_len;

    start_len = build_start_download_frame(0x81u, 200u, start_frame);
    feed_and_complete(start_frame, start_len);

    read_len = build_read_frame(0x81u, 0u, read_frame);
    m_sent_count = 0u;
    feed_and_complete(read_frame, read_len);
    TEST_ASSERT_EQUAL_UINT8(1u, m_down_read_calls);
    TEST_ASSERT_EQUAL_UINT16(103u, sent_payload_len(0u));
    TEST_ASSERT_TRUE(sent_payload_len(0u) > (uint16_t)KJ_TM_CONFIG_DUP_REPLAY_MAX);

    /* 超过可缓存长度的应答不缓存：重发会重新执行 */
    m_sent_count = 0u;
    feed_and_complete(read_frame, read_len);
    TEST_ASSERT_EQUAL_UINT8(2u, m_down_read_calls);
    TEST_ASSERT_EQUAL_UINT8(1u, m_sent_count);
}

static void test_replay_tx_gating_and_replay_send_error(void)
{
    uint8_t frame[KJ_TM_FRAME_MAX_SIZE];
    uint8_t saved[KJ_TM_FRAME_MAX_SIZE];
    uint16_t saved_len;
    uint16_t flen;
    uint16_t consumed = 0u;

    flen = build_action_frame(0x07u, 1u, false, frame);
    feed_and_complete(frame, flen);
    TEST_ASSERT_EQUAL_UINT8(1u, m_act_calls);
    saved_len = m_sent[0].len;
    memcpy(saved, m_sent[0].bytes, saved_len);

    /* 先占用 TX，重放入口返回 BUSY */
    TEST_ASSERT_EQUAL_UINT32(KJ_TM_STATUS_OK, kj_tm_prop_notify(&m_tm, &prop_u8));
    TEST_ASSERT_TRUE(kj_tm_tx_busy(&m_tm));
    m_sent_count = 0u;
    consumed = 0xFFFFu;
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_BUSY,
        kj_tm_feed_stream(&m_tm, frame, flen, &consumed));
    TEST_ASSERT_EQUAL_UINT16(0u, consumed);
    TEST_ASSERT_EQUAL_UINT8(0u, m_sent_count);
    kj_tm_tx_done(&m_tm, KJ_OK);

    /* 重放 send 返回错误：不进入 tx_busy，缓存保留 */
    m_send_result = KJ_ERR_INTERNAL;
    consumed = 0u;
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INTERNAL,
        kj_tm_feed_stream(&m_tm, frame, flen, &consumed));
    TEST_ASSERT_EQUAL_UINT16(flen, consumed);
    TEST_ASSERT_FALSE(kj_tm_tx_busy(&m_tm));
    TEST_ASSERT_EQUAL_UINT8(1u, m_sent_count);
    TEST_ASSERT_EQUAL_UINT8(1u, m_act_calls);

    m_send_result = KJ_OK;
    m_sent_count = 0u;
    feed_and_complete(frame, flen);
    TEST_ASSERT_EQUAL_UINT8(1u, m_act_calls);
    TEST_ASSERT_EQUAL_UINT8(1u, m_sent_count);
    TEST_ASSERT_EQUAL_MEMORY(saved, m_sent[0].bytes, saved_len);
}

static void test_event_ack_does_not_touch_replay_cache(void)
{
    uint8_t frame[KJ_TM_FRAME_MAX_SIZE];
    uint8_t ack_payload[4] = {1u, 1u, 0u, 0u};
    uint8_t ack_frame[KJ_TM_FRAME_MAX_SIZE];
    uint16_t flen;
    uint16_t ack_len;
    uint16_t consumed = 0u;

    flen = build_action_frame(0x07u, 1u, false, frame);
    feed_and_complete(frame, flen);
    TEST_ASSERT_EQUAL_UINT8(1u, m_act_calls);

    m_sent_count = 0u;
    ack_len = encode_req((uint8_t)KJ_TM_OP_EVENT_ACK, 0u, ack_payload, 4u, ack_frame);
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_tm_feed_stream(&m_tm, ack_frame, ack_len, &consumed));
    TEST_ASSERT_EQUAL_UINT16(ack_len, consumed);
    TEST_ASSERT_FALSE(kj_tm_tx_busy(&m_tm));
    TEST_ASSERT_EQUAL_UINT8(0u, m_sent_count);

    feed_and_complete(frame, flen);
    TEST_ASSERT_EQUAL_UINT8(1u, m_act_calls);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_rx_reset_and_link_reset_discard_half_frame);
    RUN_TEST(test_rx_reset_keeps_pending_and_channel);
    RUN_TEST(test_tx_busy_blocks_and_feed_stream_two_frames);
    RUN_TEST(test_resp_action_busy_and_send_error);
    RUN_TEST(test_tick_timeout_defer_and_notify_busy);
    RUN_TEST(test_link_reset_clears_tx_busy_and_old_tx_done_safe);
    RUN_TEST(test_channel_large_read_feed_stream_gating);
    RUN_TEST(test_replay_action_and_new_request_clears);
    RUN_TEST(test_replay_ttl_linkreset_and_reset_req);
    RUN_TEST(test_replay_pending_busy_then_final_replay);
    RUN_TEST(test_replay_large_response_not_cached);
    RUN_TEST(test_replay_tx_gating_and_replay_send_error);
    RUN_TEST(test_event_ack_does_not_touch_replay_cache);
    return UNITY_END();
}
