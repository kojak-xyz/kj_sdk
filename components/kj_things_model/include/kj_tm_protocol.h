#ifndef KJ_TM_PROTOCOL_H
#define KJ_TM_PROTOCOL_H

#include <stdbool.h>
#include <stdint.h>

#include "kj_common.h"
#include "kj_tm_config.h"

#ifdef __cplusplus
extern "C"
{
#endif

/*
 * kj_things_model 线协议定义（v1）。
 *
 * 帧格式（字节流，多字节整数统一小端）：
 *   [sync 0xA5][ver][flags][len_lo][len_hi][opcode][tid][payload...][crc16_lo][crc16_hi]
 *
 * 各字段位置：
 *   0: sync
 *   1: ver（协议版本，当前 0x01；放在长度之前，未来版本可重新解释后续布局）
 *   2: flags（bit0 预留发起方位，v1 固定为 0；其余位保留）
 *   3..4: len（小端 16 位；值为 opcode+tid+payload 的字节数，范围 2..2+CONTENT_MAX）
 *   5: opcode
 *   6: tid
 *   7..: payload（最大 KJ_TM_FRAME_CONTENT_MAX 字节）
 *   7+payload_len: crc16 低字节；8+payload_len: crc16 高字节
 *
 * - crc16 为 CRC16-CCITT-FALSE（poly=0x1021, init=0xFFFF），覆盖 ver 到
 *   payload 末尾（即 sync 之后、CRC 之前的全部字节），结果小端存放
 * - 整帧最大字节数与 payload 上限由 KJ_TM_CONFIG_FRAME_MAX_SIZE /
 *   KJ_TM_CONFIG_FRAME_CONTENT_MAX 配置；P0 默认 128 / 112
 */

#define KJ_TM_FRAME_SYNC          0xA5u
#define KJ_TM_PROTOCOL_VERSION    0x01u
#define KJ_TM_FRAME_MAX_SIZE      (KJ_TM_CONFIG_FRAME_MAX_SIZE)
#define KJ_TM_FRAME_CONTENT_MAX   (KJ_TM_CONFIG_FRAME_CONTENT_MAX)

/* 帧内字段偏移。 */
#define KJ_TM_FRAME_OFF_SYNC      0u
#define KJ_TM_FRAME_OFF_VER       1u
#define KJ_TM_FRAME_OFF_FLAGS     2u
#define KJ_TM_FRAME_OFF_LEN_LO    3u
#define KJ_TM_FRAME_OFF_LEN_HI    4u
#define KJ_TM_FRAME_OFF_OPCODE    5u
#define KJ_TM_FRAME_OFF_TID       6u
#define KJ_TM_FRAME_OFF_PAYLOAD   7u

/* sync 之后、payload 之前固定头长度：ver(1)+flags(1)+len(2)+opcode(1)+tid(1)。 */
#define KJ_TM_FRAME_HEADER_SIZE   6u
/* 帧固定开销：sync(1)+固定头(6)+crc(2) = 9。 */
#define KJ_TM_FRAME_MIN_SIZE      9u
#define KJ_TM_FRAME_MAX_WIRE_SIZE (KJ_TM_FRAME_MIN_SIZE + KJ_TM_FRAME_CONTENT_MAX)

#define KJ_TM_FRAME_FLAG_INITIATOR 0x01u

#define KJ_TM_CHANNEL_DIR_UPLOAD   0u /* 请求方 -> 服务方 */
#define KJ_TM_CHANNEL_DIR_DOWNLOAD 1u /* 服务方 -> 请求方 */

#define KJ_TM_CHECKSUM_NONE 0u
#define KJ_TM_CHECKSUM_CRC32 1u

/* 访问能力位，不是授权/身份校验。 */
#define KJ_TM_PERM_READ  0x01u
#define KJ_TM_PERM_WRITE 0x02u
#define KJ_TM_PERM_POST  0x04u

enum kj_tm_opcode_e
{
    KJ_TM_OP_GET_PROP_REQ = 0x01u,
    KJ_TM_OP_GET_PROP_RSP = 0x02u,
    KJ_TM_OP_SET_PROP_REQ = 0x03u,
    KJ_TM_OP_SET_PROP_RSP = 0x04u,
    KJ_TM_OP_INVOKE_ACTION_REQ = 0x05u,
    KJ_TM_OP_INVOKE_ACTION_RSP = 0x06u,
    KJ_TM_OP_EVENT_NOTIFY = 0x07u,
    KJ_TM_OP_EVENT_ACK = 0x08u,
    KJ_TM_OP_PROP_NOTIFY = 0x09u,
    KJ_TM_OP_RESET_REQ = 0x0Au,
    KJ_TM_OP_RESET_RSP = 0x0Bu,

    KJ_TM_OP_CHANNEL_START_REQ = 0x10u,
    KJ_TM_OP_CHANNEL_START_RSP = 0x11u,
    KJ_TM_OP_CHANNEL_DATA_REQ = 0x12u,
    KJ_TM_OP_CHANNEL_DATA_RSP = 0x13u,
    KJ_TM_OP_CHANNEL_READ_REQ = 0x14u,
    KJ_TM_OP_CHANNEL_READ_RSP = 0x15u,
    KJ_TM_OP_CHANNEL_END_REQ = 0x16u,
    KJ_TM_OP_CHANNEL_END_RSP = 0x17u,
    KJ_TM_OP_CHANNEL_ABORT_REQ = 0x18u,
    KJ_TM_OP_CHANNEL_ABORT_RSP = 0x19u
};

enum kj_tm_status_e
{
    KJ_TM_STATUS_OK = 0x00u,
    KJ_TM_STATUS_ERROR = 0x01u,
    KJ_TM_STATUS_BUSY = 0x02u,
    KJ_TM_STATUS_INVALID_SERVICE = 0x03u,
    KJ_TM_STATUS_INVALID_ID = 0x04u,
    KJ_TM_STATUS_TYPE_MISMATCH = 0x05u,
    KJ_TM_STATUS_LENGTH_ERROR = 0x06u,
    KJ_TM_STATUS_PERMISSION_DENIED = 0x07u,
    KJ_TM_STATUS_VALUE_ERROR = 0x08u,
    KJ_TM_STATUS_UNSUPPORTED_VERSION = 0x09u,
    KJ_TM_STATUS_TIMEOUT = 0x0Au,
    KJ_TM_STATUS_ABORTED = 0x0Bu,
    KJ_TM_STATUS_NOT_SUPPORTED = 0x0Cu,
    KJ_TM_STATUS_INVALID_ARGUMENT = 0x0Du,
    KJ_TM_STATUS_INVALID_OFFSET = 0x0Eu,
    KJ_TM_STATUS_CHECKSUM_ERROR = 0x0Fu,
    KJ_TM_STATUS_STATE_ERROR = 0x10u
};

enum kj_tm_data_type_e
{
    KJ_TM_DATA_TYPE_NULL = 0x00u,
    KJ_TM_DATA_TYPE_BOOL = 0x01u,
    KJ_TM_DATA_TYPE_INT8 = 0x02u,
    KJ_TM_DATA_TYPE_UINT8 = 0x03u,
    KJ_TM_DATA_TYPE_INT16 = 0x04u,
    KJ_TM_DATA_TYPE_UINT16 = 0x05u,
    KJ_TM_DATA_TYPE_INT32 = 0x06u,
    KJ_TM_DATA_TYPE_UINT32 = 0x07u,
    KJ_TM_DATA_TYPE_INT64 = 0x08u,
    KJ_TM_DATA_TYPE_UINT64 = 0x09u,
    KJ_TM_DATA_TYPE_FLOAT32 = 0x0Au,
    KJ_TM_DATA_TYPE_STRING = 0x0Bu,
    KJ_TM_DATA_TYPE_BYTES = 0x0Cu
};

enum kj_tm_post_trigger_e
{
    KJ_TM_POST_NEVER = 0,
    KJ_TM_POST_ON_CHANGE = 1,
    KJ_TM_POST_ON_EVERY_SET = 2
};

enum kj_tm_post_behavior_e
{
    KJ_TM_NO_POST = 0,
    KJ_TM_FORCE_POST = 1,
    KJ_TM_FOLLOW_TRIGGER = 2
};

enum kj_tm_direction_e
{
    KJ_TM_DIRECTION_REQUEST = 0,
    KJ_TM_DIRECTION_RESPONSE = 1
};

enum kj_tm_abort_reason_e
{
    KJ_TM_ABORT_BY_REQUEST = 0,
    KJ_TM_ABORT_ERROR = 1,
    KJ_TM_ABORT_TIMEOUT = 2,
    KJ_TM_ABORT_LINK_RESET = 3
};

/* 属性/参数值的只读视图。data 指向线上字节序（小端）的原始字节。 */
typedef struct kj_tm_value_view
{
    uint8_t data_type;
    uint16_t len;
    const uint8_t *data;
} kj_tm_value_view_t;

/* 属性/参数值的可写视图，用于 on_get 回调填写输出值。 */
typedef struct kj_tm_value_buf
{
    uint8_t data_type;
    uint16_t cap;
    uint16_t len;
    uint8_t *data;
} kj_tm_value_buf_t;

typedef struct kj_tm_arg_view
{
    uint8_t id;
    kj_tm_value_view_t value;
} kj_tm_arg_view_t;

typedef struct kj_tm_args_view
{
    uint8_t count;
    kj_tm_arg_view_t items[KJ_TM_CONFIG_MAX_ARGS];
} kj_tm_args_view_t;

typedef struct kj_tm_args_builder
{
    uint8_t *buf;
    uint16_t cap;
    uint16_t len;
    uint8_t count;
} kj_tm_args_builder_t;

/* 解析完成后的帧视图；payload 指向解析器内部缓冲，只在回调期间有效。 */
typedef struct kj_tm_frame_view
{
    uint8_t version;
    uint8_t flags;
    uint16_t len; /* 线上 len 字段：opcode+tid+payload 字节数 */
    uint8_t opcode;
    uint8_t tid;
    const uint8_t *payload;
    uint16_t payload_len;
} kj_tm_frame_view_t;

typedef void (*kj_tm_frame_handler_fn_t)(void *ctx, const kj_tm_frame_view_t *frame);

typedef struct kj_tm_parser
{
    uint8_t state;
    uint8_t version;
    uint8_t flags;
    uint8_t opcode;
    uint8_t tid;
    uint16_t len;
    uint16_t payload_len;
    uint16_t pos;
    uint16_t crc;
    uint16_t expected_crc;
    /* 解析出的 payload，按需读取；回调期间有效。 */
    uint8_t payload[KJ_TM_FRAME_CONTENT_MAX];
} kj_tm_parser_t;

/* 小端读写助手。 */
static inline uint16_t kj_tm_le16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static inline uint32_t kj_tm_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline uint64_t kj_tm_le64(const uint8_t *p)
{
    return (uint64_t)kj_tm_le32(p) | ((uint64_t)kj_tm_le32(p + 4) << 32);
}

static inline float kj_tm_le_float(const uint8_t *p)
{
    union
    {
        uint32_t raw;
        float value;
    } cvt;

    cvt.raw = kj_tm_le32(p);
    return cvt.value;
}

static inline void kj_tm_store_le16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

static inline void kj_tm_store_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static inline void kj_tm_store_le64(uint8_t *p, uint64_t v)
{
    kj_tm_store_le32(p, (uint32_t)(v & 0xFFFFFFFFu));
    kj_tm_store_le32(p + 4, (uint32_t)(v >> 32));
}

static inline void kj_tm_store_le_float(uint8_t *p, float v)
{
    union
    {
        uint32_t raw;
        float value;
    } cvt;

    cvt.value = v;
    kj_tm_store_le32(p, cvt.raw);
}

/* 帧编解码与校验。 */
uint16_t kj_tm_crc16_ccitt(const uint8_t *data, uint16_t len);
uint32_t kj_tm_crc32_update(uint32_t crc, const uint8_t *data, uint16_t len);
uint32_t kj_tm_crc32_final(uint32_t crc);
uint32_t kj_tm_crc32(const uint8_t *data, uint16_t len);

uint16_t kj_tm_frame_encode(uint8_t *out, uint16_t out_cap, uint8_t opcode, uint8_t tid,
                            const uint8_t *payload, uint16_t payload_len);

void kj_tm_parser_init(kj_tm_parser_t *parser);
void kj_tm_parser_feed(kj_tm_parser_t *parser, const uint8_t *data, uint16_t len,
                       kj_tm_frame_handler_fn_t handler, void *ctx);

/* 值类型与编码。 */
bool kj_tm_value_type_valid(uint8_t data_type);
uint16_t kj_tm_value_fixed_size(uint8_t data_type);
kj_ret_t kj_tm_value_validate(const kj_tm_value_view_t *value);
kj_ret_t kj_tm_value_parse(const uint8_t **p, uint16_t *remaining, kj_tm_value_view_t *out);
uint16_t kj_tm_value_encode(uint8_t *out, uint16_t out_cap, const kj_tm_value_view_t *value);

/* 参数列表解析与构造。 */
kj_ret_t kj_tm_args_parse(const uint8_t *payload, uint16_t payload_len, kj_tm_args_view_t *out);
kj_ret_t kj_tm_args_builder_init(kj_tm_args_builder_t *builder, uint8_t *buf, uint16_t cap);
kj_ret_t kj_tm_args_builder_put_raw(kj_tm_args_builder_t *builder, uint8_t id, uint8_t data_type,
                                    const uint8_t *data, uint16_t len);
kj_ret_t kj_tm_args_builder_put_u8(kj_tm_args_builder_t *builder, uint8_t id, uint8_t val);
kj_ret_t kj_tm_args_builder_put_i8(kj_tm_args_builder_t *builder, uint8_t id, int8_t val);
kj_ret_t kj_tm_args_builder_put_u16(kj_tm_args_builder_t *builder, uint8_t id, uint16_t val);
kj_ret_t kj_tm_args_builder_put_i16(kj_tm_args_builder_t *builder, uint8_t id, int16_t val);
kj_ret_t kj_tm_args_builder_put_u32(kj_tm_args_builder_t *builder, uint8_t id, uint32_t val);
kj_ret_t kj_tm_args_builder_put_i32(kj_tm_args_builder_t *builder, uint8_t id, int32_t val);
kj_ret_t kj_tm_args_builder_put_u64(kj_tm_args_builder_t *builder, uint8_t id, uint64_t val);
kj_ret_t kj_tm_args_builder_put_i64(kj_tm_args_builder_t *builder, uint8_t id, int64_t val);
kj_ret_t kj_tm_args_builder_put_float(kj_tm_args_builder_t *builder, uint8_t id, float val);
kj_ret_t kj_tm_args_builder_put_bool(kj_tm_args_builder_t *builder, uint8_t id, bool val);
kj_ret_t kj_tm_args_builder_put_string(kj_tm_args_builder_t *builder, uint8_t id,
                                       const char *str, uint16_t len);
kj_ret_t kj_tm_args_builder_put_bytes(kj_tm_args_builder_t *builder, uint8_t id,
                                      const uint8_t *data, uint16_t len);

#ifdef __cplusplus
}
#endif

#endif /* KJ_TM_PROTOCOL_H */
