#include "kj_tm_protocol.h"

#include <stddef.h>
#include <string.h>

enum
{
    PARSER_STATE_SYNC = 0,
    PARSER_STATE_VER = 1,
    PARSER_STATE_FLAGS = 2,
    PARSER_STATE_LEN_LO = 3,
    PARSER_STATE_LEN_HI = 4,
    PARSER_STATE_OPCODE = 5,
    PARSER_STATE_TID = 6,
    PARSER_STATE_PAYLOAD = 7,
    PARSER_STATE_CRC_LO = 8,
    PARSER_STATE_CRC_HI = 9
};

static uint16_t crc16_update(uint16_t crc, const uint8_t *data, uint16_t len)
{
    uint16_t i;
    uint8_t bit;

    for (i = 0; i < len; i++)
    {
        crc ^= (uint16_t)((uint16_t)data[i] << 8);
        for (bit = 0; bit < 8u; bit++)
        {
            if ((crc & 0x8000u) != 0u)
            {
                crc = (uint16_t)((uint16_t)(crc << 1) ^ 0x1021u);
            }
            else
            {
                crc = (uint16_t)(crc << 1);
            }
        }
    }
    return crc;
}

uint16_t kj_tm_crc16_ccitt(const uint8_t *data, uint16_t len)
{
    return crc16_update(0xFFFFu, data, len);
}

uint32_t kj_tm_crc32_update(uint32_t crc, const uint8_t *data, uint16_t len)
{
    uint16_t i;
    uint8_t bit;

    for (i = 0; i < len; i++)
    {
        crc ^= (uint32_t)data[i];
        for (bit = 0; bit < 8u; bit++)
        {
            if ((crc & 0x00000001u) != 0u)
            {
                crc = (crc >> 1) ^ 0xEDB88320u;
            }
            else
            {
                crc >>= 1;
            }
        }
    }
    return crc;
}

uint32_t kj_tm_crc32_final(uint32_t crc)
{
    return crc ^ 0xFFFFFFFFu;
}

uint32_t kj_tm_crc32(const uint8_t *data, uint16_t len)
{
    return kj_tm_crc32_final(kj_tm_crc32_update(0xFFFFFFFFu, data, len));
}

uint16_t kj_tm_frame_encode(uint8_t *out, uint16_t out_cap, uint8_t opcode, uint8_t tid,
                            const uint8_t *payload, uint16_t payload_len)
{
    uint16_t len_field;
    uint16_t crc;
    uint16_t total;

    if ((out == NULL) || (payload_len > KJ_TM_FRAME_CONTENT_MAX))
    {
        return 0u;
    }
    if ((payload_len > 0u) && (payload == NULL))
    {
        return 0u;
    }

    total = (uint16_t)(KJ_TM_FRAME_MIN_SIZE + payload_len);
    if (out_cap < total)
    {
        return 0u;
    }

    len_field = (uint16_t)(2u + payload_len);

    out[KJ_TM_FRAME_OFF_SYNC] = (uint8_t)KJ_TM_FRAME_SYNC;
    out[KJ_TM_FRAME_OFF_VER] = (uint8_t)KJ_TM_PROTOCOL_VERSION;
    out[KJ_TM_FRAME_OFF_FLAGS] = 0u;
    out[KJ_TM_FRAME_OFF_LEN_LO] = (uint8_t)(len_field & 0xFFu);
    out[KJ_TM_FRAME_OFF_LEN_HI] = (uint8_t)((len_field >> 8) & 0xFFu);
    out[KJ_TM_FRAME_OFF_OPCODE] = opcode;
    out[KJ_TM_FRAME_OFF_TID] = tid;
    if (payload_len > 0u)
    {
        memcpy(&out[KJ_TM_FRAME_OFF_PAYLOAD], payload, payload_len);
    }

    crc = kj_tm_crc16_ccitt(&out[KJ_TM_FRAME_OFF_VER],
                            (uint16_t)(KJ_TM_FRAME_HEADER_SIZE + payload_len));
    out[KJ_TM_FRAME_OFF_PAYLOAD + payload_len] = (uint8_t)(crc & 0xFFu);
    out[KJ_TM_FRAME_OFF_PAYLOAD + payload_len + 1u] = (uint8_t)((crc >> 8) & 0xFFu);

    return total;
}

void kj_tm_parser_init(kj_tm_parser_t *parser)
{
    if (parser == NULL)
    {
        return;
    }

    memset(parser, 0, sizeof(*parser));
    parser->state = (uint8_t)PARSER_STATE_SYNC;
}

static void parser_recover(kj_tm_parser_t *parser, uint8_t byte)
{
    parser->state = (byte == (uint8_t)KJ_TM_FRAME_SYNC) ?
                    (uint8_t)PARSER_STATE_VER :
                    (uint8_t)PARSER_STATE_SYNC;
}

void kj_tm_parser_feed(kj_tm_parser_t *parser, const uint8_t *data, uint16_t len,
                       kj_tm_frame_handler_fn_t handler, void *ctx)
{
    uint16_t i;
    uint8_t b;

    if ((parser == NULL) || (data == NULL))
    {
        return;
    }

    for (i = 0; i < len; i++)
    {
        b = data[i];
        switch (parser->state)
        {
            case PARSER_STATE_SYNC:
                if (b == (uint8_t)KJ_TM_FRAME_SYNC)
                {
                    parser->state = (uint8_t)PARSER_STATE_VER;
                }
                break;

            case PARSER_STATE_VER:
                if (b != (uint8_t)KJ_TM_PROTOCOL_VERSION)
                {
                    parser_recover(parser, b);
                    break;
                }
                parser->version = b;
                parser->crc = crc16_update(0xFFFFu, &b, 1u);
                parser->state = (uint8_t)PARSER_STATE_FLAGS;
                break;

            case PARSER_STATE_FLAGS:
                if ((b & (uint8_t)(~KJ_TM_FRAME_FLAG_INITIATOR)) != 0u)
                {
                    parser_recover(parser, b);
                    break;
                }
                parser->flags = b;
                parser->crc = crc16_update(parser->crc, &b, 1u);
                parser->state = (uint8_t)PARSER_STATE_LEN_LO;
                break;

            case PARSER_STATE_LEN_LO:
                parser->len = (uint16_t)b;
                parser->crc = crc16_update(parser->crc, &b, 1u);
                parser->state = (uint8_t)PARSER_STATE_LEN_HI;
                break;

            case PARSER_STATE_LEN_HI:
                parser->len = (uint16_t)(parser->len | ((uint16_t)b << 8));
                parser->crc = crc16_update(parser->crc, &b, 1u);
                if ((parser->len < 2u) ||
                    (parser->len > (uint16_t)(2u + KJ_TM_FRAME_CONTENT_MAX)))
                {
                    parser_recover(parser, b);
                    break;
                }
                parser->state = (uint8_t)PARSER_STATE_OPCODE;
                break;

            case PARSER_STATE_OPCODE:
                parser->opcode = b;
                parser->crc = crc16_update(parser->crc, &b, 1u);
                parser->state = (uint8_t)PARSER_STATE_TID;
                break;

            case PARSER_STATE_TID:
                parser->tid = b;
                parser->crc = crc16_update(parser->crc, &b, 1u);
                parser->payload_len = (uint16_t)(parser->len - 2u);
                parser->pos = 0u;
                if (parser->payload_len == 0u)
                {
                    parser->state = (uint8_t)PARSER_STATE_CRC_LO;
                }
                else
                {
                    parser->state = (uint8_t)PARSER_STATE_PAYLOAD;
                }
                break;

            case PARSER_STATE_PAYLOAD:
                parser->payload[parser->pos] = b;
                parser->pos++;
                parser->crc = crc16_update(parser->crc, &b, 1u);
                if (parser->pos >= parser->payload_len)
                {
                    parser->state = (uint8_t)PARSER_STATE_CRC_LO;
                }
                break;

            case PARSER_STATE_CRC_LO:
                parser->expected_crc = b;
                parser->state = (uint8_t)PARSER_STATE_CRC_HI;
                break;

            case PARSER_STATE_CRC_HI:
            {
                uint16_t got = (uint16_t)((uint16_t)b << 8) | parser->expected_crc;
                if (got == parser->crc)
                {
                    if (handler != NULL)
                    {
                        kj_tm_frame_view_t view;
                        view.version = parser->version;
                        view.flags = parser->flags;
                        view.len = parser->len;
                        view.opcode = parser->opcode;
                        view.tid = parser->tid;
                        view.payload = parser->payload;
                        view.payload_len = parser->payload_len;
                        handler(ctx, &view);
                    }
                }
            }
                parser->state = (uint8_t)PARSER_STATE_SYNC;
                break;

            default:
                parser->state = (uint8_t)PARSER_STATE_SYNC;
                break;
        }
    }
}

bool kj_tm_value_type_valid(uint8_t data_type)
{
    return (data_type >= (uint8_t)KJ_TM_DATA_TYPE_BOOL) &&
           (data_type <= (uint8_t)KJ_TM_DATA_TYPE_BYTES);
}

uint16_t kj_tm_value_fixed_size(uint8_t data_type)
{
    switch (data_type)
    {
        case KJ_TM_DATA_TYPE_BOOL:
        case KJ_TM_DATA_TYPE_INT8:
        case KJ_TM_DATA_TYPE_UINT8:
            return 1u;
        case KJ_TM_DATA_TYPE_INT16:
        case KJ_TM_DATA_TYPE_UINT16:
            return 2u;
        case KJ_TM_DATA_TYPE_INT32:
        case KJ_TM_DATA_TYPE_UINT32:
        case KJ_TM_DATA_TYPE_FLOAT32:
            return 4u;
        case KJ_TM_DATA_TYPE_INT64:
        case KJ_TM_DATA_TYPE_UINT64:
            return 8u;
        default:
            return 0u;
    }
}

kj_ret_t kj_tm_value_validate(const kj_tm_value_view_t *value)
{
    uint16_t fixed;

    if (value == NULL)
    {
        return KJ_ERR_NULL;
    }
    if (!kj_tm_value_type_valid(value->data_type))
    {
        return KJ_ERR_INVALID_DATA;
    }

    fixed = kj_tm_value_fixed_size(value->data_type);
    if (fixed != 0u)
    {
        if (value->len != fixed)
        {
            return KJ_ERR_INVALID_LENGTH;
        }
    }
    else
    {
        if (value->len > (uint16_t)KJ_TM_CONFIG_PROP_VALUE_MAX)
        {
            return KJ_ERR_DATA_SIZE;
        }
    }
    if ((value->len > 0u) && (value->data == NULL))
    {
        return KJ_ERR_NULL;
    }
    return KJ_OK;
}

kj_ret_t kj_tm_value_parse(const uint8_t **p, uint16_t *remaining, kj_tm_value_view_t *out)
{
    uint8_t data_type;
    uint8_t len;
    const uint8_t *cur;

    if ((p == NULL) || (remaining == NULL) || (out == NULL) || (*p == NULL))
    {
        return KJ_ERR_NULL;
    }
    if (*remaining < 2u)
    {
        return KJ_ERR_INVALID_LENGTH;
    }

    cur = *p;
    data_type = cur[0];
    len = cur[1];
    if (!kj_tm_value_type_valid(data_type))
    {
        return KJ_ERR_INVALID_DATA;
    }
    if (*remaining < (uint16_t)(2u + (uint16_t)len))
    {
        return KJ_ERR_INVALID_LENGTH;
    }

    out->data_type = data_type;
    out->len = (uint16_t)len;
    out->data = (len > 0u) ? &cur[2] : NULL;

    {
        kj_ret_t ret = kj_tm_value_validate(out);
        if (ret != KJ_OK)
        {
            return ret;
        }
    }

    *p = &cur[2u + (uint16_t)len];
    *remaining = (uint16_t)(*remaining - (uint16_t)(2u + (uint16_t)len));
    return KJ_OK;
}

uint16_t kj_tm_value_encode(uint8_t *out, uint16_t out_cap, const kj_tm_value_view_t *value)
{
    uint16_t total;

    if ((out == NULL) || (value == NULL))
    {
        return 0u;
    }
    if (kj_tm_value_validate(value) != KJ_OK)
    {
        return 0u;
    }
    if (value->len > 255u)
    {
        return 0u;
    }

    total = (uint16_t)(2u + value->len);
    if (out_cap < total)
    {
        return 0u;
    }

    out[0] = value->data_type;
    out[1] = (uint8_t)value->len;
    if (value->len > 0u)
    {
        memcpy(&out[2], value->data, value->len);
    }
    return total;
}

kj_ret_t kj_tm_args_parse(const uint8_t *payload, uint16_t payload_len, kj_tm_args_view_t *out)
{
    uint8_t count;
    uint8_t i;
    const uint8_t *p;
    uint16_t remaining;
    uint16_t total_entries = 0u;

    if ((payload == NULL) || (out == NULL))
    {
        return KJ_ERR_NULL;
    }
    if (payload_len < 1u)
    {
        return KJ_ERR_INVALID_LENGTH;
    }

    count = payload[0];
    if (count > (uint8_t)KJ_TM_CONFIG_MAX_ARGS)
    {
        return KJ_ERR_INVALID_DATA;
    }

    memset(out, 0, sizeof(*out));
    out->count = count;
    p = &payload[1];
    remaining = (uint16_t)(payload_len - 1u);

    for (i = 0; i < count; i++)
    {
        uint8_t id;
        kj_ret_t ret;
        uint16_t before = remaining;

        if (remaining < 1u)
        {
            return KJ_ERR_INVALID_LENGTH;
        }
        id = *p;
        p++;
        remaining--;

        ret = kj_tm_value_parse(&p, &remaining, &out->items[i].value);
        if (ret != KJ_OK)
        {
            return ret;
        }
        out->items[i].id = id;
        total_entries = (uint16_t)(total_entries + (uint16_t)(before - remaining));
        if (total_entries > (uint16_t)KJ_TM_CONFIG_ARGS_MAX_BYTES)
        {
            return KJ_ERR_DATA_SIZE;
        }
    }

    if (remaining != 0u)
    {
        return KJ_ERR_INVALID_LENGTH;
    }
    return KJ_OK;
}

kj_ret_t kj_tm_args_builder_init(kj_tm_args_builder_t *builder, uint8_t *buf, uint16_t cap)
{
    if ((builder == NULL) || (buf == NULL))
    {
        return KJ_ERR_NULL;
    }

    memset(builder, 0, sizeof(*builder));
    builder->buf = buf;
    builder->cap = (cap > (uint16_t)KJ_TM_CONFIG_ARGS_MAX_BYTES) ?
                   (uint16_t)KJ_TM_CONFIG_ARGS_MAX_BYTES : cap;
    return KJ_OK;
}

kj_ret_t kj_tm_args_builder_put_raw(kj_tm_args_builder_t *builder, uint8_t id, uint8_t data_type,
                                    const uint8_t *data, uint16_t len)
{
    kj_tm_value_view_t value;
    uint16_t entry_len;

    if (builder == NULL)
    {
        return KJ_ERR_NULL;
    }
    if (builder->buf == NULL)
    {
        return KJ_ERR_INVALID_STATE;
    }
    if (builder->count >= (uint8_t)KJ_TM_CONFIG_MAX_ARGS)
    {
        return KJ_ERR_DATA_SIZE;
    }

    value.data_type = data_type;
    value.len = len;
    value.data = data;
    KJ_RETURN_ON_FAIL(kj_tm_value_validate(&value));

    if ((uint16_t)(2u + len) > 255u)
    {
        return KJ_ERR_DATA_SIZE;
    }

    entry_len = (uint16_t)(1u + 2u + len);
    if (((uint32_t)builder->len + (uint32_t)entry_len) > (uint32_t)builder->cap)
    {
        return KJ_ERR_DATA_SIZE;
    }

    builder->buf[builder->len] = id;
    builder->buf[builder->len + 1u] = data_type;
    builder->buf[builder->len + 2u] = (uint8_t)len;
    if (len > 0u)
    {
        memcpy(&builder->buf[builder->len + 3u], data, len);
    }
    builder->len = (uint16_t)(builder->len + entry_len);
    builder->count++;
    return KJ_OK;
}

kj_ret_t kj_tm_args_builder_put_u8(kj_tm_args_builder_t *builder, uint8_t id, uint8_t val)
{
    return kj_tm_args_builder_put_raw(builder, id, (uint8_t)KJ_TM_DATA_TYPE_UINT8, &val, 1u);
}

kj_ret_t kj_tm_args_builder_put_i8(kj_tm_args_builder_t *builder, uint8_t id, int8_t val)
{
    return kj_tm_args_builder_put_raw(builder, id, (uint8_t)KJ_TM_DATA_TYPE_INT8,
                                      (const uint8_t *)&val, 1u);
}

kj_ret_t kj_tm_args_builder_put_u16(kj_tm_args_builder_t *builder, uint8_t id, uint16_t val)
{
    uint8_t buf[2];
    kj_tm_store_le16(buf, val);
    return kj_tm_args_builder_put_raw(builder, id, (uint8_t)KJ_TM_DATA_TYPE_UINT16, buf, 2u);
}

kj_ret_t kj_tm_args_builder_put_i16(kj_tm_args_builder_t *builder, uint8_t id, int16_t val)
{
    uint8_t buf[2];
    kj_tm_store_le16(buf, (uint16_t)val);
    return kj_tm_args_builder_put_raw(builder, id, (uint8_t)KJ_TM_DATA_TYPE_INT16, buf, 2u);
}

kj_ret_t kj_tm_args_builder_put_u32(kj_tm_args_builder_t *builder, uint8_t id, uint32_t val)
{
    uint8_t buf[4];
    kj_tm_store_le32(buf, val);
    return kj_tm_args_builder_put_raw(builder, id, (uint8_t)KJ_TM_DATA_TYPE_UINT32, buf, 4u);
}

kj_ret_t kj_tm_args_builder_put_i32(kj_tm_args_builder_t *builder, uint8_t id, int32_t val)
{
    uint8_t buf[4];
    kj_tm_store_le32(buf, (uint32_t)val);
    return kj_tm_args_builder_put_raw(builder, id, (uint8_t)KJ_TM_DATA_TYPE_INT32, buf, 4u);
}

kj_ret_t kj_tm_args_builder_put_u64(kj_tm_args_builder_t *builder, uint8_t id, uint64_t val)
{
    uint8_t buf[8];
    kj_tm_store_le64(buf, val);
    return kj_tm_args_builder_put_raw(builder, id, (uint8_t)KJ_TM_DATA_TYPE_UINT64, buf, 8u);
}

kj_ret_t kj_tm_args_builder_put_i64(kj_tm_args_builder_t *builder, uint8_t id, int64_t val)
{
    uint8_t buf[8];
    kj_tm_store_le64(buf, (uint64_t)val);
    return kj_tm_args_builder_put_raw(builder, id, (uint8_t)KJ_TM_DATA_TYPE_INT64, buf, 8u);
}

kj_ret_t kj_tm_args_builder_put_float(kj_tm_args_builder_t *builder, uint8_t id, float val)
{
    uint8_t buf[4];
    kj_tm_store_le_float(buf, val);
    return kj_tm_args_builder_put_raw(builder, id, (uint8_t)KJ_TM_DATA_TYPE_FLOAT32, buf, 4u);
}

kj_ret_t kj_tm_args_builder_put_bool(kj_tm_args_builder_t *builder, uint8_t id, bool val)
{
    uint8_t raw = val ? 1u : 0u;
    return kj_tm_args_builder_put_raw(builder, id, (uint8_t)KJ_TM_DATA_TYPE_BOOL, &raw, 1u);
}

kj_ret_t kj_tm_args_builder_put_string(kj_tm_args_builder_t *builder, uint8_t id,
                                       const char *str, uint16_t len)
{
    return kj_tm_args_builder_put_raw(builder, id, (uint8_t)KJ_TM_DATA_TYPE_STRING,
                                      (const uint8_t *)str, len);
}

kj_ret_t kj_tm_args_builder_put_bytes(kj_tm_args_builder_t *builder, uint8_t id,
                                      const uint8_t *data, uint16_t len)
{
    return kj_tm_args_builder_put_raw(builder, id, (uint8_t)KJ_TM_DATA_TYPE_BYTES,
                                      data, len);
}
