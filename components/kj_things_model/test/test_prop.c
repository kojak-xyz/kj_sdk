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

static bool m_post_veto;
static uint8_t m_set_hook_calls;
static uint16_t m_set_hook_value;
static uint8_t m_set_hook_status;
static kj_tm_pending_t m_pending_handle;
static bool m_has_pending_handle;
static uint8_t m_event_ack_seq;
static enum kj_tm_status_e m_event_ack_status;
static uint8_t m_event_ack_calls;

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

static enum kj_tm_call_result_e on_set_hook(kj_tm_t *tm, const kj_tm_prop_t *self,
                                       const kj_tm_value_view_t *value,
                                       enum kj_tm_status_e *status_out,
                                       kj_tm_pending_t *pending_out)
{
    (void)tm;
    (void)self;
    (void)pending_out;
    m_set_hook_calls++;
    if ((value->len == 2u) && (value->data != NULL))
    {
        m_set_hook_value = kj_tm_le16(value->data);
    }
    *status_out = (enum kj_tm_status_e)m_set_hook_status;
    return KJ_TM_CALL_DONE;
}

static enum kj_tm_call_result_e on_get_hook(kj_tm_t *tm, const kj_tm_prop_t *self,
                                       kj_tm_value_buf_t *value_out,
                                       enum kj_tm_status_e *status_out,
                                       kj_tm_pending_t *pending_out)
{
    (void)tm;
    (void)self;
    (void)pending_out;
    value_out->data[0] = 0x55u;
    value_out->len = 1u;
    *status_out = KJ_TM_STATUS_OK;
    return KJ_TM_CALL_DONE;
}

static bool on_post_hook(kj_tm_t *tm, const kj_tm_prop_t *self,
                         const kj_tm_value_view_t *value)
{
    (void)tm;
    (void)self;
    (void)value;
    return !m_post_veto;
}

static enum kj_tm_call_result_e on_action_echo(kj_tm_t *tm, const kj_tm_action_t *self,
                                          const kj_tm_args_view_t *args,
                                          kj_tm_args_builder_t *args_out,
                                          enum kj_tm_status_e *status_out,
                                          kj_tm_pending_t *pending_out)
{
    uint8_t i;

    (void)tm;
    (void)self;
    (void)pending_out;
    *status_out = KJ_TM_STATUS_INVALID_ARGUMENT;
    if ((args->count == 1u) && (args->items[0].id == 1u) &&
        (args->items[0].value.data_type == (uint8_t)KJ_TM_DATA_TYPE_UINT16) &&
        (args->items[0].value.len == 2u))
    {
        uint16_t val = kj_tm_le16(args->items[0].value.data);
        if (kj_tm_args_builder_put_u32(args_out, 2u, (uint32_t)val + 1u) == KJ_OK)
        {
            *status_out = KJ_TM_STATUS_OK;
        }
    }
    i = 0u;
    (void)i;
    return KJ_TM_CALL_DONE;
}

static enum kj_tm_call_result_e on_action_pending(kj_tm_t *tm, const kj_tm_action_t *self,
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
    m_pending_handle = *pending_out;
    m_has_pending_handle = true;
    return KJ_TM_CALL_PENDING;
}

static void on_event_ack(kj_tm_t *tm, const kj_tm_event_t *self, uint8_t seq,
                         enum kj_tm_status_e status)
{
    (void)tm;
    (void)self;
    m_event_ack_seq = seq;
    m_event_ack_status = status;
    m_event_ack_calls++;
}

KJ_TM_PROP_DEFINE_BOOL(1, 1, prop_bool, true, NULL, NULL, NULL,
                       KJ_TM_PERM_READ | KJ_TM_PERM_WRITE, KJ_TM_POST_NEVER, NULL);
KJ_TM_PROP_DEFINE_UINT16(1, 2, prop_u16, 0x1000u, NULL, NULL, on_post_hook,
                         KJ_TM_PERM_READ | KJ_TM_PERM_WRITE | KJ_TM_PERM_POST,
                         KJ_TM_POST_ON_CHANGE, NULL);
KJ_TM_PROP_DEFINE_UINT16(1, 3, prop_write_only, 0u, NULL, NULL, NULL,
                         KJ_TM_PERM_WRITE, KJ_TM_POST_NEVER, NULL);
KJ_TM_PROP_DEFINE_UINT16(1, 4, prop_no_post, 7u, NULL, NULL, NULL,
                         KJ_TM_PERM_READ | KJ_TM_PERM_WRITE, KJ_TM_POST_NEVER, NULL);
KJ_TM_PROP_DEFINE_STRING(1, 5, prop_str, "hello", 16u, NULL, NULL, NULL,
                         KJ_TM_PERM_READ | KJ_TM_PERM_WRITE, KJ_TM_POST_NEVER, NULL);
KJ_TM_PROP_DEFINE_BYTES(1, 6, prop_bytes, 8u, NULL, NULL, NULL,
                        KJ_TM_PERM_READ | KJ_TM_PERM_WRITE, KJ_TM_POST_NEVER, NULL);
KJ_TM_PROP_DEFINE_UINT8(1, 8, prop_computed, 0u, NULL, on_get_hook, NULL,
                        KJ_TM_PERM_READ, KJ_TM_POST_NEVER, NULL);
KJ_TM_PROP_DEFINE_UINT16(1, 9, prop_set_hook, 0u, on_set_hook, NULL, NULL,
                         KJ_TM_PERM_READ | KJ_TM_PERM_WRITE, KJ_TM_POST_NEVER, NULL);

KJ_TM_PROP_ARRAY(props_s1)
{
    &prop_bool,
    &prop_u16,
    &prop_write_only,
    &prop_no_post,
    &prop_str,
    &prop_bytes,
    &prop_computed,
    &prop_set_hook,
};

KJ_TM_ACTION_DEFINE(1, 1, act_echo, on_action_echo, NULL);
KJ_TM_ACTION_DEFINE(1, 2, act_pending, on_action_pending, NULL);

KJ_TM_ACTION_ARRAY(actions_s1)
{
    &act_echo,
    &act_pending,
};

KJ_TM_EVENT_DEFINE(1, 1, evt_alert, on_event_ack, NULL);

KJ_TM_EVENT_ARRAY(events_s1)
{
    &evt_alert,
};

KJ_TM_SERVICE_DEFINE(1, srv_one, props_s1, (uint8_t)KJ_ARRAY_SIZE(props_s1),
                     actions_s1, (uint8_t)KJ_ARRAY_SIZE(actions_s1),
                     events_s1, (uint8_t)KJ_ARRAY_SIZE(events_s1),
                     NULL, 0u);

static const kj_tm_service_t *const m_services[] = {&srv_one};

static void reset_state(void)
{
    kj_tm_cfg_t cfg;

    memset(&cfg, 0, sizeof(cfg));
    cfg.send = test_send;
    cfg.send_ctx = NULL;
    cfg.services = m_services;
    cfg.service_count = (uint8_t)KJ_ARRAY_SIZE(m_services);

    m_sent_count = 0u;
    m_post_veto = false;
    m_set_hook_calls = 0u;
    m_set_hook_value = 0u;
    m_set_hook_status = (uint8_t)KJ_TM_STATUS_OK;
    m_has_pending_handle = false;
    memset(&m_pending_handle, 0, sizeof(m_pending_handle));
    m_event_ack_seq = 0u;
    m_event_ack_status = KJ_TM_STATUS_OK;
    m_event_ack_calls = 0u;

    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_tm_init(&m_tm, &cfg));
    TEST_ASSERT_EQUAL_UINT32(KJ_TM_STATUS_OK,
        kj_tm_prop_write_bool(&m_tm, &prop_bool, true, KJ_TM_NO_POST));
    TEST_ASSERT_EQUAL_UINT32(KJ_TM_STATUS_OK,
        kj_tm_prop_write_uint16(&m_tm, &prop_u16, 0x1000u, KJ_TM_NO_POST));
    TEST_ASSERT_EQUAL_UINT32(KJ_TM_STATUS_OK,
        kj_tm_prop_write_uint16(&m_tm, &prop_no_post, 7u, KJ_TM_NO_POST));
    TEST_ASSERT_EQUAL_UINT32(KJ_TM_STATUS_OK,
        kj_tm_prop_write_string(&m_tm, &prop_str, "hello", 5u, KJ_TM_NO_POST));
    TEST_ASSERT_EQUAL_UINT32(KJ_TM_STATUS_OK,
        kj_tm_prop_write_bytes(&m_tm, &prop_bytes, NULL, 0u, KJ_TM_NO_POST));
    TEST_ASSERT_EQUAL_UINT32(KJ_TM_STATUS_OK,
        kj_tm_prop_write_uint16(&m_tm, &prop_set_hook, 0u, KJ_TM_NO_POST));
    m_sent_count = 0u;
}

void setUp(void)
{
    reset_state();
}

void tearDown(void)
{
}

static void test_init_rejects_invalid_params(void)
{
    kj_tm_cfg_t cfg;

    memset(&cfg, 0, sizeof(cfg));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL, kj_tm_init(NULL, &cfg));
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_NULL, kj_tm_init(&m_tm, NULL));
    cfg.send = NULL;
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_PARAM, kj_tm_init(&m_tm, &cfg));
}

static void test_get_cached_props_and_errors(void)
{
    uint8_t req[2];

    clear_sent();
    req[0] = 1u;
    req[1] = 1u;
    feed_request(KJ_TM_OP_GET_PROP_REQ, 0x11u, req, 2u);
    TEST_ASSERT_EQUAL_UINT8(1u, m_sent_count);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_OP_GET_PROP_RSP, m_sent[0].opcode);
    TEST_ASSERT_EQUAL_HEX8(0x11u, m_sent[0].tid);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_OK, m_sent[0].payload[0]);
    TEST_ASSERT_EQUAL_HEX8(1u, m_sent[0].payload[1]);
    TEST_ASSERT_EQUAL_HEX8(1u, m_sent[0].payload[2]);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_DATA_TYPE_BOOL, m_sent[0].payload[3]);
    TEST_ASSERT_EQUAL_HEX8(1u, m_sent[0].payload[4]);
    TEST_ASSERT_EQUAL_HEX8(1u, m_sent[0].payload[5]);

    clear_sent();
    req[0] = 9u;
    feed_request(KJ_TM_OP_GET_PROP_REQ, 0x12u, req, 2u);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_INVALID_SERVICE, m_sent[0].payload[0]);

    clear_sent();
    req[0] = 1u;
    req[1] = 99u;
    feed_request(KJ_TM_OP_GET_PROP_REQ, 0x13u, req, 2u);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_INVALID_ID, m_sent[0].payload[0]);

    clear_sent();
    req[0] = 1u;
    req[1] = 3u;
    feed_request(KJ_TM_OP_GET_PROP_REQ, 0x14u, req, 2u);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_PERMISSION_DENIED, m_sent[0].payload[0]);

    clear_sent();
    feed_request(KJ_TM_OP_GET_PROP_REQ, 0x15u, req, 1u);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_LENGTH_ERROR, m_sent[0].payload[0]);
}

static void test_set_cached_prop_no_echo(void)
{
    uint8_t req[8];
    uint16_t val;

    clear_sent();
    req[0] = 1u;
    req[1] = 2u;
    req[2] = KJ_TM_DATA_TYPE_UINT16;
    req[3] = 2u;
    req[4] = 0x34u;
    req[5] = 0x12u;
    feed_request(KJ_TM_OP_SET_PROP_REQ, 0x21u, req, 6u);

    TEST_ASSERT_EQUAL_UINT8(1u, m_sent_count);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_OP_SET_PROP_RSP, m_sent[0].opcode);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_OK, m_sent[0].payload[0]);
    TEST_ASSERT_EQUAL_HEX8(0x34u, prop_u16.value[0]);
    TEST_ASSERT_EQUAL_HEX8(0x12u, prop_u16.value[1]);
    TEST_ASSERT_EQUAL_UINT32(KJ_TM_STATUS_OK, kj_tm_prop_read_uint16(&prop_u16, &val));
    TEST_ASSERT_EQUAL_HEX16(0x1234u, val);

    /* 类型不匹配 */
    clear_sent();
    req[2] = KJ_TM_DATA_TYPE_UINT32;
    req[3] = 2u;
    feed_request(KJ_TM_OP_SET_PROP_REQ, 0x22u, req, 6u);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_LENGTH_ERROR, m_sent[0].payload[0]);

    /* 不允许写 */
    clear_sent();
    req[0] = 1u;
    req[1] = 1u;
    req[2] = KJ_TM_DATA_TYPE_BOOL;
    req[3] = 1u;
    req[4] = 0u;
    feed_request(KJ_TM_OP_SET_PROP_REQ, 0x23u, req, 5u);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_OK, m_sent[0].payload[0]);

    clear_sent();
    req[0] = 1u;
    req[1] = 5u;
    req[2] = KJ_TM_DATA_TYPE_STRING;
    req[3] = 3u;
    memcpy(&req[4], "abc", 3u);
    feed_request(KJ_TM_OP_SET_PROP_REQ, 0x24u, req, 7u);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_OK, m_sent[0].payload[0]);

    clear_sent();
    req[3] = 20u;
    feed_request(KJ_TM_OP_SET_PROP_REQ, 0x25u, req, 7u);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_LENGTH_ERROR, m_sent[0].payload[0]);
}

static void test_business_write_triggers_and_permissions(void)
{
    uint16_t val = 0u;

    clear_sent();
    TEST_ASSERT_EQUAL_UINT32(KJ_TM_STATUS_OK,
        kj_tm_prop_write_uint16(&m_tm, &prop_u16, 0x2222u, KJ_TM_FOLLOW_TRIGGER));
    TEST_ASSERT_EQUAL_UINT8(1u, m_sent_count);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_OP_PROP_NOTIFY, m_sent[0].opcode);
    TEST_ASSERT_EQUAL_HEX8(1u, m_sent[0].payload[0]);
    TEST_ASSERT_EQUAL_HEX8(2u, m_sent[0].payload[1]);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_DATA_TYPE_UINT16, m_sent[0].payload[2]);
    TEST_ASSERT_EQUAL_HEX8(2u, m_sent[0].payload[3]);
    TEST_ASSERT_EQUAL_HEX16(0x2222u, kj_tm_le16(&m_sent[0].payload[4]));

    /* 值未变化，ON_CHANGE 不上报 */
    clear_sent();
    TEST_ASSERT_EQUAL_UINT32(KJ_TM_STATUS_OK,
        kj_tm_prop_write_uint16(&m_tm, &prop_u16, 0x2222u, KJ_TM_FOLLOW_TRIGGER));
    TEST_ASSERT_EQUAL_UINT8(0u, m_sent_count);

    /* FORCE_POST 强制上报 */
    TEST_ASSERT_EQUAL_UINT32(KJ_TM_STATUS_OK,
        kj_tm_prop_write_uint16(&m_tm, &prop_u16, 0x2222u, KJ_TM_FORCE_POST));
    TEST_ASSERT_EQUAL_UINT8(1u, m_sent_count);

    /* on_post 否决上报 */
    clear_sent();
    m_post_veto = true;
    TEST_ASSERT_EQUAL_UINT32(KJ_TM_STATUS_OK,
        kj_tm_prop_write_uint16(&m_tm, &prop_u16, 0x3333u, KJ_TM_FOLLOW_TRIGGER));
    TEST_ASSERT_EQUAL_UINT8(0u, m_sent_count);
    m_post_veto = false;

    /* 无 POST 权限但请求上报：拒绝且不改状态 */
    clear_sent();
    TEST_ASSERT_EQUAL_UINT32(KJ_TM_STATUS_PERMISSION_DENIED,
        kj_tm_prop_write_uint16(&m_tm, &prop_no_post, 0x4444u, KJ_TM_FORCE_POST));
    TEST_ASSERT_EQUAL_UINT8(0u, m_sent_count);
    TEST_ASSERT_EQUAL_UINT32(KJ_TM_STATUS_OK, kj_tm_prop_read_uint16(&prop_no_post, &val));
    TEST_ASSERT_EQUAL_HEX16(7u, val);
}

static void test_string_and_bytes_api(void)
{
    char buf[32];
    uint16_t len = 0u;
    uint8_t bytes[8];
    uint8_t raw_out[8];
    uint16_t out_len = 0u;

    TEST_ASSERT_EQUAL_UINT32(KJ_TM_STATUS_OK, kj_tm_prop_read_string(&prop_str, buf,
        (uint16_t)sizeof(buf), &len));
    TEST_ASSERT_EQUAL_UINT16(5u, len);
    TEST_ASSERT_EQUAL_STRING("hello", buf);

    TEST_ASSERT_EQUAL_UINT32(KJ_TM_STATUS_OK,
        kj_tm_prop_write_string(&m_tm, &prop_str, "abc", 3u, KJ_TM_NO_POST));
    TEST_ASSERT_EQUAL_UINT32(KJ_TM_STATUS_OK, kj_tm_prop_read_string(&prop_str, buf,
        (uint16_t)sizeof(buf), &len));
    TEST_ASSERT_EQUAL_UINT16(3u, len);
    TEST_ASSERT_EQUAL_STRING("abc", buf);

    /* 协议读取字符串 */
    clear_sent();
    {
        uint8_t req[2] = {1u, 5u};
        feed_request(KJ_TM_OP_GET_PROP_REQ, 0x31u, req, 2u);
        TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_OK, m_sent[0].payload[0]);
        TEST_ASSERT_EQUAL_HEX8(KJ_TM_DATA_TYPE_STRING, m_sent[0].payload[3]);
        TEST_ASSERT_EQUAL_HEX8(3u, m_sent[0].payload[4]);
        TEST_ASSERT_EQUAL_MEMORY("abc", &m_sent[0].payload[5], 3u);
    }

    bytes[0] = 0x01u;
    bytes[1] = 0x02u;
    bytes[2] = 0x03u;
    TEST_ASSERT_EQUAL_UINT32(KJ_TM_STATUS_OK,
        kj_tm_prop_write_bytes(&m_tm, &prop_bytes, bytes, 3u, KJ_TM_NO_POST));
    TEST_ASSERT_EQUAL_UINT32(KJ_TM_STATUS_OK, kj_tm_prop_read_bytes(&prop_bytes, raw_out,
        (uint16_t)sizeof(raw_out), &out_len));
    TEST_ASSERT_EQUAL_UINT16(3u, out_len);
    TEST_ASSERT_EQUAL_MEMORY(bytes, raw_out, 3u);

    TEST_ASSERT_EQUAL_UINT32(KJ_TM_STATUS_LENGTH_ERROR,
        kj_tm_prop_write_string(&m_tm, &prop_str, "0123456789abcdefg", 17u, KJ_TM_NO_POST));
}

static void test_get_hook_and_set_hook(void)
{
    uint8_t req[8];
    uint16_t val = 0u;

    clear_sent();
    req[0] = 1u;
    req[1] = 8u;
    feed_request(KJ_TM_OP_GET_PROP_REQ, 0x41u, req, 2u);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_OK, m_sent[0].payload[0]);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_DATA_TYPE_UINT8, m_sent[0].payload[3]);
    TEST_ASSERT_EQUAL_HEX8(0x55u, m_sent[0].payload[5]);

    clear_sent();
    req[0] = 1u;
    req[1] = 9u;
    req[2] = KJ_TM_DATA_TYPE_UINT16;
    req[3] = 2u;
    req[4] = 0x42u;
    req[5] = 0x00u;
    feed_request(KJ_TM_OP_SET_PROP_REQ, 0x42u, req, 6u);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_OK, m_sent[0].payload[0]);
    TEST_ASSERT_EQUAL_UINT8(1u, m_set_hook_calls);
    TEST_ASSERT_EQUAL_HEX16(0x0042u, m_set_hook_value);
    /* hook 未调用写 API，缓存保持原值（灵活性） */
    TEST_ASSERT_EQUAL_UINT32(KJ_TM_STATUS_OK, kj_tm_prop_read_uint16(&prop_set_hook, &val));
    TEST_ASSERT_EQUAL_HEX16(0u, val);

    clear_sent();
    m_set_hook_status = (uint8_t)KJ_TM_STATUS_VALUE_ERROR;
    feed_request(KJ_TM_OP_SET_PROP_REQ, 0x43u, req, 6u);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_VALUE_ERROR, m_sent[0].payload[0]);
}

static void test_action_sync_and_errors(void)
{
    uint8_t req[10];

    clear_sent();
    req[0] = 1u;
    req[1] = 1u;
    req[2] = 1u; /* arg count */
    req[3] = 1u; /* arg id */
    req[4] = KJ_TM_DATA_TYPE_UINT16;
    req[5] = 2u;
    req[6] = 0x22u;
    req[7] = 0x11u;
    feed_request(KJ_TM_OP_INVOKE_ACTION_REQ, 0x51u, req, 8u);

    TEST_ASSERT_EQUAL_UINT8(1u, m_sent_count);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_OP_INVOKE_ACTION_RSP, m_sent[0].opcode);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_OK, m_sent[0].payload[0]);
    TEST_ASSERT_EQUAL_HEX8(1u, m_sent[0].payload[3]); /* output count */
    TEST_ASSERT_EQUAL_HEX8(2u, m_sent[0].payload[4]); /* out id */
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_DATA_TYPE_UINT32, m_sent[0].payload[5]);
    TEST_ASSERT_EQUAL_HEX8(4u, m_sent[0].payload[6]);
    TEST_ASSERT_EQUAL_HEX32(0x1123u, kj_tm_le32(&m_sent[0].payload[7]));

    clear_sent();
    req[1] = 9u;
    feed_request(KJ_TM_OP_INVOKE_ACTION_REQ, 0x52u, req, 8u);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_INVALID_ID, m_sent[0].payload[0]);
}

static void test_action_pending_busy_and_stale_handle(void)
{
    uint8_t req[3] = {1u, 2u, 0u};
    kj_tm_arg_view_t out_arg;
    uint8_t val = 0x77u;
    kj_tm_pending_t stale;

    clear_sent();
    feed_request(KJ_TM_OP_INVOKE_ACTION_REQ, 0x61u, req, 3u); /* count=0, 3 字节 */
    TEST_ASSERT_EQUAL_UINT8(0u, m_sent_count);
    TEST_ASSERT_TRUE(m_has_pending_handle);
    stale = m_pending_handle;

    /* 新请求忙碌 */
    {
        uint8_t get_req[2] = {1u, 1u};
        feed_request(KJ_TM_OP_GET_PROP_REQ, 0x62u, get_req, 2u);
        TEST_ASSERT_EQUAL_UINT8(1u, m_sent_count);
        TEST_ASSERT_EQUAL_HEX8(KJ_TM_OP_GET_PROP_RSP, m_sent[0].opcode);
        TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_BUSY, m_sent[0].payload[0]);
    }

    /* 事件 ACK 在挂起期间仍可处理 */
    {
        uint8_t ack[4] = {1u, 1u, 9u, KJ_TM_STATUS_OK};
        feed_request(KJ_TM_OP_EVENT_ACK, 0u, ack, 4u);
        TEST_ASSERT_EQUAL_UINT8(1u, m_event_ack_calls);
        TEST_ASSERT_EQUAL_UINT8(9u, m_event_ack_seq);
    }

    clear_sent();
    out_arg.id = 3u;
    out_arg.value.data_type = KJ_TM_DATA_TYPE_UINT8;
    out_arg.value.len = 1u;
    out_arg.value.data = &val;
    TEST_ASSERT_EQUAL_UINT32(KJ_OK, kj_tm_resp_action(m_pending_handle,
                                                      KJ_TM_STATUS_OK, &out_arg, 1u));
    TEST_ASSERT_EQUAL_UINT8(1u, m_sent_count);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_OP_INVOKE_ACTION_RSP, m_sent[0].opcode);
    TEST_ASSERT_EQUAL_HEX8(0x61u, m_sent[0].tid);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_OK, m_sent[0].payload[0]);
    TEST_ASSERT_EQUAL_HEX8(1u, m_sent[0].payload[3]);
    TEST_ASSERT_EQUAL_HEX8(3u, m_sent[0].payload[4]);
    TEST_ASSERT_EQUAL_HEX8(1u, m_sent[0].payload[6]);
    TEST_ASSERT_EQUAL_HEX8(0x77u, m_sent[0].payload[7]);

    /* 重复使用旧句柄失败 */
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_STATE,
        kj_tm_resp_action(stale, KJ_TM_STATUS_OK, NULL, 0u));
    TEST_ASSERT_EQUAL_UINT8(1u, m_sent_count);
}

static void test_pending_timeout_and_reset(void)
{
    uint8_t req[3] = {1u, 2u, 0u};
    kj_tm_pending_t handle;

    kj_tm_tick(&m_tm, 100u);
    clear_sent();
    feed_request(KJ_TM_OP_INVOKE_ACTION_REQ, 0x71u, req, 3u);
    handle = m_pending_handle;
    TEST_ASSERT_EQUAL_UINT8(0u, m_sent_count);

    kj_tm_tick(&m_tm, 100u + KJ_TM_CONFIG_PENDING_TIMEOUT_MS - 1u);
    TEST_ASSERT_EQUAL_UINT8(0u, m_sent_count);

    kj_tm_tick(&m_tm, 100u + KJ_TM_CONFIG_PENDING_TIMEOUT_MS);
    TEST_ASSERT_EQUAL_UINT8(1u, m_sent_count);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_OP_INVOKE_ACTION_RSP, m_sent[0].opcode);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_TIMEOUT, m_sent[0].payload[0]);
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_STATE,
        kj_tm_resp_action(handle, KJ_TM_STATUS_OK, NULL, 0u));

    /* 挂起中收到复位请求 */
    clear_sent();
    feed_request(KJ_TM_OP_INVOKE_ACTION_REQ, 0x72u, req, 3u);
    handle = m_pending_handle;
    TEST_ASSERT_EQUAL_UINT8(0u, m_sent_count);
    feed_request(KJ_TM_OP_RESET_REQ, 0x73u, NULL, 0u);
    TEST_ASSERT_EQUAL_UINT8(1u, m_sent_count);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_OP_RESET_RSP, m_sent[0].opcode);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_OK, m_sent[0].payload[0]);
    TEST_ASSERT_EQUAL_UINT32(KJ_ERR_INVALID_STATE,
        kj_tm_resp_action(handle, KJ_TM_STATUS_OK, NULL, 0u));

    /* 复位后新请求可用 */
    clear_sent();
    {
        uint8_t get_req[2] = {1u, 1u};
        feed_request(KJ_TM_OP_GET_PROP_REQ, 0x74u, get_req, 2u);
        TEST_ASSERT_EQUAL_HEX8(KJ_TM_OP_GET_PROP_RSP, m_sent[0].opcode);
        TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_OK, m_sent[0].payload[0]);
    }
}

static void test_event_notify_and_ack(void)
{
    uint8_t val = 0x07u;
    kj_tm_arg_view_t args[1];

    args[0].id = 1u;
    args[0].value.data_type = KJ_TM_DATA_TYPE_UINT8;
    args[0].value.len = 1u;
    args[0].value.data = &val;

    clear_sent();
    TEST_ASSERT_EQUAL_UINT32(KJ_TM_STATUS_OK,
        kj_tm_event_notify(&m_tm, &evt_alert, args, 1u, 0x12345678u, 9u));
    TEST_ASSERT_EQUAL_UINT8(1u, m_sent_count);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_OP_EVENT_NOTIFY, m_sent[0].opcode);
    TEST_ASSERT_EQUAL_HEX8(0u, m_sent[0].tid);
    TEST_ASSERT_EQUAL_HEX32(0x12345678u, kj_tm_le32(&m_sent[0].payload[0]));
    TEST_ASSERT_EQUAL_HEX8(9u, m_sent[0].payload[4]);
    TEST_ASSERT_EQUAL_HEX8(1u, m_sent[0].payload[5]);
    TEST_ASSERT_EQUAL_HEX8(1u, m_sent[0].payload[6]);
    TEST_ASSERT_EQUAL_HEX8(1u, m_sent[0].payload[7]);
    TEST_ASSERT_EQUAL_HEX8(1u, m_sent[0].payload[8]);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_DATA_TYPE_UINT8, m_sent[0].payload[9]);
    TEST_ASSERT_EQUAL_HEX8(1u, m_sent[0].payload[10]);
    TEST_ASSERT_EQUAL_HEX8(0x07u, m_sent[0].payload[11]);
    TEST_ASSERT_EQUAL_UINT16(12u, m_sent[0].payload_len);

    {
        uint8_t ack[4] = {1u, 1u, 9u, KJ_TM_STATUS_ABORTED};
        feed_request(KJ_TM_OP_EVENT_ACK, 0u, ack, 4u);
        TEST_ASSERT_EQUAL_UINT8(1u, m_event_ack_calls);
        TEST_ASSERT_EQUAL_UINT8(9u, m_event_ack_seq);
        TEST_ASSERT_EQUAL_HEX8(KJ_TM_STATUS_ABORTED, m_event_ack_status);
    }
}

static void test_manual_prop_notify_permission(void)
{
    clear_sent();
    TEST_ASSERT_EQUAL_UINT32(KJ_TM_STATUS_OK, kj_tm_prop_notify(&m_tm, &prop_u16));
    TEST_ASSERT_EQUAL_UINT8(1u, m_sent_count);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_OP_PROP_NOTIFY, m_sent[0].opcode);

    clear_sent();
    TEST_ASSERT_EQUAL_UINT32(KJ_TM_STATUS_PERMISSION_DENIED,
                             kj_tm_prop_notify(&m_tm, &prop_no_post));
    TEST_ASSERT_EQUAL_UINT8(0u, m_sent_count);
}

static void test_sync_tx_done_in_send_allows_multiple_frames(void)
{
    uint8_t req[2] = {1u, 1u};
    uint8_t frame1[KJ_TM_FRAME_MAX_SIZE];
    uint8_t frame2[KJ_TM_FRAME_MAX_SIZE];
    uint8_t both[KJ_TM_FRAME_MAX_SIZE * 2u];
    uint16_t len1;
    uint16_t len2;
    uint16_t consumed = 0u;

    clear_sent();
    len1 = kj_tm_frame_encode(frame1, (uint16_t)sizeof(frame1),
                              (uint8_t)KJ_TM_OP_GET_PROP_REQ, 0x81u, req, 2u);
    len2 = kj_tm_frame_encode(frame2, (uint16_t)sizeof(frame2),
                              (uint8_t)KJ_TM_OP_GET_PROP_REQ, 0x82u, req, 2u);
    TEST_ASSERT_TRUE((len1 > 0u) && (len2 > 0u));
    memcpy(both, frame1, len1);
    memcpy(&both[len1], frame2, len2);

    TEST_ASSERT_EQUAL_UINT32(KJ_OK,
        kj_tm_feed_stream(&m_tm, both, (uint16_t)(len1 + len2), &consumed));
    TEST_ASSERT_EQUAL_UINT16((uint16_t)(len1 + len2), consumed);
    TEST_ASSERT_FALSE(kj_tm_tx_busy(&m_tm));
    TEST_ASSERT_EQUAL_UINT8(2u, m_sent_count);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_OP_GET_PROP_RSP, m_sent[0].opcode);
    TEST_ASSERT_EQUAL_HEX8(0x81u, m_sent[0].tid);
    TEST_ASSERT_EQUAL_HEX8(KJ_TM_OP_GET_PROP_RSP, m_sent[1].opcode);
    TEST_ASSERT_EQUAL_HEX8(0x82u, m_sent[1].tid);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_init_rejects_invalid_params);
    RUN_TEST(test_get_cached_props_and_errors);
    RUN_TEST(test_set_cached_prop_no_echo);
    RUN_TEST(test_business_write_triggers_and_permissions);
    RUN_TEST(test_string_and_bytes_api);
    RUN_TEST(test_get_hook_and_set_hook);
    RUN_TEST(test_action_sync_and_errors);
    RUN_TEST(test_action_pending_busy_and_stale_handle);
    RUN_TEST(test_pending_timeout_and_reset);
    RUN_TEST(test_event_notify_and_ack);
    RUN_TEST(test_manual_prop_notify_permission);
    RUN_TEST(test_sync_tx_done_in_send_allows_multiple_frames);
    return UNITY_END();
}
