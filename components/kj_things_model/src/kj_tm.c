#include "kj_tm.h"

#include <stddef.h>
#include <string.h>

KJ_STATIC_ASSERT(KJ_TM_CONFIG_PROP_VALUE_MAX <= 64u);
KJ_STATIC_ASSERT(KJ_TM_CONFIG_MAX_ARGS <= 2u);
KJ_STATIC_ASSERT(KJ_TM_CONFIG_ARGS_MAX_BYTES <= KJ_TM_FRAME_CONTENT_MAX);
KJ_STATIC_ASSERT(KJ_TM_CONFIG_CHANNEL_MAX_CHUNK <= KJ_TM_FRAME_CONTENT_MAX);
KJ_STATIC_ASSERT(KJ_TM_FRAME_MAX_WIRE_SIZE <= KJ_TM_FRAME_MAX_SIZE);
#if KJ_TM_CONFIG_ENABLE_DUP_REPLAY
KJ_STATIC_ASSERT(KJ_TM_CONFIG_DUP_REPLAY_MAX <= KJ_TM_FRAME_MAX_SIZE);
KJ_STATIC_ASSERT(KJ_TM_CONFIG_DUP_REPLAY_MAX > 0u);
#endif

enum
{
    PENDING_STATE_IDLE = 0,
    PENDING_STATE_ACTIVE = 1
};

static void record_io_error(kj_tm_t *tm, kj_ret_t ret)
{
    if (tm->io_ret == KJ_OK)
    {
        tm->io_ret = ret;
    }
}

#if KJ_TM_CONFIG_ENABLE_DUP_REPLAY
static void replay_clear(kj_tm_t *tm)
{
    tm->replay_valid = 0u;
    tm->replay_len = 0u;
    tm->replay_ms = 0u;
    memset(&tm->replay_sig, 0, sizeof(tm->replay_sig));
    memset(tm->replay_frame, 0, sizeof(tm->replay_frame));
}

static bool replay_is_fresh(const kj_tm_t *tm)
{
#if KJ_TM_CONFIG_DUP_REPLAY_TIMEOUT_MS == 0
    (void)tm;
    return true;
#else
    int32_t age = (int32_t)(tm->now_ms - tm->replay_ms);
    if (age < 0)
    {
        return false;
    }
    return (uint32_t)age <= (uint32_t)KJ_TM_CONFIG_DUP_REPLAY_TIMEOUT_MS;
#endif
}

static bool replay_matches(const kj_tm_t *tm, const kj_tm_req_sig_t *sig)
{
    if ((tm->replay_valid == 0u) || (sig == NULL))
    {
        return false;
    }
    if (!replay_is_fresh(tm))
    {
        return false;
    }
    return (tm->replay_sig.tid == sig->tid) &&
           (tm->replay_sig.opcode == sig->opcode) &&
           (tm->replay_sig.payload_len == sig->payload_len) &&
           (tm->replay_sig.payload_crc == sig->payload_crc);
}

static void replay_cache_commit(kj_tm_t *tm, uint16_t frame_len)
{
    if (tm->cache_ctx_valid == 0u)
    {
        return;
    }
    if ((frame_len == 0u) ||
        (frame_len > (uint16_t)KJ_TM_CONFIG_DUP_REPLAY_MAX))
    {
        /* 超出可缓存长度：保持/置为空缓存状态。 */
        tm->replay_valid = 0u;
        tm->replay_len = 0u;
        tm->replay_ms = 0u;
        return;
    }
    tm->replay_sig = tm->cache_ctx_sig;
    tm->replay_len = frame_len;
    tm->replay_ms = tm->now_ms;
    memcpy(tm->replay_frame, tm->tx_buf, frame_len);
    tm->replay_valid = 1u;
}
#else
static void replay_clear(kj_tm_t *tm)
{
    (void)tm;
}
#endif

static kj_tm_req_sig_t make_req_sig(uint8_t tid, uint8_t opcode,
                                    const uint8_t *payload, uint16_t payload_len)
{
    kj_tm_req_sig_t sig;

    sig.tid = tid;
    sig.opcode = opcode;
    sig.payload_len = payload_len;
    sig.payload_crc = kj_tm_crc16_ccitt(payload, payload_len);
    return sig;
}

static void tx_begin_send(kj_tm_t *tm)
{
    tm->tx_in_send = 1u;
    tm->tx_done_seen = 0u;
}

static void tx_send_failed(kj_tm_t *tm)
{
    tm->tx_in_send = 0u;
    tm->tx_done_seen = 0u;
}

static void transmit_accept(kj_tm_t *tm)
{
    if (tm->tx_in_send != 0u)
    {
        tm->tx_in_send = 0u;
        if (tm->tx_done_seen != 0u)
        {
            tm->tx_done_seen = 0u;
            tm->tx_busy = 0u;
            return;
        }
    }
    tm->tx_busy = 1u;
}

static bool tx_blocked(const kj_tm_t *tm)
{
    return (tm->tx_busy != 0u) || (tm->in_frame != 0u);
}

static bool prop_is_variable(const kj_tm_prop_t *prop)
{
    return (prop->data_type == (uint8_t)KJ_TM_DATA_TYPE_STRING) ||
           (prop->data_type == (uint8_t)KJ_TM_DATA_TYPE_BYTES);
}

static uint16_t prop_capacity(const kj_tm_prop_t *prop)
{
    if (prop_is_variable(prop))
    {
        return prop->max_len;
    }
    return kj_tm_value_fixed_size(prop->data_type);
}

static uint16_t prop_value_len(const kj_tm_prop_t *prop)
{
    if (prop_is_variable(prop))
    {
        if (prop->value == NULL)
        {
            return 0u;
        }
        return (uint16_t)prop->value[prop->max_len];
    }
    return kj_tm_value_fixed_size(prop->data_type);
}

static const kj_tm_service_t *find_service(const kj_tm_t *tm, uint8_t siid)
{
    uint8_t i;

    if (tm == NULL)
    {
        return NULL;
    }
    for (i = 0; i < tm->service_count; i++)
    {
        if ((tm->services[i] != NULL) && (tm->services[i]->siid == siid))
        {
            return tm->services[i];
        }
    }
    return NULL;
}

static const kj_tm_prop_t *find_prop_in_service(const kj_tm_service_t *srv, uint8_t piid)
{
    uint8_t i;

    if (srv == NULL)
    {
        return NULL;
    }
    for (i = 0; i < srv->prop_count; i++)
    {
        if ((srv->props[i] != NULL) && (srv->props[i]->piid == piid))
        {
            return srv->props[i];
        }
    }
    return NULL;
}

static const kj_tm_action_t *find_action_in_service(const kj_tm_service_t *srv, uint8_t aiid)
{
    uint8_t i;

    if (srv == NULL)
    {
        return NULL;
    }
    for (i = 0; i < srv->act_count; i++)
    {
        if ((srv->actions[i] != NULL) && (srv->actions[i]->aiid == aiid))
        {
            return srv->actions[i];
        }
    }
    return NULL;
}

#if KJ_TM_CONFIG_ENABLE_EVENT_ACK
static const kj_tm_event_t *find_event_in_service(const kj_tm_service_t *srv, uint8_t eiid)
{
    uint8_t i;

    if (srv == NULL)
    {
        return NULL;
    }
    for (i = 0; i < srv->evt_count; i++)
    {
        if ((srv->events[i] != NULL) && (srv->events[i]->eiid == eiid))
        {
            return srv->events[i];
        }
    }
    return NULL;
}
#endif

const kj_tm_prop_t *kj_tm_find_prop(const kj_tm_t *inst, uint8_t siid, uint8_t piid)
{
    return find_prop_in_service(find_service(inst, siid), piid);
}

static kj_ret_t send_payload(kj_tm_t *tm, uint8_t opcode, uint8_t tid, uint16_t payload_len)
{
    uint16_t total;
    kj_ret_t ret;

    if (tm->tx_busy != 0u)
    {
        return KJ_ERR_BUSY;
    }
    if (tm->send_fn == NULL)
    {
        return KJ_ERR_INVALID_STATE;
    }
    if (payload_len > KJ_TM_FRAME_CONTENT_MAX)
    {
        return KJ_ERR_DATA_SIZE;
    }

    total = kj_tm_frame_encode(tm->tx_buf, (uint16_t)sizeof(tm->tx_buf), opcode, tid,
                               tm->payload_buf, payload_len);
    if (total == 0u)
    {
        return KJ_ERR_DATA_SIZE;
    }
    tx_begin_send(tm);
    ret = tm->send_fn(tm->send_ctx, tm->tx_buf, total);
    if (ret != KJ_OK)
    {
        tx_send_failed(tm);
        record_io_error(tm, ret);
        return ret;
    }
    transmit_accept(tm);
#if KJ_TM_CONFIG_ENABLE_DUP_REPLAY
    replay_cache_commit(tm, total);
#endif
    return KJ_OK;
}

#if KJ_TM_CONFIG_ENABLE_NOTIFY
static uint8_t *tx_payload_begin(kj_tm_t *tm, uint8_t opcode, uint8_t tid)
{
    tm->tx_buf[KJ_TM_FRAME_OFF_SYNC] = (uint8_t)KJ_TM_FRAME_SYNC;
    tm->tx_buf[KJ_TM_FRAME_OFF_VER] = (uint8_t)KJ_TM_PROTOCOL_VERSION;
    tm->tx_buf[KJ_TM_FRAME_OFF_FLAGS] = 0u;
    tm->tx_buf[KJ_TM_FRAME_OFF_LEN_LO] = 0u;
    tm->tx_buf[KJ_TM_FRAME_OFF_LEN_HI] = 0u;
    tm->tx_buf[KJ_TM_FRAME_OFF_OPCODE] = opcode;
    tm->tx_buf[KJ_TM_FRAME_OFF_TID] = tid;
    return &tm->tx_buf[KJ_TM_FRAME_OFF_PAYLOAD];
}

static kj_ret_t tx_payload_end(kj_tm_t *tm, uint16_t payload_len)
{
    uint16_t len_field;
    uint16_t crc;
    uint16_t total;
    kj_ret_t ret;

    if (tm->tx_busy != 0u)
    {
        return KJ_ERR_BUSY;
    }
    if (tm->send_fn == NULL)
    {
        return KJ_ERR_INVALID_STATE;
    }
    if (payload_len > KJ_TM_FRAME_CONTENT_MAX)
    {
        return KJ_ERR_DATA_SIZE;
    }

    len_field = (uint16_t)(2u + payload_len);
    tm->tx_buf[KJ_TM_FRAME_OFF_LEN_LO] = (uint8_t)(len_field & 0xFFu);
    tm->tx_buf[KJ_TM_FRAME_OFF_LEN_HI] = (uint8_t)((len_field >> 8) & 0xFFu);
    crc = kj_tm_crc16_ccitt(&tm->tx_buf[KJ_TM_FRAME_OFF_VER],
                            (uint16_t)(KJ_TM_FRAME_HEADER_SIZE + payload_len));
    tm->tx_buf[KJ_TM_FRAME_OFF_PAYLOAD + payload_len] = (uint8_t)(crc & 0xFFu);
    tm->tx_buf[KJ_TM_FRAME_OFF_PAYLOAD + payload_len + 1u] = (uint8_t)((crc >> 8) & 0xFFu);
    total = (uint16_t)(KJ_TM_FRAME_MIN_SIZE + payload_len);
    tx_begin_send(tm);
    ret = tm->send_fn(tm->send_ctx, tm->tx_buf, total);
    if (ret == KJ_OK)
    {
        transmit_accept(tm);
    }
    else
    {
        tx_send_failed(tm);
    }
    return ret;
}
#endif

static kj_ret_t send_prop_get_rsp(kj_tm_t *tm, uint8_t tid, enum kj_tm_status_e status,
                                  uint8_t siid, uint8_t piid, const kj_tm_value_view_t *value)
{
    uint16_t pos = 3u;

    tm->payload_buf[0] = (uint8_t)status;
    tm->payload_buf[1] = siid;
    tm->payload_buf[2] = piid;

    if ((status == KJ_TM_STATUS_OK) && (value != NULL))
    {
        uint16_t encoded = kj_tm_value_encode(&tm->payload_buf[pos],
                                              (uint16_t)(KJ_TM_FRAME_CONTENT_MAX - pos),
                                              value);
        if (encoded == 0u)
        {
            tm->payload_buf[0] = (uint8_t)KJ_TM_STATUS_ERROR;
        }
        else
        {
            pos = (uint16_t)(pos + encoded);
        }
    }
    return send_payload(tm, (uint8_t)KJ_TM_OP_GET_PROP_RSP, tid, pos);
}

static kj_ret_t send_prop_set_rsp(kj_tm_t *tm, uint8_t tid, enum kj_tm_status_e status,
                                  uint8_t siid, uint8_t piid)
{
    tm->payload_buf[0] = (uint8_t)status;
    tm->payload_buf[1] = siid;
    tm->payload_buf[2] = piid;
    return send_payload(tm, (uint8_t)KJ_TM_OP_SET_PROP_RSP, tid, 3u);
}

static kj_ret_t send_action_error_rsp(kj_tm_t *tm, uint8_t tid, enum kj_tm_status_e status,
                                      uint8_t siid, uint8_t aiid)
{
    tm->payload_buf[0] = (uint8_t)status;
    tm->payload_buf[1] = siid;
    tm->payload_buf[2] = aiid;
    tm->payload_buf[3] = 0u;
    return send_payload(tm, (uint8_t)KJ_TM_OP_INVOKE_ACTION_RSP, tid, 4u);
}

static kj_ret_t send_channel_simple_rsp(kj_tm_t *tm, uint8_t opcode, uint8_t tid,
                                        enum kj_tm_status_e status, uint8_t siid, uint8_t ciid)
{
    tm->payload_buf[0] = (uint8_t)status;
    tm->payload_buf[1] = siid;
    tm->payload_buf[2] = ciid;
    return send_payload(tm, opcode, tid, 3u);
}

static kj_ret_t send_channel_data_rsp(kj_tm_t *tm, uint8_t tid, enum kj_tm_status_e status,
                                      uint8_t siid, uint8_t ciid, uint32_t next_offset)
{
    tm->payload_buf[0] = (uint8_t)status;
    tm->payload_buf[1] = siid;
    tm->payload_buf[2] = ciid;
    kj_tm_store_le32(&tm->payload_buf[3], next_offset);
    return send_payload(tm, (uint8_t)KJ_TM_OP_CHANNEL_DATA_RSP, tid, 7u);
}

static kj_ret_t send_channel_read_rsp_error(kj_tm_t *tm, uint8_t tid, enum kj_tm_status_e status,
                                            uint8_t siid, uint8_t ciid, uint32_t offset)
{
    tm->payload_buf[0] = (uint8_t)status;
    tm->payload_buf[1] = siid;
    tm->payload_buf[2] = ciid;
    kj_tm_store_le32(&tm->payload_buf[3], offset);
    return send_payload(tm, (uint8_t)KJ_TM_OP_CHANNEL_READ_RSP, tid, 7u);
}

static void pending_invalidate(kj_tm_t *tm)
{
    if (tm->pending_state == (uint8_t)PENDING_STATE_ACTIVE)
    {
        tm->pending_state = (uint8_t)PENDING_STATE_IDLE;
        tm->pending_token++;
        if (tm->pending_token == 0u)
        {
            tm->pending_token = 1u;
        }
    }
}

static kj_ret_t pending_offer(kj_tm_t *tm, kj_tm_pending_t *pending_out)
{
#if KJ_TM_CONFIG_ENABLE_ASYNC_PENDING
    if (tm->pending_state == (uint8_t)PENDING_STATE_ACTIVE)
    {
        return KJ_ERR_BUSY;
    }
    if (pending_out == NULL)
    {
        return KJ_ERR_NULL;
    }

    tm->pending_token++;
    if (tm->pending_token == 0u)
    {
        tm->pending_token = 1u;
    }
    pending_out->inst = tm;
    pending_out->token = tm->pending_token;
    return KJ_OK;
#else
    (void)tm;
    (void)pending_out;
    return KJ_ERR_NOT_SUPPORTED;
#endif
}

static kj_ret_t pending_activate(kj_tm_t *tm, uint8_t op, uint8_t tid, uint8_t siid, uint8_t id)
{
#if KJ_TM_CONFIG_ENABLE_ASYNC_PENDING
    if (tm->pending_state == (uint8_t)PENDING_STATE_ACTIVE)
    {
        return KJ_ERR_BUSY;
    }
    tm->pending_state = (uint8_t)PENDING_STATE_ACTIVE;
    tm->pending_op = op;
    tm->pending_tid = tid;
    tm->pending_siid = siid;
    tm->pending_id = id;
    tm->pending_deadline_ms = tm->now_ms + (uint32_t)KJ_TM_CONFIG_PENDING_TIMEOUT_MS;
    tm->pending_sig = tm->cache_ctx_sig;
    return KJ_OK;
#else
    (void)tm;
    (void)op;
    (void)tid;
    (void)siid;
    (void)id;
    return KJ_ERR_NOT_SUPPORTED;
#endif
}

static void channel_clear(kj_tm_t *tm)
{
    tm->chan_active = 0u;
    tm->chan_tid = 0u;
    tm->chan_direction = 0u;
    tm->chan_checksum_type = 0u;
    tm->chan_srv = NULL;
    tm->chan = NULL;
    tm->chan_total = 0u;
    tm->chan_offset = 0u;
    tm->chan_crc = 0xFFFFFFFFu;
    tm->chan_expected_crc = 0u;
    tm->chan_last_ms = 0u;
}

static void channel_abort_local(kj_tm_t *tm, enum kj_tm_abort_reason_e reason)
{
    if ((tm->chan_active != 0u) && (tm->chan != NULL) && (tm->chan->on_abort != NULL))
    {
        tm->chan->on_abort(tm, tm->chan, reason);
    }
    channel_clear(tm);
}

static enum kj_tm_status_e store_property_value(const kj_tm_prop_t *prop,
                                           const uint8_t *data, uint16_t len)
{
    if (prop->value == NULL)
    {
        return KJ_TM_STATUS_ERROR;
    }

    if (prop_is_variable(prop))
    {
        if (len > prop->max_len)
        {
            return KJ_TM_STATUS_LENGTH_ERROR;
        }
        memset(prop->value, 0, prop->max_len);
        if (len > 0u)
        {
            memcpy(prop->value, data, len);
        }
        prop->value[prop->max_len] = (uint8_t)len;
    }
    else
    {
        uint16_t fixed = kj_tm_value_fixed_size(prop->data_type);
        if ((fixed == 0u) || (len != fixed))
        {
            return KJ_TM_STATUS_LENGTH_ERROR;
        }
        memcpy(prop->value, data, len);
    }
    return KJ_TM_STATUS_OK;
}

static bool property_value_changed(const kj_tm_prop_t *prop,
                                   const uint8_t *data, uint16_t len)
{
    uint16_t old_len = prop_value_len(prop);

    if (old_len != len)
    {
        return true;
    }
    if (len == 0u)
    {
        return false;
    }
    if ((prop->value == NULL) || (data == NULL))
    {
        return true;
    }
    return memcmp(prop->value, data, len) != 0;
}

static kj_ret_t prop_notify_internal(kj_tm_t *tm, const kj_tm_prop_t *prop,
                                     const uint8_t *data, uint16_t len)
{
#if KJ_TM_CONFIG_ENABLE_NOTIFY
    uint8_t *payload;
    uint16_t total;

    if (tx_blocked(tm))
    {
        return KJ_ERR_BUSY;
    }
    total = (uint16_t)(4u + len);
    if (total > KJ_TM_FRAME_CONTENT_MAX)
    {
        return KJ_ERR_DATA_SIZE;
    }
    payload = tx_payload_begin(tm, (uint8_t)KJ_TM_OP_PROP_NOTIFY, 0u);
    payload[0] = prop->siid;
    payload[1] = prop->piid;
    payload[2] = prop->data_type;
    payload[3] = (uint8_t)len;
    if (len > 0u)
    {
        memcpy(&payload[4], data, len);
    }
    return tx_payload_end(tm, total);
#else
    (void)tm;
    (void)prop;
    (void)data;
    (void)len;
    return KJ_ERR_NOT_SUPPORTED;
#endif
}

static kj_ret_t send_busy_rsp(kj_tm_t *tm, uint8_t opcode, uint8_t tid,
                              const uint8_t *payload, uint16_t payload_len)
{
    uint8_t siid = (payload_len >= 1u) ? payload[0] : 0u;
    uint8_t id = (payload_len >= 2u) ? payload[1] : 0u;

    switch (opcode)
    {
        case KJ_TM_OP_GET_PROP_REQ:
            return send_prop_get_rsp(tm, tid, KJ_TM_STATUS_BUSY, siid, id, NULL);
        case KJ_TM_OP_SET_PROP_REQ:
            return send_prop_set_rsp(tm, tid, KJ_TM_STATUS_BUSY, siid, id);
        case KJ_TM_OP_INVOKE_ACTION_REQ:
            return send_action_error_rsp(tm, tid, KJ_TM_STATUS_BUSY, siid, id);
        case KJ_TM_OP_CHANNEL_START_REQ:
            return send_channel_simple_rsp(tm, (uint8_t)KJ_TM_OP_CHANNEL_START_RSP, tid,
                                           KJ_TM_STATUS_BUSY, siid, id);
        case KJ_TM_OP_CHANNEL_DATA_REQ:
            return send_channel_data_rsp(tm, tid, KJ_TM_STATUS_BUSY, siid, id,
                                         tm->chan_active ? tm->chan_offset : 0u);
        case KJ_TM_OP_CHANNEL_READ_REQ:
            return send_channel_read_rsp_error(tm, tid, KJ_TM_STATUS_BUSY, siid, id, 0u);
        case KJ_TM_OP_CHANNEL_END_REQ:
            return send_channel_simple_rsp(tm, (uint8_t)KJ_TM_OP_CHANNEL_END_RSP, tid,
                                           KJ_TM_STATUS_BUSY, siid, id);
        case KJ_TM_OP_CHANNEL_ABORT_REQ:
            return send_channel_simple_rsp(tm, (uint8_t)KJ_TM_OP_CHANNEL_ABORT_RSP, tid,
                                           KJ_TM_STATUS_BUSY, siid, id);
        default:
            return KJ_OK;
    }
}

static void handle_get_prop_req(kj_tm_t *tm, uint8_t tid,
                                const uint8_t *payload, uint16_t payload_len)
{
    uint8_t siid = 0u;
    uint8_t piid = 0u;
    const kj_tm_service_t *srv;
    const kj_tm_prop_t *prop;
    enum kj_tm_status_e status = KJ_TM_STATUS_OK;

    if (payload_len < 2u)
    {
        (void)send_prop_get_rsp(tm, tid, KJ_TM_STATUS_LENGTH_ERROR, 0u, 0u, NULL);
        return;
    }
    siid = payload[0];
    piid = payload[1];

    srv = find_service(tm, siid);
    if (srv == NULL)
    {
        (void)send_prop_get_rsp(tm, tid, KJ_TM_STATUS_INVALID_SERVICE, siid, piid, NULL);
        return;
    }
    prop = find_prop_in_service(srv, piid);
    if (prop == NULL)
    {
        (void)send_prop_get_rsp(tm, tid, KJ_TM_STATUS_INVALID_ID, siid, piid, NULL);
        return;
    }
    if ((prop->permission & (uint8_t)KJ_TM_PERM_READ) == 0u)
    {
        (void)send_prop_get_rsp(tm, tid, KJ_TM_STATUS_PERMISSION_DENIED, siid, piid, NULL);
        return;
    }

    if (prop->on_get != NULL)
    {
        kj_tm_value_buf_t out;
        kj_tm_pending_t pending;
        enum kj_tm_call_result_e result;
        kj_ret_t offer;
        uint16_t max_len = prop_capacity(prop);
        uint16_t data_cap;

        data_cap = (max_len > (uint16_t)(KJ_TM_FRAME_CONTENT_MAX - 5u)) ?
                   (uint16_t)(KJ_TM_FRAME_CONTENT_MAX - 5u) : max_len;
        out.data_type = prop->data_type;
        out.cap = data_cap;
        out.len = 0u;
        out.data = &tm->payload_buf[5];
        status = KJ_TM_STATUS_ERROR;
        pending.inst = NULL;
        pending.token = 0u;
        offer = pending_offer(tm, &pending);
        if (offer != KJ_OK)
        {
            pending.inst = NULL;
            pending.token = 0u;
        }

        result = prop->on_get(tm, prop, &out, &status, &pending);
        if (result == KJ_TM_CALL_PENDING)
        {
            if ((offer == KJ_OK) &&
                (pending_activate(tm, (uint8_t)KJ_TM_OP_GET_PROP_REQ, tid, siid, piid) == KJ_OK))
            {
                return;
            }
            status = (offer == KJ_ERR_NOT_SUPPORTED) ? KJ_TM_STATUS_NOT_SUPPORTED :
                                                       KJ_TM_STATUS_ERROR;
            (void)send_prop_get_rsp(tm, tid, status, siid, piid, NULL);
            return;
        }

        if (status == KJ_TM_STATUS_OK)
        {
            kj_tm_value_view_t view;
            view.data_type = out.data_type;
            view.len = out.len;
            view.data = out.data;
            if ((out.data_type != prop->data_type) ||
                (out.len > out.cap) ||
                (kj_tm_value_validate(&view) != KJ_OK))
            {
                status = KJ_TM_STATUS_ERROR;
            }
        }
        if (status != KJ_TM_STATUS_OK)
        {
            (void)send_prop_get_rsp(tm, tid, status, siid, piid, NULL);
            return;
        }

        tm->payload_buf[0] = (uint8_t)status;
        tm->payload_buf[1] = siid;
        tm->payload_buf[2] = piid;
        tm->payload_buf[3] = out.data_type;
        tm->payload_buf[4] = (uint8_t)out.len;
        (void)send_payload(tm, (uint8_t)KJ_TM_OP_GET_PROP_RSP, tid,
                           (uint16_t)(5u + out.len));
        return;
    }

    {
        uint16_t len = prop_value_len(prop);
        kj_tm_value_view_t view;
        view.data_type = prop->data_type;
        view.len = len;
        view.data = prop->value;
        if ((prop->value == NULL) || (kj_tm_value_validate(&view) != KJ_OK))
        {
            (void)send_prop_get_rsp(tm, tid, KJ_TM_STATUS_ERROR, siid, piid, NULL);
            return;
        }
        (void)send_prop_get_rsp(tm, tid, KJ_TM_STATUS_OK, siid, piid, &view);
    }
}

static void handle_set_prop_req(kj_tm_t *tm, uint8_t tid,
                                const uint8_t *payload, uint16_t payload_len)
{
    uint8_t siid = 0u;
    uint8_t piid = 0u;
    const uint8_t *p;
    uint16_t remaining;
    kj_tm_value_view_t value;
    kj_ret_t vret;
    const kj_tm_service_t *srv;
    const kj_tm_prop_t *prop;
    enum kj_tm_status_e status;

    if (payload_len < 2u)
    {
        (void)send_prop_set_rsp(tm, tid, KJ_TM_STATUS_LENGTH_ERROR, 0u, 0u);
        return;
    }
    siid = payload[0];
    piid = payload[1];
    p = &payload[2];
    remaining = (uint16_t)(payload_len - 2u);
    vret = kj_tm_value_parse(&p, &remaining, &value);
    if ((vret != KJ_OK) || (remaining != 0u))
    {
        status = (vret == KJ_ERR_INVALID_DATA) ? KJ_TM_STATUS_TYPE_MISMATCH :
                                                KJ_TM_STATUS_LENGTH_ERROR;
        (void)send_prop_set_rsp(tm, tid, status, siid, piid);
        return;
    }

    srv = find_service(tm, siid);
    if (srv == NULL)
    {
        (void)send_prop_set_rsp(tm, tid, KJ_TM_STATUS_INVALID_SERVICE, siid, piid);
        return;
    }
    prop = find_prop_in_service(srv, piid);
    if (prop == NULL)
    {
        (void)send_prop_set_rsp(tm, tid, KJ_TM_STATUS_INVALID_ID, siid, piid);
        return;
    }
    if ((prop->permission & (uint8_t)KJ_TM_PERM_WRITE) == 0u)
    {
        (void)send_prop_set_rsp(tm, tid, KJ_TM_STATUS_PERMISSION_DENIED, siid, piid);
        return;
    }
    if (value.data_type != prop->data_type)
    {
        (void)send_prop_set_rsp(tm, tid, KJ_TM_STATUS_TYPE_MISMATCH, siid, piid);
        return;
    }
    if (prop_is_variable(prop))
    {
        if (value.len > prop->max_len)
        {
            (void)send_prop_set_rsp(tm, tid, KJ_TM_STATUS_LENGTH_ERROR, siid, piid);
            return;
        }
    }
    else if (value.len != kj_tm_value_fixed_size(prop->data_type))
    {
        (void)send_prop_set_rsp(tm, tid, KJ_TM_STATUS_LENGTH_ERROR, siid, piid);
        return;
    }

    if (prop->on_set != NULL)
    {
        kj_tm_pending_t pending;
        enum kj_tm_call_result_e result;
        kj_ret_t offer;

        status = KJ_TM_STATUS_ERROR;
        pending.inst = NULL;
        pending.token = 0u;
        offer = pending_offer(tm, &pending);
        if (offer != KJ_OK)
        {
            pending.inst = NULL;
            pending.token = 0u;
        }
        result = prop->on_set(tm, prop, &value, &status, &pending);
        if (result == KJ_TM_CALL_PENDING)
        {
            if ((offer == KJ_OK) &&
                (pending_activate(tm, (uint8_t)KJ_TM_OP_SET_PROP_REQ, tid, siid, piid) == KJ_OK))
            {
                return;
            }
            status = (offer == KJ_ERR_NOT_SUPPORTED) ? KJ_TM_STATUS_NOT_SUPPORTED :
                                                       KJ_TM_STATUS_ERROR;
        }
        (void)send_prop_set_rsp(tm, tid, status, siid, piid);
        return;
    }

    status = kj_tm_prop_write_raw(tm, prop, prop->data_type, value.data, value.len,
                                  KJ_TM_NO_POST);
    (void)send_prop_set_rsp(tm, tid, status, siid, piid);
}

static void handle_action_req(kj_tm_t *tm, uint8_t tid,
                              const uint8_t *payload, uint16_t payload_len)
{
    uint8_t siid = 0u;
    uint8_t aiid = 0u;
    kj_tm_args_view_t args;
    const kj_tm_service_t *srv;
    const kj_tm_action_t *act;
    enum kj_tm_status_e status = KJ_TM_STATUS_OK;
    kj_tm_args_builder_t builder;
    kj_tm_pending_t pending;
    enum kj_tm_call_result_e result;
    kj_ret_t offer;
    uint16_t entries_cap;

    if (payload_len < 2u)
    {
        (void)send_action_error_rsp(tm, tid, KJ_TM_STATUS_LENGTH_ERROR, 0u, 0u);
        return;
    }
    siid = payload[0];
    aiid = payload[1];

    if (kj_tm_args_parse(&payload[2], (uint16_t)(payload_len - 2u), &args) != KJ_OK)
    {
        (void)send_action_error_rsp(tm, tid, KJ_TM_STATUS_INVALID_ARGUMENT, siid, aiid);
        return;
    }

    srv = find_service(tm, siid);
    if (srv == NULL)
    {
        (void)send_action_error_rsp(tm, tid, KJ_TM_STATUS_INVALID_SERVICE, siid, aiid);
        return;
    }
    act = find_action_in_service(srv, aiid);
    if (act == NULL)
    {
        (void)send_action_error_rsp(tm, tid, KJ_TM_STATUS_INVALID_ID, siid, aiid);
        return;
    }
    if (act->invoke == NULL)
    {
        (void)send_action_error_rsp(tm, tid, KJ_TM_STATUS_NOT_SUPPORTED, siid, aiid);
        return;
    }

    entries_cap = (uint16_t)(KJ_TM_FRAME_CONTENT_MAX - 4u);
    if (entries_cap > (uint16_t)KJ_TM_CONFIG_ARGS_MAX_BYTES)
    {
        entries_cap = (uint16_t)KJ_TM_CONFIG_ARGS_MAX_BYTES;
    }
    (void)kj_tm_args_builder_init(&builder, &tm->payload_buf[4], entries_cap);
    pending.inst = NULL;
    pending.token = 0u;
    offer = pending_offer(tm, &pending);
    if (offer != KJ_OK)
    {
        pending.inst = NULL;
        pending.token = 0u;
    }
    result = act->invoke(tm, act, &args, &builder, &status, &pending);
    if (result == KJ_TM_CALL_PENDING)
    {
        if ((offer == KJ_OK) &&
            (pending_activate(tm, (uint8_t)KJ_TM_OP_INVOKE_ACTION_REQ, tid, siid, aiid) == KJ_OK))
        {
            return;
        }
        status = (offer == KJ_ERR_NOT_SUPPORTED) ? KJ_TM_STATUS_NOT_SUPPORTED :
                                                   KJ_TM_STATUS_ERROR;
        (void)send_action_error_rsp(tm, tid, status, siid, aiid);
        return;
    }

    tm->payload_buf[0] = (uint8_t)status;
    tm->payload_buf[1] = siid;
    tm->payload_buf[2] = aiid;
    if (status == KJ_TM_STATUS_OK)
    {
        tm->payload_buf[3] = builder.count;
        (void)send_payload(tm, (uint8_t)KJ_TM_OP_INVOKE_ACTION_RSP, tid,
                           (uint16_t)(4u + builder.len));
    }
    else
    {
        tm->payload_buf[3] = 0u;
        (void)send_payload(tm, (uint8_t)KJ_TM_OP_INVOKE_ACTION_RSP, tid, 4u);
    }
}

static void handle_event_ack(kj_tm_t *tm, const uint8_t *payload, uint16_t payload_len)
{
#if KJ_TM_CONFIG_ENABLE_EVENT_ACK
    uint8_t siid;
    uint8_t eiid;
    uint8_t seq;
    enum kj_tm_status_e status;
    const kj_tm_service_t *srv;
    const kj_tm_event_t *evt;

    if (payload_len < 4u)
    {
        return;
    }
    siid = payload[0];
    eiid = payload[1];
    seq = payload[2];
    status = (enum kj_tm_status_e)payload[3];
    srv = find_service(tm, siid);
    evt = find_event_in_service(srv, eiid);
    if ((evt != NULL) && (evt->on_ack != NULL))
    {
        evt->on_ack(tm, evt, seq, status);
    }
#else
    (void)tm;
    (void)payload;
    (void)payload_len;
#endif
}

static void handle_reset_req(kj_tm_t *tm, uint8_t tid)
{
    replay_clear(tm);
    pending_invalidate(tm);
    if (tm->chan_active != 0u)
    {
        channel_abort_local(tm, KJ_TM_ABORT_LINK_RESET);
    }
    tm->payload_buf[0] = (uint8_t)KJ_TM_STATUS_OK;
    (void)send_payload(tm, (uint8_t)KJ_TM_OP_RESET_RSP, tid, 1u);
}

static void handle_channel_start(kj_tm_t *tm, uint8_t tid,
                                 const uint8_t *payload, uint16_t payload_len)
{
#if KJ_TM_CONFIG_ENABLE_CHANNEL_BULK
    uint8_t siid = (payload_len >= 1u) ? payload[0] : 0u;
    uint8_t ciid = (payload_len >= 2u) ? payload[1] : 0u;
    uint8_t direction;
    uint8_t checksum_type;
    uint32_t total_size;
    uint32_t checksum;
    const kj_tm_service_t *srv;
    const kj_tm_channel_t *chan = NULL;
    enum kj_tm_status_e status = KJ_TM_STATUS_OK;
    uint8_t i;

    if (payload_len < 12u)
    {
        (void)send_channel_simple_rsp(tm, (uint8_t)KJ_TM_OP_CHANNEL_START_RSP, tid,
                                      KJ_TM_STATUS_LENGTH_ERROR, siid, ciid);
        return;
    }
    if (tm->chan_active != 0u)
    {
        (void)send_channel_simple_rsp(tm, (uint8_t)KJ_TM_OP_CHANNEL_START_RSP, tid,
                                      KJ_TM_STATUS_BUSY, siid, ciid);
        return;
    }

    direction = payload[2];
    checksum_type = payload[3];
    total_size = kj_tm_le32(&payload[4]);
    checksum = kj_tm_le32(&payload[8]);

    srv = find_service(tm, siid);
    if (srv == NULL)
    {
        (void)send_channel_simple_rsp(tm, (uint8_t)KJ_TM_OP_CHANNEL_START_RSP, tid,
                                      KJ_TM_STATUS_INVALID_SERVICE, siid, ciid);
        return;
    }
    for (i = 0; i < srv->chan_count; i++)
    {
        if ((srv->channels[i] != NULL) && (srv->channels[i]->ciid == ciid))
        {
            chan = srv->channels[i];
            break;
        }
    }
    if (chan == NULL)
    {
        (void)send_channel_simple_rsp(tm, (uint8_t)KJ_TM_OP_CHANNEL_START_RSP, tid,
                                      KJ_TM_STATUS_INVALID_ID, siid, ciid);
        return;
    }
    if ((direction != chan->direction) ||
        ((direction != (uint8_t)KJ_TM_CHANNEL_DIR_UPLOAD) &&
         (direction != (uint8_t)KJ_TM_CHANNEL_DIR_DOWNLOAD)))
    {
        (void)send_channel_simple_rsp(tm, (uint8_t)KJ_TM_OP_CHANNEL_START_RSP, tid,
                                      KJ_TM_STATUS_INVALID_ARGUMENT, siid, ciid);
        return;
    }
    if ((checksum_type != (uint8_t)KJ_TM_CHECKSUM_NONE) &&
        (checksum_type != (uint8_t)KJ_TM_CHECKSUM_CRC32))
    {
        (void)send_channel_simple_rsp(tm, (uint8_t)KJ_TM_OP_CHANNEL_START_RSP, tid,
                                      KJ_TM_STATUS_NOT_SUPPORTED, siid, ciid);
        return;
    }
    if (checksum_type != chan->checksum_type)
    {
        (void)send_channel_simple_rsp(tm, (uint8_t)KJ_TM_OP_CHANNEL_START_RSP, tid,
                                      KJ_TM_STATUS_NOT_SUPPORTED, siid, ciid);
        return;
    }
    if ((total_size == 0u) || ((chan->max_size != 0u) && (total_size > chan->max_size)))
    {
        (void)send_channel_simple_rsp(tm, (uint8_t)KJ_TM_OP_CHANNEL_START_RSP, tid,
                                      KJ_TM_STATUS_LENGTH_ERROR, siid, ciid);
        return;
    }
    if ((direction == (uint8_t)KJ_TM_CHANNEL_DIR_UPLOAD) && (chan->on_write == NULL))
    {
        (void)send_channel_simple_rsp(tm, (uint8_t)KJ_TM_OP_CHANNEL_START_RSP, tid,
                                      KJ_TM_STATUS_NOT_SUPPORTED, siid, ciid);
        return;
    }
    if ((direction == (uint8_t)KJ_TM_CHANNEL_DIR_DOWNLOAD) && (chan->on_read == NULL))
    {
        (void)send_channel_simple_rsp(tm, (uint8_t)KJ_TM_OP_CHANNEL_START_RSP, tid,
                                      KJ_TM_STATUS_NOT_SUPPORTED, siid, ciid);
        return;
    }
    if (chan->on_open != NULL)
    {
        status = chan->on_open(tm, chan, total_size, checksum_type);
        if (status != KJ_TM_STATUS_OK)
        {
            (void)send_channel_simple_rsp(tm, (uint8_t)KJ_TM_OP_CHANNEL_START_RSP, tid,
                                          status, siid, ciid);
            return;
        }
    }

    tm->chan_active = 1u;
    tm->chan_tid = tid;
    tm->chan_direction = direction;
    tm->chan_checksum_type = checksum_type;
    tm->chan_srv = srv;
    tm->chan = chan;
    tm->chan_total = total_size;
    tm->chan_offset = 0u;
    tm->chan_crc = 0xFFFFFFFFu;
    tm->chan_expected_crc = checksum;
    tm->chan_last_ms = tm->now_ms;

    (void)send_channel_simple_rsp(tm, (uint8_t)KJ_TM_OP_CHANNEL_START_RSP, tid,
                                  KJ_TM_STATUS_OK, siid, ciid);
#else
    (void)tm;
    (void)tid;
    (void)payload;
    (void)payload_len;
#endif
}

static void handle_channel_data(kj_tm_t *tm, uint8_t tid,
                                const uint8_t *payload, uint16_t payload_len)
{
#if KJ_TM_CONFIG_ENABLE_CHANNEL_BULK
    uint8_t siid = (payload_len >= 1u) ? payload[0] : 0u;
    uint8_t ciid = (payload_len >= 2u) ? payload[1] : 0u;
    uint32_t offset;
    uint16_t data_len;
    const uint8_t *data;
    enum kj_tm_status_e status = KJ_TM_STATUS_OK;

    if (payload_len < 6u)
    {
        (void)send_channel_data_rsp(tm, tid, KJ_TM_STATUS_LENGTH_ERROR, siid, ciid,
                                    tm->chan_active ? tm->chan_offset : 0u);
        return;
    }
    if ((tm->chan_active == 0u) || (tm->chan == NULL) ||
        (tm->chan->siid != siid) || (tm->chan->ciid != ciid) ||
        (tm->chan_direction != (uint8_t)KJ_TM_CHANNEL_DIR_UPLOAD))
    {
        (void)send_channel_data_rsp(tm, tid, KJ_TM_STATUS_STATE_ERROR, siid, ciid,
                                    tm->chan_active ? tm->chan_offset : 0u);
        return;
    }

    offset = kj_tm_le32(&payload[2]);
    data = &payload[6];
    data_len = (uint16_t)(payload_len - 6u);
    if ((data_len == 0u) || (data_len > (uint16_t)KJ_TM_CONFIG_CHANNEL_MAX_CHUNK))
    {
        (void)send_channel_data_rsp(tm, tid, KJ_TM_STATUS_LENGTH_ERROR, siid, ciid,
                                    tm->chan_offset);
        return;
    }
    if (offset > tm->chan_offset)
    {
        (void)send_channel_data_rsp(tm, tid, KJ_TM_STATUS_INVALID_OFFSET, siid, ciid,
                                    tm->chan_offset);
        return;
    }
    if (offset < tm->chan_offset)
    {
        /* 重复块：ack 当前进度，不重复写入 */
        (void)send_channel_data_rsp(tm, tid, KJ_TM_STATUS_OK, siid, ciid, tm->chan_offset);
        return;
    }
    if (((uint64_t)offset + (uint64_t)data_len) > (uint64_t)tm->chan_total)
    {
        (void)send_channel_data_rsp(tm, tid, KJ_TM_STATUS_LENGTH_ERROR, siid, ciid,
                                    tm->chan_offset);
        return;
    }
    if (tm->chan->on_write == NULL)
    {
        status = KJ_TM_STATUS_NOT_SUPPORTED;
    }
    else
    {
        status = tm->chan->on_write(tm, tm->chan, offset, data, data_len);
    }
    if (status == KJ_TM_STATUS_OK)
    {
        if (tm->chan_checksum_type == (uint8_t)KJ_TM_CHECKSUM_CRC32)
        {
            tm->chan_crc = kj_tm_crc32_update(tm->chan_crc, data, data_len);
        }
        tm->chan_offset = (uint32_t)(tm->chan_offset + data_len);
        tm->chan_last_ms = tm->now_ms;
    }
    (void)send_channel_data_rsp(tm, tid, status, siid, ciid, tm->chan_offset);
#else
    (void)tm;
    (void)tid;
    (void)payload;
    (void)payload_len;
#endif
}

static void handle_channel_read(kj_tm_t *tm, uint8_t tid,
                                const uint8_t *payload, uint16_t payload_len)
{
#if KJ_TM_CONFIG_ENABLE_CHANNEL_BULK
    uint8_t siid = (payload_len >= 1u) ? payload[0] : 0u;
    uint8_t ciid = (payload_len >= 2u) ? payload[1] : 0u;
    uint32_t offset;
    uint16_t cap;
    uint16_t out_len = 0u;
    uint8_t *data_out;
    enum kj_tm_status_e status = KJ_TM_STATUS_OK;

    if (payload_len < 6u)
    {
        (void)send_channel_read_rsp_error(tm, tid, KJ_TM_STATUS_LENGTH_ERROR, siid, ciid, 0u);
        return;
    }
    offset = kj_tm_le32(&payload[2]);
    if ((tm->chan_active == 0u) || (tm->chan == NULL) ||
        (tm->chan->siid != siid) || (tm->chan->ciid != ciid) ||
        (tm->chan_direction != (uint8_t)KJ_TM_CHANNEL_DIR_DOWNLOAD))
    {
        (void)send_channel_read_rsp_error(tm, tid, KJ_TM_STATUS_STATE_ERROR, siid, ciid, offset);
        return;
    }
    if (offset > tm->chan_offset)
    {
        (void)send_channel_read_rsp_error(tm, tid, KJ_TM_STATUS_INVALID_OFFSET, siid, ciid,
                                          offset);
        return;
    }

    cap = (uint16_t)(KJ_TM_FRAME_CONTENT_MAX - 7u);
    if (cap > (uint16_t)KJ_TM_CONFIG_CHANNEL_MAX_CHUNK)
    {
        cap = (uint16_t)KJ_TM_CONFIG_CHANNEL_MAX_CHUNK;
    }

    tm->payload_buf[1] = siid;
    tm->payload_buf[2] = ciid;
    kj_tm_store_le32(&tm->payload_buf[3], offset);
    data_out = &tm->payload_buf[7];

    if (tm->chan->on_read == NULL)
    {
        status = KJ_TM_STATUS_NOT_SUPPORTED;
    }
    else if (offset >= tm->chan_total)
    {
        out_len = 0u;
        status = KJ_TM_STATUS_OK;
    }
    else
    {
        status = tm->chan->on_read(tm, tm->chan, offset, data_out, cap, &out_len);
    }

    if (status == KJ_TM_STATUS_OK)
    {
        if ((out_len > cap) ||
            (((uint64_t)offset + (uint64_t)out_len) > (uint64_t)tm->chan_total))
        {
            status = KJ_TM_STATUS_LENGTH_ERROR;
            out_len = 0u;
        }
    }

    tm->payload_buf[0] = (uint8_t)status;
    if (status != KJ_TM_STATUS_OK)
    {
        (void)send_payload(tm, (uint8_t)KJ_TM_OP_CHANNEL_READ_RSP, tid, 7u);
        return;
    }

    if ((uint32_t)(offset + out_len) > tm->chan_offset)
    {
        tm->chan_offset = (uint32_t)(offset + out_len);
    }
    tm->chan_last_ms = tm->now_ms;
    (void)send_payload(tm, (uint8_t)KJ_TM_OP_CHANNEL_READ_RSP, tid,
                       (uint16_t)(7u + out_len));
#else
    (void)tm;
    (void)tid;
    (void)payload;
    (void)payload_len;
#endif
}

static void handle_channel_end(kj_tm_t *tm, uint8_t tid,
                               const uint8_t *payload, uint16_t payload_len)
{
#if KJ_TM_CONFIG_ENABLE_CHANNEL_BULK
    uint8_t siid = (payload_len >= 1u) ? payload[0] : 0u;
    uint8_t ciid = (payload_len >= 2u) ? payload[1] : 0u;
    enum kj_tm_status_e status = KJ_TM_STATUS_OK;
    const kj_tm_channel_t *chan;

    if (payload_len < 2u)
    {
        (void)send_channel_simple_rsp(tm, (uint8_t)KJ_TM_OP_CHANNEL_END_RSP, tid,
                                      KJ_TM_STATUS_LENGTH_ERROR, siid, ciid);
        return;
    }
    if ((tm->chan_active == 0u) || (tm->chan == NULL) ||
        (tm->chan->siid != siid) || (tm->chan->ciid != ciid))
    {
        (void)send_channel_simple_rsp(tm, (uint8_t)KJ_TM_OP_CHANNEL_END_RSP, tid,
                                      KJ_TM_STATUS_STATE_ERROR, siid, ciid);
        return;
    }

    chan = tm->chan;
    if (tm->chan_offset != tm->chan_total)
    {
        status = KJ_TM_STATUS_LENGTH_ERROR;
    }
    else if ((tm->chan_direction == (uint8_t)KJ_TM_CHANNEL_DIR_UPLOAD) &&
             (tm->chan_checksum_type == (uint8_t)KJ_TM_CHECKSUM_CRC32))
    {
        if (kj_tm_crc32_final(tm->chan_crc) != tm->chan_expected_crc)
        {
            status = KJ_TM_STATUS_CHECKSUM_ERROR;
        }
    }

    if (status != KJ_TM_STATUS_OK)
    {
        channel_abort_local(tm, KJ_TM_ABORT_ERROR);
    }
    else
    {
        if (chan->on_finish != NULL)
        {
            status = chan->on_finish(tm, chan);
        }
        if (status != KJ_TM_STATUS_OK)
        {
            channel_abort_local(tm, KJ_TM_ABORT_ERROR);
        }
        else
        {
            channel_clear(tm);
        }
    }

    (void)send_channel_simple_rsp(tm, (uint8_t)KJ_TM_OP_CHANNEL_END_RSP, tid,
                                  status, siid, ciid);
#else
    (void)tm;
    (void)tid;
    (void)payload;
    (void)payload_len;
#endif
}

static void handle_channel_abort(kj_tm_t *tm, uint8_t tid,
                                 const uint8_t *payload, uint16_t payload_len)
{
#if KJ_TM_CONFIG_ENABLE_CHANNEL_BULK
    uint8_t siid = (payload_len >= 1u) ? payload[0] : 0u;
    uint8_t ciid = (payload_len >= 2u) ? payload[1] : 0u;
    enum kj_tm_status_e status = KJ_TM_STATUS_OK;

    if (payload_len < 2u)
    {
        status = KJ_TM_STATUS_LENGTH_ERROR;
    }
    else if ((tm->chan_active == 0u) || (tm->chan == NULL) ||
             (tm->chan->siid != siid) || (tm->chan->ciid != ciid))
    {
        status = KJ_TM_STATUS_STATE_ERROR;
    }
    else
    {
        channel_abort_local(tm, KJ_TM_ABORT_BY_REQUEST);
    }
    (void)send_channel_simple_rsp(tm, (uint8_t)KJ_TM_OP_CHANNEL_ABORT_RSP, tid,
                                  status, siid, ciid);
#else
    (void)tm;
    (void)tid;
    (void)payload;
    (void)payload_len;
#endif
}

static bool is_known_request_opcode(uint8_t opcode)
{
    switch (opcode)
    {
        case KJ_TM_OP_GET_PROP_REQ:
        case KJ_TM_OP_SET_PROP_REQ:
        case KJ_TM_OP_INVOKE_ACTION_REQ:
        case KJ_TM_OP_CHANNEL_START_REQ:
        case KJ_TM_OP_CHANNEL_DATA_REQ:
        case KJ_TM_OP_CHANNEL_READ_REQ:
        case KJ_TM_OP_CHANNEL_END_REQ:
        case KJ_TM_OP_CHANNEL_ABORT_REQ:
            return true;
        default:
            return false;
    }
}

static bool is_channel_request_opcode(uint8_t opcode)
{
    switch (opcode)
    {
        case KJ_TM_OP_CHANNEL_START_REQ:
        case KJ_TM_OP_CHANNEL_DATA_REQ:
        case KJ_TM_OP_CHANNEL_READ_REQ:
        case KJ_TM_OP_CHANNEL_END_REQ:
        case KJ_TM_OP_CHANNEL_ABORT_REQ:
            return true;
        default:
            return false;
    }
}

static void dispatch_channel_request(kj_tm_t *tm, uint8_t opcode, uint8_t tid,
                                     const uint8_t *payload, uint16_t payload_len)
{
    switch (opcode)
    {
        case KJ_TM_OP_CHANNEL_START_REQ:
            handle_channel_start(tm, tid, payload, payload_len);
            break;
        case KJ_TM_OP_CHANNEL_DATA_REQ:
            handle_channel_data(tm, tid, payload, payload_len);
            break;
        case KJ_TM_OP_CHANNEL_READ_REQ:
            handle_channel_read(tm, tid, payload, payload_len);
            break;
        case KJ_TM_OP_CHANNEL_END_REQ:
            handle_channel_end(tm, tid, payload, payload_len);
            break;
        case KJ_TM_OP_CHANNEL_ABORT_REQ:
            handle_channel_abort(tm, tid, payload, payload_len);
            break;
        default:
            break;
    }
}

#if KJ_TM_CONFIG_ENABLE_DUP_REPLAY
static void replay_send(kj_tm_t *tm)
{
    kj_ret_t ret;

    if ((tm->replay_valid == 0u) || (tm->replay_len == 0u) || (tm->tx_busy != 0u))
    {
        return;
    }
    if (tm->send_fn == NULL)
    {
        record_io_error(tm, KJ_ERR_INVALID_STATE);
        return;
    }
    tx_begin_send(tm);
    ret = tm->send_fn(tm->send_ctx, tm->replay_frame, tm->replay_len);
    if (ret != KJ_OK)
    {
        tx_send_failed(tm);
        record_io_error(tm, ret);
        return;
    }
    transmit_accept(tm);
}
#endif

static void process_frame(void *ctx, const kj_tm_frame_view_t *frame)
{
    kj_tm_t *tm = (kj_tm_t *)ctx;
    uint8_t opcode = frame->opcode;
    uint8_t tid = frame->tid;
    const uint8_t *payload = frame->payload;
    uint16_t payload_len = frame->payload_len;
    kj_tm_req_sig_t sig;

    if (opcode == (uint8_t)KJ_TM_OP_EVENT_ACK)
    {
        handle_event_ack(tm, payload, payload_len);
        return;
    }
    if ((opcode != (uint8_t)KJ_TM_OP_RESET_REQ) && !is_known_request_opcode(opcode))
    {
        return;
    }

    sig = make_req_sig(tid, opcode, payload, payload_len);
#if KJ_TM_CONFIG_ENABLE_DUP_REPLAY
    if (replay_matches(tm, &sig))
    {
        replay_send(tm);
        return;
    }
#endif

    /* 新请求：先清空旧重放缓存，再按原逻辑分发。 */
    replay_clear(tm);
    tm->cache_ctx_sig = sig;
    tm->cache_ctx_valid = 1u;
    tm->in_frame = 1u;

    if (opcode == (uint8_t)KJ_TM_OP_RESET_REQ)
    {
        handle_reset_req(tm, tid);
    }
    else if (tm->pending_state == (uint8_t)PENDING_STATE_ACTIVE)
    {
        (void)send_busy_rsp(tm, opcode, tid, payload, payload_len);
    }
    else if (tm->chan_active != 0u)
    {
        if (is_channel_request_opcode(opcode) && (tid == tm->chan_tid) &&
            (opcode != (uint8_t)KJ_TM_OP_CHANNEL_START_REQ))
        {
            dispatch_channel_request(tm, opcode, tid, payload, payload_len);
        }
        else
        {
            (void)send_busy_rsp(tm, opcode, tid, payload, payload_len);
        }
    }
    else
    {
        switch (opcode)
        {
            case KJ_TM_OP_GET_PROP_REQ:
                handle_get_prop_req(tm, tid, payload, payload_len);
                break;
            case KJ_TM_OP_SET_PROP_REQ:
                handle_set_prop_req(tm, tid, payload, payload_len);
                break;
            case KJ_TM_OP_INVOKE_ACTION_REQ:
                handle_action_req(tm, tid, payload, payload_len);
                break;
            default:
                dispatch_channel_request(tm, opcode, tid, payload, payload_len);
                break;
        }
    }

    tm->in_frame = 0u;
    tm->cache_ctx_valid = 0u;
}

kj_ret_t kj_tm_init(kj_tm_t *inst, const kj_tm_cfg_t *cfg)
{
    uint8_t i;
    uint8_t j;

    if ((inst == NULL) || (cfg == NULL))
    {
        return KJ_ERR_NULL;
    }
    if ((cfg->send == NULL) || ((cfg->service_count > 0u) && (cfg->services == NULL)))
    {
        return KJ_ERR_INVALID_PARAM;
    }

    memset(inst, 0, sizeof(*inst));
    inst->send_fn = cfg->send;
    inst->send_ctx = cfg->send_ctx;
    inst->services = cfg->services;
    inst->service_count = cfg->service_count;
    kj_tm_parser_init(&inst->parser);

    for (i = 0; i < inst->service_count; i++)
    {
        const kj_tm_service_t *srv = inst->services[i];
        if (srv == NULL)
        {
            continue;
        }
        for (j = 0; j < srv->prop_count; j++)
        {
            const kj_tm_prop_t *prop = srv->props[j];
            if ((prop != NULL) && (prop->data_type == (uint8_t)KJ_TM_DATA_TYPE_STRING) &&
                (prop->value != NULL))
            {
                uint16_t len = 0u;
                while ((len < prop->max_len) && (prop->value[len] != 0u))
                {
                    len++;
                }
                prop->value[prop->max_len] = (uint8_t)len;
            }
        }
    }
    return KJ_OK;
}

void kj_tm_deinit(kj_tm_t *inst)
{
    if (inst == NULL)
    {
        return;
    }
    kj_tm_link_reset(inst);
    inst->send_fn = NULL;
    inst->send_ctx = NULL;
    inst->services = NULL;
    inst->service_count = 0u;
}

void kj_tm_rx_reset(kj_tm_t *inst)
{
    if (inst == NULL)
    {
        return;
    }
    kj_tm_parser_init(&inst->parser);
}

void kj_tm_tx_done(kj_tm_t *inst, kj_ret_t result)
{
    if (inst == NULL)
    {
        return;
    }
    (void)result;
    if (inst->tx_in_send != 0u)
    {
        inst->tx_done_seen = 1u;
        return;
    }
    if (inst->tx_busy != 0u)
    {
        inst->tx_busy = 0u;
    }
}

bool kj_tm_tx_busy(const kj_tm_t *inst)
{
    return (inst != NULL) && (inst->tx_busy != 0u);
}

void kj_tm_link_reset(kj_tm_t *inst)
{
    if (inst == NULL)
    {
        return;
    }
    kj_tm_parser_init(&inst->parser);
    inst->tx_busy = 0u;
    inst->tx_in_send = 0u;
    inst->tx_done_seen = 0u;
    inst->io_ret = KJ_OK;
    inst->in_frame = 0u;
    inst->cache_ctx_valid = 0u;
    replay_clear(inst);
    pending_invalidate(inst);
    if (inst->chan_active != 0u)
    {
        channel_abort_local(inst, KJ_TM_ABORT_LINK_RESET);
    }
}

kj_ret_t kj_tm_feed_stream(kj_tm_t *inst, const uint8_t *data, uint16_t len,
                           uint16_t *consumed_out)
{
    uint16_t i;

    if (consumed_out != NULL)
    {
        *consumed_out = 0u;
    }
    if (inst == NULL)
    {
        return KJ_ERR_NULL;
    }
    if (inst->tx_busy != 0u)
    {
        return KJ_ERR_BUSY;
    }
    if (data == NULL)
    {
        return KJ_ERR_NULL;
    }

    for (i = 0; i < len; i++)
    {
        uint8_t was_busy = inst->tx_busy;

        inst->io_ret = KJ_OK;
        kj_tm_parser_feed(&inst->parser, &data[i], 1u, process_frame, inst);
        if (inst->io_ret != KJ_OK)
        {
            kj_ret_t ret = inst->io_ret;
            if (consumed_out != NULL)
            {
                *consumed_out = (uint16_t)(i + 1u);
            }
            return ret;
        }
        if ((was_busy == 0u) && (inst->tx_busy != 0u))
        {
            if (consumed_out != NULL)
            {
                *consumed_out = (uint16_t)(i + 1u);
                return KJ_OK;
            }
            if ((uint16_t)(i + 1u) >= len)
            {
                return KJ_OK;
            }
            return KJ_ERR_BUSY;
        }
    }
    if (consumed_out != NULL)
    {
        *consumed_out = len;
    }
    return KJ_OK;
}

kj_ret_t kj_tm_feed_bytes(kj_tm_t *inst, const uint8_t *data, uint16_t len)
{
    return kj_tm_feed_stream(inst, data, len, NULL);
}

void kj_tm_tick(kj_tm_t *inst, uint32_t now_ms)
{
    if (inst == NULL)
    {
        return;
    }
    inst->now_ms = now_ms;

#if KJ_TM_CONFIG_ENABLE_TIMEOUT
    if (inst->pending_state == (uint8_t)PENDING_STATE_ACTIVE)
    {
        if (((int32_t)(now_ms - inst->pending_deadline_ms) >= 0) &&
            (inst->tx_busy == 0u))
        {
            uint8_t op = inst->pending_op;
            uint8_t tid = inst->pending_tid;
            uint8_t siid = inst->pending_siid;
            uint8_t id = inst->pending_id;
            kj_ret_t ret = KJ_ERR_INTERNAL;

            inst->cache_ctx_sig = inst->pending_sig;
            inst->cache_ctx_valid = 1u;
            if (op == (uint8_t)KJ_TM_OP_SET_PROP_REQ)
            {
                ret = send_prop_set_rsp(inst, tid, KJ_TM_STATUS_TIMEOUT, siid, id);
            }
            else if (op == (uint8_t)KJ_TM_OP_GET_PROP_REQ)
            {
                ret = send_prop_get_rsp(inst, tid, KJ_TM_STATUS_TIMEOUT, siid, id, NULL);
            }
            else if (op == (uint8_t)KJ_TM_OP_INVOKE_ACTION_REQ)
            {
                ret = send_action_error_rsp(inst, tid, KJ_TM_STATUS_TIMEOUT, siid, id);
            }
            inst->cache_ctx_valid = 0u;
            if (ret == KJ_OK)
            {
                pending_invalidate(inst);
            }
        }
    }

    if ((inst->chan_active != 0u) &&
        ((now_ms - inst->chan_last_ms) >= KJ_TM_CONFIG_CHANNEL_TIMEOUT_MS))
    {
        channel_abort_local(inst, KJ_TM_ABORT_TIMEOUT);
    }
#endif
}

enum kj_tm_status_e kj_tm_prop_write_raw(kj_tm_t *tm, const kj_tm_prop_t *prop,
                                    uint8_t data_type, const uint8_t *data, uint16_t len,
                                    enum kj_tm_post_behavior_e behavior)
{
    kj_tm_value_view_t view;
    bool need_post = false;
    enum kj_tm_status_e status;

    if ((prop == NULL) || (tm == NULL))
    {
        return KJ_TM_STATUS_ERROR;
    }
    if (prop->data_type != data_type)
    {
        return KJ_TM_STATUS_TYPE_MISMATCH;
    }
    if ((len > 0u) && (data == NULL))
    {
        return KJ_TM_STATUS_LENGTH_ERROR;
    }
    if (prop_is_variable(prop))
    {
        if ((len > prop->max_len) || (len > (uint16_t)KJ_TM_CONFIG_PROP_VALUE_MAX))
        {
            return KJ_TM_STATUS_LENGTH_ERROR;
        }
    }
    else if (len != kj_tm_value_fixed_size(prop->data_type))
    {
        return KJ_TM_STATUS_LENGTH_ERROR;
    }
    view.data_type = data_type;
    view.len = len;
    view.data = data;
    if (kj_tm_value_validate(&view) != KJ_OK)
    {
        return KJ_TM_STATUS_VALUE_ERROR;
    }

    if ((behavior == KJ_TM_FORCE_POST) ||
        ((behavior == KJ_TM_FOLLOW_TRIGGER) &&
         (prop->post_trigger != (uint8_t)KJ_TM_POST_NEVER)))
    {
        if ((prop->permission & (uint8_t)KJ_TM_PERM_POST) == 0u)
        {
            return KJ_TM_STATUS_PERMISSION_DENIED;
        }
    }

    if ((behavior == KJ_TM_FORCE_POST) ||
        ((behavior == KJ_TM_FOLLOW_TRIGGER) &&
         (prop->post_trigger == (uint8_t)KJ_TM_POST_ON_EVERY_SET)))
    {
        need_post = true;
    }
    else if ((behavior == KJ_TM_FOLLOW_TRIGGER) &&
             (prop->post_trigger == (uint8_t)KJ_TM_POST_ON_CHANGE))
    {
        need_post = property_value_changed(prop, data, len);
    }

    status = store_property_value(prop, data, len);
    if (status != KJ_TM_STATUS_OK)
    {
        return status;
    }

    if (need_post)
    {
        if (prop->on_post != NULL)
        {
            need_post = prop->on_post(tm, prop, &view);
        }
        if (need_post)
        {
            (void)prop_notify_internal(tm, prop, data, len);
        }
    }
    return KJ_TM_STATUS_OK;
}

enum kj_tm_status_e kj_tm_prop_write_bool(kj_tm_t *tm, const kj_tm_prop_t *prop, bool val,
                                     enum kj_tm_post_behavior_e behavior)
{
    uint8_t raw = val ? 1u : 0u;
    return kj_tm_prop_write_raw(tm, prop, (uint8_t)KJ_TM_DATA_TYPE_BOOL, &raw, 1u, behavior);
}

enum kj_tm_status_e kj_tm_prop_write_int8(kj_tm_t *tm, const kj_tm_prop_t *prop, int8_t val,
                                     enum kj_tm_post_behavior_e behavior)
{
    return kj_tm_prop_write_raw(tm, prop, (uint8_t)KJ_TM_DATA_TYPE_INT8,
                                (const uint8_t *)&val, 1u, behavior);
}

enum kj_tm_status_e kj_tm_prop_write_uint8(kj_tm_t *tm, const kj_tm_prop_t *prop, uint8_t val,
                                      enum kj_tm_post_behavior_e behavior)
{
    return kj_tm_prop_write_raw(tm, prop, (uint8_t)KJ_TM_DATA_TYPE_UINT8,
                                (const uint8_t *)&val, 1u, behavior);
}

enum kj_tm_status_e kj_tm_prop_write_int16(kj_tm_t *tm, const kj_tm_prop_t *prop, int16_t val,
                                      enum kj_tm_post_behavior_e behavior)
{
    uint8_t buf[2];
    kj_tm_store_le16(buf, (uint16_t)val);
    return kj_tm_prop_write_raw(tm, prop, (uint8_t)KJ_TM_DATA_TYPE_INT16, buf, 2u, behavior);
}

enum kj_tm_status_e kj_tm_prop_write_uint16(kj_tm_t *tm, const kj_tm_prop_t *prop, uint16_t val,
                                       enum kj_tm_post_behavior_e behavior)
{
    uint8_t buf[2];
    kj_tm_store_le16(buf, val);
    return kj_tm_prop_write_raw(tm, prop, (uint8_t)KJ_TM_DATA_TYPE_UINT16, buf, 2u, behavior);
}

enum kj_tm_status_e kj_tm_prop_write_int32(kj_tm_t *tm, const kj_tm_prop_t *prop, int32_t val,
                                      enum kj_tm_post_behavior_e behavior)
{
    uint8_t buf[4];
    kj_tm_store_le32(buf, (uint32_t)val);
    return kj_tm_prop_write_raw(tm, prop, (uint8_t)KJ_TM_DATA_TYPE_INT32, buf, 4u, behavior);
}

enum kj_tm_status_e kj_tm_prop_write_uint32(kj_tm_t *tm, const kj_tm_prop_t *prop, uint32_t val,
                                       enum kj_tm_post_behavior_e behavior)
{
    uint8_t buf[4];
    kj_tm_store_le32(buf, val);
    return kj_tm_prop_write_raw(tm, prop, (uint8_t)KJ_TM_DATA_TYPE_UINT32, buf, 4u, behavior);
}

enum kj_tm_status_e kj_tm_prop_write_int64(kj_tm_t *tm, const kj_tm_prop_t *prop, int64_t val,
                                      enum kj_tm_post_behavior_e behavior)
{
    uint8_t buf[8];
    kj_tm_store_le64(buf, (uint64_t)val);
    return kj_tm_prop_write_raw(tm, prop, (uint8_t)KJ_TM_DATA_TYPE_INT64, buf, 8u, behavior);
}

enum kj_tm_status_e kj_tm_prop_write_uint64(kj_tm_t *tm, const kj_tm_prop_t *prop, uint64_t val,
                                       enum kj_tm_post_behavior_e behavior)
{
    uint8_t buf[8];
    kj_tm_store_le64(buf, val);
    return kj_tm_prop_write_raw(tm, prop, (uint8_t)KJ_TM_DATA_TYPE_UINT64, buf, 8u, behavior);
}

enum kj_tm_status_e kj_tm_prop_write_float(kj_tm_t *tm, const kj_tm_prop_t *prop, float val,
                                      enum kj_tm_post_behavior_e behavior)
{
    uint8_t buf[4];
    kj_tm_store_le_float(buf, val);
    return kj_tm_prop_write_raw(tm, prop, (uint8_t)KJ_TM_DATA_TYPE_FLOAT32, buf, 4u, behavior);
}

enum kj_tm_status_e kj_tm_prop_write_string(kj_tm_t *tm, const kj_tm_prop_t *prop, const char *str,
                                       uint16_t len, enum kj_tm_post_behavior_e behavior)
{
    return kj_tm_prop_write_raw(tm, prop, (uint8_t)KJ_TM_DATA_TYPE_STRING,
                                (const uint8_t *)str, len, behavior);
}

enum kj_tm_status_e kj_tm_prop_write_bytes(kj_tm_t *tm, const kj_tm_prop_t *prop,
                                      const uint8_t *data, uint16_t len,
                                      enum kj_tm_post_behavior_e behavior)
{
    return kj_tm_prop_write_raw(tm, prop, (uint8_t)KJ_TM_DATA_TYPE_BYTES, data, len, behavior);
}

enum kj_tm_status_e kj_tm_prop_read_raw(const kj_tm_prop_t *prop, uint8_t *out, uint16_t cap,
                                   uint16_t *len_out)
{
    uint16_t len;

    if ((prop == NULL) || (len_out == NULL))
    {
        return KJ_TM_STATUS_ERROR;
    }
    if (prop->value == NULL)
    {
        return KJ_TM_STATUS_ERROR;
    }
    if (!kj_tm_value_type_valid(prop->data_type))
    {
        return KJ_TM_STATUS_ERROR;
    }

    len = prop_value_len(prop);
    if (cap < len)
    {
        return KJ_TM_STATUS_LENGTH_ERROR;
    }
    if ((len > 0u) && (out == NULL))
    {
        return KJ_TM_STATUS_ERROR;
    }
    if (len > 0u)
    {
        memcpy(out, prop->value, len);
    }
    *len_out = len;
    return KJ_TM_STATUS_OK;
}

static enum kj_tm_status_e prop_read_fixed(const kj_tm_prop_t *prop, uint8_t expected_type,
                                      uint8_t *out, uint16_t expected_len)
{
    uint16_t len = 0u;
    enum kj_tm_status_e status;

    if ((prop == NULL) || (out == NULL))
    {
        return KJ_TM_STATUS_ERROR;
    }
    if (prop->data_type != expected_type)
    {
        return KJ_TM_STATUS_TYPE_MISMATCH;
    }
    status = kj_tm_prop_read_raw(prop, out, expected_len, &len);
    if (status != KJ_TM_STATUS_OK)
    {
        return status;
    }
    if (len != expected_len)
    {
        return KJ_TM_STATUS_LENGTH_ERROR;
    }
    return KJ_TM_STATUS_OK;
}

enum kj_tm_status_e kj_tm_prop_read_bool(const kj_tm_prop_t *prop, bool *out)
{
    uint8_t raw = 0u;
    enum kj_tm_status_e status;

    if (out == NULL)
    {
        return KJ_TM_STATUS_ERROR;
    }
    status = prop_read_fixed(prop, (uint8_t)KJ_TM_DATA_TYPE_BOOL, &raw, 1u);
    if (status == KJ_TM_STATUS_OK)
    {
        *out = (raw != 0u);
    }
    return status;
}

enum kj_tm_status_e kj_tm_prop_read_int8(const kj_tm_prop_t *prop, int8_t *out)
{
    if (out == NULL)
    {
        return KJ_TM_STATUS_ERROR;
    }
    return prop_read_fixed(prop, (uint8_t)KJ_TM_DATA_TYPE_INT8, (uint8_t *)out, 1u);
}

enum kj_tm_status_e kj_tm_prop_read_uint8(const kj_tm_prop_t *prop, uint8_t *out)
{
    if (out == NULL)
    {
        return KJ_TM_STATUS_ERROR;
    }
    return prop_read_fixed(prop, (uint8_t)KJ_TM_DATA_TYPE_UINT8, out, 1u);
}

enum kj_tm_status_e kj_tm_prop_read_int16(const kj_tm_prop_t *prop, int16_t *out)
{
    uint8_t buf[2];
    enum kj_tm_status_e status;

    if (out == NULL)
    {
        return KJ_TM_STATUS_ERROR;
    }
    status = prop_read_fixed(prop, (uint8_t)KJ_TM_DATA_TYPE_INT16, buf, 2u);
    if (status == KJ_TM_STATUS_OK)
    {
        *out = (int16_t)kj_tm_le16(buf);
    }
    return status;
}

enum kj_tm_status_e kj_tm_prop_read_uint16(const kj_tm_prop_t *prop, uint16_t *out)
{
    uint8_t buf[2];
    enum kj_tm_status_e status;

    if (out == NULL)
    {
        return KJ_TM_STATUS_ERROR;
    }
    status = prop_read_fixed(prop, (uint8_t)KJ_TM_DATA_TYPE_UINT16, buf, 2u);
    if (status == KJ_TM_STATUS_OK)
    {
        *out = kj_tm_le16(buf);
    }
    return status;
}

enum kj_tm_status_e kj_tm_prop_read_int32(const kj_tm_prop_t *prop, int32_t *out)
{
    uint8_t buf[4];
    enum kj_tm_status_e status;

    if (out == NULL)
    {
        return KJ_TM_STATUS_ERROR;
    }
    status = prop_read_fixed(prop, (uint8_t)KJ_TM_DATA_TYPE_INT32, buf, 4u);
    if (status == KJ_TM_STATUS_OK)
    {
        *out = (int32_t)kj_tm_le32(buf);
    }
    return status;
}

enum kj_tm_status_e kj_tm_prop_read_uint32(const kj_tm_prop_t *prop, uint32_t *out)
{
    uint8_t buf[4];
    enum kj_tm_status_e status;

    if (out == NULL)
    {
        return KJ_TM_STATUS_ERROR;
    }
    status = prop_read_fixed(prop, (uint8_t)KJ_TM_DATA_TYPE_UINT32, buf, 4u);
    if (status == KJ_TM_STATUS_OK)
    {
        *out = kj_tm_le32(buf);
    }
    return status;
}

enum kj_tm_status_e kj_tm_prop_read_int64(const kj_tm_prop_t *prop, int64_t *out)
{
    uint8_t buf[8];
    enum kj_tm_status_e status;

    if (out == NULL)
    {
        return KJ_TM_STATUS_ERROR;
    }
    status = prop_read_fixed(prop, (uint8_t)KJ_TM_DATA_TYPE_INT64, buf, 8u);
    if (status == KJ_TM_STATUS_OK)
    {
        *out = (int64_t)kj_tm_le64(buf);
    }
    return status;
}

enum kj_tm_status_e kj_tm_prop_read_uint64(const kj_tm_prop_t *prop, uint64_t *out)
{
    uint8_t buf[8];
    enum kj_tm_status_e status;

    if (out == NULL)
    {
        return KJ_TM_STATUS_ERROR;
    }
    status = prop_read_fixed(prop, (uint8_t)KJ_TM_DATA_TYPE_UINT64, buf, 8u);
    if (status == KJ_TM_STATUS_OK)
    {
        *out = kj_tm_le64(buf);
    }
    return status;
}

enum kj_tm_status_e kj_tm_prop_read_float(const kj_tm_prop_t *prop, float *out)
{
    uint8_t buf[4];
    enum kj_tm_status_e status;

    if (out == NULL)
    {
        return KJ_TM_STATUS_ERROR;
    }
    status = prop_read_fixed(prop, (uint8_t)KJ_TM_DATA_TYPE_FLOAT32, buf, 4u);
    if (status == KJ_TM_STATUS_OK)
    {
        *out = kj_tm_le_float(buf);
    }
    return status;
}

enum kj_tm_status_e kj_tm_prop_read_string(const kj_tm_prop_t *prop, char *out, uint16_t cap,
                                      uint16_t *len_out)
{
    uint16_t len = 0u;
    enum kj_tm_status_e status;

    if ((prop == NULL) || (prop->data_type != (uint8_t)KJ_TM_DATA_TYPE_STRING))
    {
        return KJ_TM_STATUS_TYPE_MISMATCH;
    }
    status = kj_tm_prop_read_raw(prop, (uint8_t *)out, cap, &len);
    if (status != KJ_TM_STATUS_OK)
    {
        return status;
    }
    if ((out != NULL) && (cap > len))
    {
        out[len] = '\0';
    }
    if (len_out != NULL)
    {
        *len_out = len;
    }
    return KJ_TM_STATUS_OK;
}

enum kj_tm_status_e kj_tm_prop_read_bytes(const kj_tm_prop_t *prop, uint8_t *out, uint16_t cap,
                                     uint16_t *len_out)
{
    enum kj_tm_status_e status;
    uint16_t len = 0u;

    if ((prop == NULL) || (prop->data_type != (uint8_t)KJ_TM_DATA_TYPE_BYTES))
    {
        return KJ_TM_STATUS_TYPE_MISMATCH;
    }
    status = kj_tm_prop_read_raw(prop, out, cap, &len);
    if (status == KJ_TM_STATUS_OK)
    {
        if (len_out != NULL)
        {
            *len_out = len;
        }
    }
    return status;
}

enum kj_tm_status_e kj_tm_prop_notify(kj_tm_t *tm, const kj_tm_prop_t *prop)
{
    kj_tm_value_view_t view;
#if KJ_TM_CONFIG_ENABLE_NOTIFY
    kj_ret_t ret;
#else
    (void)view;
#endif

    if ((tm == NULL) || (prop == NULL))
    {
        return KJ_TM_STATUS_ERROR;
    }
    if (tx_blocked(tm))
    {
        return KJ_TM_STATUS_BUSY;
    }
    if ((prop->permission & (uint8_t)KJ_TM_PERM_POST) == 0u)
    {
        return KJ_TM_STATUS_PERMISSION_DENIED;
    }
    if (prop->value == NULL)
    {
        return KJ_TM_STATUS_ERROR;
    }

    view.data_type = prop->data_type;
    view.len = prop_value_len(prop);
    view.data = prop->value;
    if (kj_tm_value_validate(&view) != KJ_OK)
    {
        return KJ_TM_STATUS_ERROR;
    }
    if (prop->on_post != NULL)
    {
        if (!prop->on_post(tm, prop, &view))
        {
            return KJ_TM_STATUS_OK;
        }
    }
#if KJ_TM_CONFIG_ENABLE_NOTIFY
    ret = prop_notify_internal(tm, prop, prop->value, view.len);
    if (ret == KJ_OK)
    {
        return KJ_TM_STATUS_OK;
    }
    return (ret == KJ_ERR_BUSY) ? KJ_TM_STATUS_BUSY : KJ_TM_STATUS_ERROR;
#else
    return KJ_TM_STATUS_NOT_SUPPORTED;
#endif
}

enum kj_tm_status_e kj_tm_event_notify(kj_tm_t *tm, const kj_tm_event_t *evt,
                                  const kj_tm_arg_view_t *args, uint8_t arg_count,
                                  uint32_t utc_s, uint8_t seq)
{
#if KJ_TM_CONFIG_ENABLE_NOTIFY
    uint8_t *payload;
    uint16_t entries_len = 0u;
    uint8_t i;

    if ((tm == NULL) || (evt == NULL))
    {
        return KJ_TM_STATUS_ERROR;
    }
    if (tx_blocked(tm))
    {
        return KJ_TM_STATUS_BUSY;
    }
    if (arg_count > (uint8_t)KJ_TM_CONFIG_MAX_ARGS)
    {
        return KJ_TM_STATUS_INVALID_ARGUMENT;
    }
    if ((arg_count > 0u) && (args == NULL))
    {
        return KJ_TM_STATUS_INVALID_ARGUMENT;
    }

    for (i = 0; i < arg_count; i++)
    {
        uint16_t entry_len;
        if (kj_tm_value_validate(&args[i].value) != KJ_OK)
        {
            return KJ_TM_STATUS_INVALID_ARGUMENT;
        }
        entry_len = (uint16_t)(3u + args[i].value.len);
        if (((uint32_t)entries_len + (uint32_t)entry_len) >
            (uint32_t)KJ_TM_CONFIG_ARGS_MAX_BYTES)
        {
            return KJ_TM_STATUS_LENGTH_ERROR;
        }
        entries_len = (uint16_t)(entries_len + entry_len);
    }
    if ((uint32_t)(8u + entries_len) > (uint32_t)KJ_TM_FRAME_CONTENT_MAX)
    {
        return KJ_TM_STATUS_LENGTH_ERROR;
    }

    payload = tx_payload_begin(tm, (uint8_t)KJ_TM_OP_EVENT_NOTIFY, 0u);
    kj_tm_store_le32(&payload[0], utc_s);
    payload[4] = seq;
    payload[5] = evt->siid;
    payload[6] = evt->eiid;
    payload[7] = arg_count;
    {
        uint16_t pos = 8u;
        for (i = 0; i < arg_count; i++)
        {
            payload[pos] = args[i].id;
            payload[pos + 1u] = args[i].value.data_type;
            payload[pos + 2u] = (uint8_t)args[i].value.len;
            if (args[i].value.len > 0u)
            {
                memcpy(&payload[pos + 3u], args[i].value.data, args[i].value.len);
            }
            pos = (uint16_t)(pos + 3u + args[i].value.len);
        }
    }
    return (tx_payload_end(tm, (uint16_t)(8u + entries_len)) == KJ_OK) ?
           KJ_TM_STATUS_OK : KJ_TM_STATUS_ERROR;
#else
    (void)tm;
    (void)evt;
    (void)args;
    (void)arg_count;
    (void)utc_s;
    (void)seq;
    return KJ_TM_STATUS_NOT_SUPPORTED;
#endif
}

static kj_tm_t *pending_validate(kj_tm_pending_t pending, uint8_t expected_op)
{
    kj_tm_t *tm = pending.inst;

    if (tm == NULL)
    {
        return NULL;
    }
    if (tm->pending_state != (uint8_t)PENDING_STATE_ACTIVE)
    {
        return NULL;
    }
    if ((pending.token == 0u) || (pending.token != tm->pending_token))
    {
        return NULL;
    }
    if (tm->pending_op != expected_op)
    {
        return NULL;
    }
    return tm;
}

kj_ret_t kj_tm_resp_prop_set(kj_tm_pending_t pending, enum kj_tm_status_e status)
{
    kj_tm_t *tm = pending_validate(pending, (uint8_t)KJ_TM_OP_SET_PROP_REQ);
    uint8_t tid;
    uint8_t siid;
    uint8_t piid;
    kj_ret_t ret;

    if (tm == NULL)
    {
        return KJ_ERR_INVALID_STATE;
    }
    if (tm->tx_busy != 0u)
    {
        return KJ_ERR_BUSY;
    }
    tid = tm->pending_tid;
    siid = tm->pending_siid;
    piid = tm->pending_id;
    tm->cache_ctx_sig = tm->pending_sig;
    tm->cache_ctx_valid = 1u;
    ret = send_prop_set_rsp(tm, tid, status, siid, piid);
    tm->cache_ctx_valid = 0u;
    if (ret == KJ_OK)
    {
        pending_invalidate(tm);
    }
    return ret;
}

kj_ret_t kj_tm_resp_prop_get(kj_tm_pending_t pending, enum kj_tm_status_e status,
                             const kj_tm_value_view_t *value)
{
    kj_tm_t *tm = pending_validate(pending, (uint8_t)KJ_TM_OP_GET_PROP_REQ);
    uint8_t tid;
    uint8_t siid;
    uint8_t piid;
    kj_ret_t ret;

    if (tm == NULL)
    {
        return KJ_ERR_INVALID_STATE;
    }
    if (tm->tx_busy != 0u)
    {
        return KJ_ERR_BUSY;
    }
    tid = tm->pending_tid;
    siid = tm->pending_siid;
    piid = tm->pending_id;
    if (status == KJ_TM_STATUS_OK)
    {
        if ((value == NULL) || (kj_tm_value_validate(value) != KJ_OK))
        {
            return KJ_ERR_INVALID_DATA;
        }
        if (kj_tm_value_encode(&tm->payload_buf[3],
                               (uint16_t)(KJ_TM_FRAME_CONTENT_MAX - 3u), value) == 0u)
        {
            return KJ_ERR_DATA_SIZE;
        }
    }
    tm->cache_ctx_sig = tm->pending_sig;
    tm->cache_ctx_valid = 1u;
    ret = send_prop_get_rsp(tm, tid, status, siid, piid, value);
    tm->cache_ctx_valid = 0u;
    if (ret == KJ_OK)
    {
        pending_invalidate(tm);
    }
    return ret;
}

kj_ret_t kj_tm_resp_action(kj_tm_pending_t pending, enum kj_tm_status_e status,
                           const kj_tm_arg_view_t *args, uint8_t arg_count)
{
    kj_tm_t *tm = pending_validate(pending, (uint8_t)KJ_TM_OP_INVOKE_ACTION_REQ);
    uint8_t tid;
    uint8_t siid;
    uint8_t aiid;
    uint16_t entries_len = 0u;
    uint16_t pos = 4u;
    uint8_t i;
    kj_ret_t ret;

    if (tm == NULL)
    {
        return KJ_ERR_INVALID_STATE;
    }
    if (tm->tx_busy != 0u)
    {
        return KJ_ERR_BUSY;
    }
    if (arg_count > (uint8_t)KJ_TM_CONFIG_MAX_ARGS)
    {
        return KJ_ERR_INVALID_PARAM;
    }
    if ((arg_count > 0u) && (args == NULL))
    {
        return KJ_ERR_NULL;
    }
    if (status == KJ_TM_STATUS_OK)
    {
        for (i = 0; i < arg_count; i++)
        {
            uint16_t entry_len;
            if (kj_tm_value_validate(&args[i].value) != KJ_OK)
            {
                return KJ_ERR_INVALID_DATA;
            }
            entry_len = (uint16_t)(3u + args[i].value.len);
            if (((uint32_t)entries_len + (uint32_t)entry_len) >
                (uint32_t)KJ_TM_CONFIG_ARGS_MAX_BYTES)
            {
                return KJ_ERR_DATA_SIZE;
            }
            entries_len = (uint16_t)(entries_len + entry_len);
        }
        if ((uint16_t)(4u + entries_len) > KJ_TM_FRAME_CONTENT_MAX)
        {
            return KJ_ERR_DATA_SIZE;
        }
    }

    tid = tm->pending_tid;
    siid = tm->pending_siid;
    aiid = tm->pending_id;
    tm->payload_buf[0] = (uint8_t)status;
    tm->payload_buf[1] = siid;
    tm->payload_buf[2] = aiid;
    tm->payload_buf[3] = (status == KJ_TM_STATUS_OK) ? arg_count : 0u;
    if (status == KJ_TM_STATUS_OK)
    {
        for (i = 0; i < arg_count; i++)
        {
            tm->payload_buf[pos] = args[i].id;
            tm->payload_buf[pos + 1u] = args[i].value.data_type;
            tm->payload_buf[pos + 2u] = (uint8_t)args[i].value.len;
            if (args[i].value.len > 0u)
            {
                memcpy(&tm->payload_buf[pos + 3u], args[i].value.data, args[i].value.len);
            }
            pos = (uint16_t)(pos + 3u + args[i].value.len);
        }
    }
    tm->cache_ctx_sig = tm->pending_sig;
    tm->cache_ctx_valid = 1u;
    ret = send_payload(tm, (uint8_t)KJ_TM_OP_INVOKE_ACTION_RSP, tid,
                       (status == KJ_TM_STATUS_OK) ? (uint16_t)(4u + entries_len) : 4u);
    tm->cache_ctx_valid = 0u;
    if (ret == KJ_OK)
    {
        pending_invalidate(tm);
    }
    return ret;
}
