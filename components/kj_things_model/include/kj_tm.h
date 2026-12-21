#ifndef KJ_TM_H
#define KJ_TM_H

#include <stdbool.h>
#include <stdint.h>

#include "kj_common.h"
#include "kj_tm_protocol.h"

#ifdef __cplusplus
extern "C"
{
#endif

typedef struct kj_tm kj_tm_t;
typedef struct kj_tm_prop kj_tm_prop_t;
typedef struct kj_tm_action kj_tm_action_t;
typedef struct kj_tm_event kj_tm_event_t;
typedef struct kj_tm_channel kj_tm_channel_t;
typedef struct kj_tm_service kj_tm_service_t;

enum kj_tm_call_result_e
{
    KJ_TM_CALL_DONE = 0,
    KJ_TM_CALL_PENDING = 1
};

/*
 * 异步挂起句柄。业务在 hook 返回 KJ_TM_CALL_PENDING 时保存该值，
 * 完成时把它传给 kj_tm_resp_*() 接口。值拷贝即可，不要解引用内部成员。
 */
typedef struct kj_tm_pending
{
    kj_tm_t *inst;
    uint8_t token;
} kj_tm_pending_t;

typedef kj_ret_t (*kj_tm_send_fn_t)(void *ctx, const uint8_t *data, uint16_t len);

typedef enum kj_tm_call_result_e (*kj_tm_prop_set_fn_t)(kj_tm_t *tm, const kj_tm_prop_t *self,
                                                   const kj_tm_value_view_t *value,
                                                   enum kj_tm_status_e *status_out,
                                                   kj_tm_pending_t *pending_out);
typedef enum kj_tm_call_result_e (*kj_tm_prop_get_fn_t)(kj_tm_t *tm, const kj_tm_prop_t *self,
                                                   kj_tm_value_buf_t *value_out,
                                                   enum kj_tm_status_e *status_out,
                                                   kj_tm_pending_t *pending_out);
typedef bool (*kj_tm_prop_post_fn_t)(kj_tm_t *tm, const kj_tm_prop_t *self,
                                     const kj_tm_value_view_t *value);

struct kj_tm_prop
{
    uint8_t siid;
    uint8_t piid;
    uint8_t data_type;
    uint8_t max_len;
    uint8_t permission;
    uint8_t post_trigger;
    uint8_t reserved[2];
    uint8_t *value;
    kj_tm_prop_set_fn_t on_set;
    kj_tm_prop_get_fn_t on_get;
    kj_tm_prop_post_fn_t on_post;
    void *user_data;
};

typedef enum kj_tm_call_result_e (*kj_tm_action_fn_t)(kj_tm_t *tm, const kj_tm_action_t *self,
                                                 const kj_tm_args_view_t *args,
                                                 kj_tm_args_builder_t *args_out,
                                                 enum kj_tm_status_e *status_out,
                                                 kj_tm_pending_t *pending_out);

struct kj_tm_action
{
    uint8_t siid;
    uint8_t aiid;
    kj_tm_action_fn_t invoke;
    void *user_data;
};

typedef void (*kj_tm_event_ack_fn_t)(kj_tm_t *tm, const kj_tm_event_t *self,
                                     uint8_t seq, enum kj_tm_status_e status);

struct kj_tm_event
{
    uint8_t siid;
    uint8_t eiid;
    kj_tm_event_ack_fn_t on_ack;
    void *user_data;
};

typedef enum kj_tm_status_e (*kj_tm_channel_open_fn_t)(kj_tm_t *tm, const kj_tm_channel_t *self,
                                                  uint32_t total_size, uint8_t checksum_type);
typedef enum kj_tm_status_e (*kj_tm_channel_write_fn_t)(kj_tm_t *tm, const kj_tm_channel_t *self,
                                                   uint32_t offset, const uint8_t *data,
                                                   uint16_t len);
typedef enum kj_tm_status_e (*kj_tm_channel_read_fn_t)(kj_tm_t *tm, const kj_tm_channel_t *self,
                                                  uint32_t offset, uint8_t *out, uint16_t cap,
                                                  uint16_t *len_out);
typedef enum kj_tm_status_e (*kj_tm_channel_finish_fn_t)(kj_tm_t *tm, const kj_tm_channel_t *self);
typedef void (*kj_tm_channel_abort_fn_t)(kj_tm_t *tm, const kj_tm_channel_t *self,
                                         enum kj_tm_abort_reason_e reason);

struct kj_tm_channel
{
    uint8_t siid;
    uint8_t ciid;
    uint8_t direction;
    uint8_t checksum_type;
    uint32_t max_size;
    uint8_t format;
    uint8_t reserved[3];
    kj_tm_channel_open_fn_t on_open;
    kj_tm_channel_write_fn_t on_write;
    kj_tm_channel_read_fn_t on_read;
    kj_tm_channel_finish_fn_t on_finish;
    kj_tm_channel_abort_fn_t on_abort;
    void *user_data;
};

struct kj_tm_service
{
    uint8_t siid;
    uint8_t prop_count;
    uint8_t act_count;
    uint8_t evt_count;
    uint8_t chan_count;
    uint8_t reserved[3];
    const kj_tm_prop_t * const *props;
    const kj_tm_action_t * const *actions;
    const kj_tm_event_t * const *events;
    const kj_tm_channel_t * const *channels;
};

typedef struct kj_tm_cfg
{
    kj_tm_send_fn_t send;
    void *send_ctx;
    const kj_tm_service_t * const *services;
    uint8_t service_count;
} kj_tm_cfg_t;

/* 请求签名（内部用于重放缓存与挂起上下文关联）。 */
typedef struct kj_tm_req_sig
{
    uint8_t tid;
    uint8_t opcode;
    uint16_t payload_len;
    uint16_t payload_crc;
} kj_tm_req_sig_t;

/*
 * 运行时实例。调用方负责静态分配；组件内部不使用动态内存。
 * 除初始化配置外，其余字段为内部状态，业务不应直接访问。
 */
struct kj_tm
{
    kj_tm_send_fn_t send_fn;
    void *send_ctx;
    const kj_tm_service_t * const *services;
    uint8_t service_count;

    kj_tm_parser_t parser;
    uint8_t tx_buf[KJ_TM_FRAME_MAX_SIZE];
    uint8_t payload_buf[KJ_TM_FRAME_CONTENT_MAX];

    uint32_t now_ms;

    uint8_t pending_state;
    uint8_t pending_token;
    uint8_t pending_op;
    uint8_t pending_tid;
    uint8_t pending_siid;
    uint8_t pending_id;
    uint32_t pending_deadline_ms;
    kj_tm_req_sig_t pending_sig;

    uint8_t tx_busy;
    uint8_t tx_in_send;
    uint8_t tx_done_seen;
    uint8_t in_frame;
    uint8_t cache_ctx_valid;
    kj_ret_t io_ret;
    kj_tm_req_sig_t cache_ctx_sig;

#if KJ_TM_CONFIG_ENABLE_DUP_REPLAY
    uint8_t replay_valid;
    uint16_t replay_len;
    uint32_t replay_ms;
    kj_tm_req_sig_t replay_sig;
    uint8_t replay_frame[KJ_TM_CONFIG_DUP_REPLAY_MAX];
#endif

    uint8_t chan_active;
    uint8_t chan_tid;
    uint8_t chan_direction;
    uint8_t chan_checksum_type;
    const kj_tm_service_t *chan_srv;
    const kj_tm_channel_t *chan;
    uint32_t chan_total;
    uint32_t chan_offset;
    uint32_t chan_crc;
    uint32_t chan_expected_crc;
    uint32_t chan_last_ms;
};

/* 初始化与驱动。 */
kj_ret_t kj_tm_init(kj_tm_t *inst, const kj_tm_cfg_t *cfg);
void kj_tm_deinit(kj_tm_t *inst);
kj_ret_t kj_tm_feed_bytes(kj_tm_t *inst, const uint8_t *data, uint16_t len);
kj_ret_t kj_tm_feed_stream(kj_tm_t *inst, const uint8_t *data, uint16_t len,
                           uint16_t *consumed_out);
void kj_tm_tick(kj_tm_t *inst, uint32_t now_ms);
void kj_tm_link_reset(kj_tm_t *inst);
void kj_tm_rx_reset(kj_tm_t *inst);
/* 传输层发送完成后调用；同步传输可在 send 回调内发送完成后调用，异步传输在物理发送完成后调用。 */
void kj_tm_tx_done(kj_tm_t *inst, kj_ret_t result);
bool kj_tm_tx_busy(const kj_tm_t *inst);

const kj_tm_prop_t *kj_tm_find_prop(const kj_tm_t *inst, uint8_t siid, uint8_t piid);

/* 业务层属性读写 API。内部写入不受协议权限位限制。 */
enum kj_tm_status_e kj_tm_prop_write_raw(kj_tm_t *tm, const kj_tm_prop_t *prop,
                                    uint8_t data_type, const uint8_t *data, uint16_t len,
                                    enum kj_tm_post_behavior_e behavior);
enum kj_tm_status_e kj_tm_prop_write_bool(kj_tm_t *tm, const kj_tm_prop_t *prop, bool val,
                                     enum kj_tm_post_behavior_e behavior);
enum kj_tm_status_e kj_tm_prop_write_int8(kj_tm_t *tm, const kj_tm_prop_t *prop, int8_t val,
                                     enum kj_tm_post_behavior_e behavior);
enum kj_tm_status_e kj_tm_prop_write_uint8(kj_tm_t *tm, const kj_tm_prop_t *prop, uint8_t val,
                                      enum kj_tm_post_behavior_e behavior);
enum kj_tm_status_e kj_tm_prop_write_int16(kj_tm_t *tm, const kj_tm_prop_t *prop, int16_t val,
                                      enum kj_tm_post_behavior_e behavior);
enum kj_tm_status_e kj_tm_prop_write_uint16(kj_tm_t *tm, const kj_tm_prop_t *prop, uint16_t val,
                                       enum kj_tm_post_behavior_e behavior);
enum kj_tm_status_e kj_tm_prop_write_int32(kj_tm_t *tm, const kj_tm_prop_t *prop, int32_t val,
                                      enum kj_tm_post_behavior_e behavior);
enum kj_tm_status_e kj_tm_prop_write_uint32(kj_tm_t *tm, const kj_tm_prop_t *prop, uint32_t val,
                                       enum kj_tm_post_behavior_e behavior);
enum kj_tm_status_e kj_tm_prop_write_int64(kj_tm_t *tm, const kj_tm_prop_t *prop, int64_t val,
                                      enum kj_tm_post_behavior_e behavior);
enum kj_tm_status_e kj_tm_prop_write_uint64(kj_tm_t *tm, const kj_tm_prop_t *prop, uint64_t val,
                                       enum kj_tm_post_behavior_e behavior);
enum kj_tm_status_e kj_tm_prop_write_float(kj_tm_t *tm, const kj_tm_prop_t *prop, float val,
                                      enum kj_tm_post_behavior_e behavior);
enum kj_tm_status_e kj_tm_prop_write_string(kj_tm_t *tm, const kj_tm_prop_t *prop, const char *str,
                                       uint16_t len, enum kj_tm_post_behavior_e behavior);
enum kj_tm_status_e kj_tm_prop_write_bytes(kj_tm_t *tm, const kj_tm_prop_t *prop,
                                      const uint8_t *data, uint16_t len,
                                      enum kj_tm_post_behavior_e behavior);

enum kj_tm_status_e kj_tm_prop_read_raw(const kj_tm_prop_t *prop, uint8_t *out, uint16_t cap,
                                   uint16_t *len_out);
enum kj_tm_status_e kj_tm_prop_read_bool(const kj_tm_prop_t *prop, bool *out);
enum kj_tm_status_e kj_tm_prop_read_int8(const kj_tm_prop_t *prop, int8_t *out);
enum kj_tm_status_e kj_tm_prop_read_uint8(const kj_tm_prop_t *prop, uint8_t *out);
enum kj_tm_status_e kj_tm_prop_read_int16(const kj_tm_prop_t *prop, int16_t *out);
enum kj_tm_status_e kj_tm_prop_read_uint16(const kj_tm_prop_t *prop, uint16_t *out);
enum kj_tm_status_e kj_tm_prop_read_int32(const kj_tm_prop_t *prop, int32_t *out);
enum kj_tm_status_e kj_tm_prop_read_uint32(const kj_tm_prop_t *prop, uint32_t *out);
enum kj_tm_status_e kj_tm_prop_read_int64(const kj_tm_prop_t *prop, int64_t *out);
enum kj_tm_status_e kj_tm_prop_read_uint64(const kj_tm_prop_t *prop, uint64_t *out);
enum kj_tm_status_e kj_tm_prop_read_float(const kj_tm_prop_t *prop, float *out);
enum kj_tm_status_e kj_tm_prop_read_string(const kj_tm_prop_t *prop, char *out, uint16_t cap,
                                      uint16_t *len_out);
enum kj_tm_status_e kj_tm_prop_read_bytes(const kj_tm_prop_t *prop, uint8_t *out, uint16_t cap,
                                     uint16_t *len_out);

static inline void *kj_tm_prop_get_user_data(const kj_tm_prop_t *prop)
{
    return (prop != NULL) ? prop->user_data : NULL;
}

/* 设备主动通知。 */
enum kj_tm_status_e kj_tm_prop_notify(kj_tm_t *tm, const kj_tm_prop_t *prop);
enum kj_tm_status_e kj_tm_event_notify(kj_tm_t *tm, const kj_tm_event_t *evt,
                                  const kj_tm_arg_view_t *args, uint8_t arg_count,
                                  uint32_t utc_s, uint8_t seq);

/* 异步挂起响应用 API。pending 无效（重复调用/已超时/链路复位）返回错误。 */
kj_ret_t kj_tm_resp_prop_set(kj_tm_pending_t pending, enum kj_tm_status_e status);
kj_ret_t kj_tm_resp_prop_get(kj_tm_pending_t pending, enum kj_tm_status_e status,
                             const kj_tm_value_view_t *value);
kj_ret_t kj_tm_resp_action(kj_tm_pending_t pending, enum kj_tm_status_e status,
                           const kj_tm_arg_view_t *args, uint8_t arg_count);

/* -------------------------------------------------------------------------
 * 模型定义宏（用户手写，设备端与手机端由用户保证一致）
 * ------------------------------------------------------------------------- */

#define KJ_TM_PROP_ARRAY(name) static const kj_tm_prop_t * const name[] =
#define KJ_TM_ACTION_ARRAY(name) static const kj_tm_action_t * const name[] =
#define KJ_TM_EVENT_ARRAY(name) static const kj_tm_event_t * const name[] =
#define KJ_TM_CHANNEL_ARRAY(name) static const kj_tm_channel_t * const name[] =

#define KJ_TM_PROP_DECLARE(name) extern const kj_tm_prop_t name
#define KJ_TM_ACTION_DECLARE(name) extern const kj_tm_action_t name
#define KJ_TM_EVENT_DECLARE(name) extern const kj_tm_event_t name
#define KJ_TM_CHANNEL_DECLARE(name) extern const kj_tm_channel_t name
#define KJ_TM_SERVICE_DECLARE(name) extern const kj_tm_service_t name

#define KJ_TM_SERVICE_DEFINE(_siid, name, _props, _prop_count, _actions, _act_count, \
                             _events, _evt_count, _channels, _chan_count) \
    const kj_tm_service_t name = \
    { \
        .siid = (_siid), \
        .prop_count = (_prop_count), \
        .act_count = (_act_count), \
        .evt_count = (_evt_count), \
        .chan_count = (_chan_count), \
        .props = (_props), \
        .actions = (_actions), \
        .events = (_events), \
        .channels = (_channels), \
    }

#define KJ_TM_ACTION_DEFINE(_siid, _aiid, name, fn, _user_data) \
    const kj_tm_action_t name = \
    { \
        .siid = (_siid), \
        .aiid = (_aiid), \
        .invoke = (fn), \
        .user_data = (void *)(_user_data), \
    }

#define KJ_TM_EVENT_DEFINE(_siid, _eiid, name, ack_fn, _user_data) \
    const kj_tm_event_t name = \
    { \
        .siid = (_siid), \
        .eiid = (_eiid), \
        .on_ack = (ack_fn), \
        .user_data = (void *)(_user_data), \
    }

#define KJ_TM_CHANNEL_DEFINE(_siid, _ciid, _dir, _checksum, _max_size, _format, name, \
                             open_fn, write_fn, read_fn, finish_fn, abort_fn, _user_data) \
    const kj_tm_channel_t name = \
    { \
        .siid = (_siid), \
        .ciid = (_ciid), \
        .direction = (_dir), \
        .checksum_type = (_checksum), \
        .max_size = (_max_size), \
        .format = (_format), \
        .on_open = (open_fn), \
        .on_write = (write_fn), \
        .on_read = (read_fn), \
        .on_finish = (finish_fn), \
        .on_abort = (abort_fn), \
        .user_data = (void *)(_user_data), \
    }

#define KJ_TM_PROP_TRIGGER_VALID(_perm, _trigger) \
    (((_trigger) == (uint8_t)KJ_TM_POST_NEVER) || \
     (((_perm) & (uint8_t)KJ_TM_PERM_POST) != 0u))

#define KJ_TM_PROP_COMMON_FIELDS(_siid, _piid, _type, _max_len, _value_ptr, \
                                 _on_set, _on_get, _on_post, _perm, _trigger, _user_data) \
    .siid = (_siid), \
    .piid = (_piid), \
    .data_type = (_type), \
    .max_len = (_max_len), \
    .permission = (_perm), \
    .post_trigger = (_trigger), \
    .value = (_value_ptr), \
    .on_set = (_on_set), \
    .on_get = (_on_get), \
    .on_post = (_on_post), \
    .user_data = (void *)(_user_data)

#define KJ_TM_PROP_DEFINE_BOOL(_siid, _piid, name, _init, _on_set, _on_get, _on_post, \
                               _perm, _trigger, _user_data) \
    static bool m_kj_tm_prop_val_##name = (_init); \
    KJ_STATIC_ASSERT(KJ_TM_PROP_TRIGGER_VALID(_perm, _trigger)); \
    const kj_tm_prop_t name = \
    { \
        KJ_TM_PROP_COMMON_FIELDS(_siid, _piid, KJ_TM_DATA_TYPE_BOOL, 1u, \
                                 (uint8_t *)&m_kj_tm_prop_val_##name, \
                                 _on_set, _on_get, _on_post, _perm, _trigger, _user_data), \
    }

#define KJ_TM_PROP_DEFINE_SCALAR(type_enum, ctype, _siid, _piid, name, _init, \
                                 _on_set, _on_get, _on_post, _perm, _trigger, _user_data) \
    static ctype m_kj_tm_prop_val_##name = (_init); \
    KJ_STATIC_ASSERT(KJ_TM_PROP_TRIGGER_VALID(_perm, _trigger)); \
    const kj_tm_prop_t name = \
    { \
        KJ_TM_PROP_COMMON_FIELDS(_siid, _piid, (type_enum), (uint8_t)sizeof(ctype), \
                                 (uint8_t *)&m_kj_tm_prop_val_##name, \
                                 _on_set, _on_get, _on_post, _perm, _trigger, _user_data), \
    }

#define KJ_TM_PROP_DEFINE_INT8(_siid, _piid, name, _init, a, b, c, d, e, f) \
    KJ_TM_PROP_DEFINE_SCALAR(KJ_TM_DATA_TYPE_INT8, int8_t, _siid, _piid, name, _init, a, b, c, d, e, f)
#define KJ_TM_PROP_DEFINE_UINT8(_siid, _piid, name, _init, a, b, c, d, e, f) \
    KJ_TM_PROP_DEFINE_SCALAR(KJ_TM_DATA_TYPE_UINT8, uint8_t, _siid, _piid, name, _init, a, b, c, d, e, f)
#define KJ_TM_PROP_DEFINE_INT16(_siid, _piid, name, _init, a, b, c, d, e, f) \
    KJ_TM_PROP_DEFINE_SCALAR(KJ_TM_DATA_TYPE_INT16, int16_t, _siid, _piid, name, _init, a, b, c, d, e, f)
#define KJ_TM_PROP_DEFINE_UINT16(_siid, _piid, name, _init, a, b, c, d, e, f) \
    KJ_TM_PROP_DEFINE_SCALAR(KJ_TM_DATA_TYPE_UINT16, uint16_t, _siid, _piid, name, _init, a, b, c, d, e, f)
#define KJ_TM_PROP_DEFINE_INT32(_siid, _piid, name, _init, a, b, c, d, e, f) \
    KJ_TM_PROP_DEFINE_SCALAR(KJ_TM_DATA_TYPE_INT32, int32_t, _siid, _piid, name, _init, a, b, c, d, e, f)
#define KJ_TM_PROP_DEFINE_UINT32(_siid, _piid, name, _init, a, b, c, d, e, f) \
    KJ_TM_PROP_DEFINE_SCALAR(KJ_TM_DATA_TYPE_UINT32, uint32_t, _siid, _piid, name, _init, a, b, c, d, e, f)
#define KJ_TM_PROP_DEFINE_INT64(_siid, _piid, name, _init, a, b, c, d, e, f) \
    KJ_TM_PROP_DEFINE_SCALAR(KJ_TM_DATA_TYPE_INT64, int64_t, _siid, _piid, name, _init, a, b, c, d, e, f)
#define KJ_TM_PROP_DEFINE_UINT64(_siid, _piid, name, _init, a, b, c, d, e, f) \
    KJ_TM_PROP_DEFINE_SCALAR(KJ_TM_DATA_TYPE_UINT64, uint64_t, _siid, _piid, name, _init, a, b, c, d, e, f)
#define KJ_TM_PROP_DEFINE_FLOAT32(_siid, _piid, name, _init, a, b, c, d, e, f) \
    KJ_TM_PROP_DEFINE_SCALAR(KJ_TM_DATA_TYPE_FLOAT32, float, _siid, _piid, name, _init, a, b, c, d, e, f)

#define KJ_TM_PROP_DEFINE_STRING(_siid, _piid, name, _init, _max_len, \
                                 _on_set, _on_get, _on_post, _perm, _trigger, _user_data) \
    static char m_kj_tm_prop_val_##name[(_max_len) + 1u] = (_init); \
    KJ_STATIC_ASSERT(((_max_len) <= KJ_TM_CONFIG_PROP_VALUE_MAX) && \
                     ((sizeof(_init) - 1u) <= (_max_len)) && \
                     KJ_TM_PROP_TRIGGER_VALID(_perm, _trigger)); \
    const kj_tm_prop_t name = \
    { \
        KJ_TM_PROP_COMMON_FIELDS(_siid, _piid, KJ_TM_DATA_TYPE_STRING, (_max_len), \
                                 (uint8_t *)m_kj_tm_prop_val_##name, \
                                 _on_set, _on_get, _on_post, _perm, _trigger, _user_data), \
    }

#define KJ_TM_PROP_DEFINE_BYTES(_siid, _piid, name, _max_len, \
                                _on_set, _on_get, _on_post, _perm, _trigger, _user_data) \
    static uint8_t m_kj_tm_prop_val_##name[(_max_len) + 1u]; \
    KJ_STATIC_ASSERT(((_max_len) <= KJ_TM_CONFIG_PROP_VALUE_MAX) && \
                     KJ_TM_PROP_TRIGGER_VALID(_perm, _trigger)); \
    const kj_tm_prop_t name = \
    { \
        KJ_TM_PROP_COMMON_FIELDS(_siid, _piid, KJ_TM_DATA_TYPE_BYTES, (_max_len), \
                                 m_kj_tm_prop_val_##name, \
                                 _on_set, _on_get, _on_post, _perm, _trigger, _user_data), \
    }

#ifdef __cplusplus
}
#endif

#endif /* KJ_TM_H */
