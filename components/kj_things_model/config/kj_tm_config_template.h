#ifndef KJ_TM_CONFIG_H
#define KJ_TM_CONFIG_H

/*
 * kj_things_model 配置头模板。
 *
 * 使用方法：把本文件复制为 kj_tm_config.h，放到你的工程中，并按需修改
 * 下面的宏。组件自带的 config/kj_tm_config.h 是组件测试使用的默认配置，
 * 修改模板不会影响组件本身。
 */

/* 是否编入通道 bulk 功能。P0 默认编入。 */
#ifndef KJ_TM_CONFIG_ENABLE_CHANNEL_BULK
#define KJ_TM_CONFIG_ENABLE_CHANNEL_BULK 1
#endif

/* 是否编入异步挂起上下文与响应 API。P0 默认编入。 */
#ifndef KJ_TM_CONFIG_ENABLE_ASYNC_PENDING
#define KJ_TM_CONFIG_ENABLE_ASYNC_PENDING 1
#endif

/* 是否处理事件无状态 ACK 帧。 */
#ifndef KJ_TM_CONFIG_ENABLE_EVENT_ACK
#define KJ_TM_CONFIG_ENABLE_EVENT_ACK 1
#endif

/* 是否编入设备主动通知（属性上报、事件上报）。 */
#ifndef KJ_TM_CONFIG_ENABLE_NOTIFY
#define KJ_TM_CONFIG_ENABLE_NOTIFY 1
#endif

/* 是否启用 tick 超时释放。关闭后只依赖断连/重连复位清理。 */
#ifndef KJ_TM_CONFIG_ENABLE_TIMEOUT
#define KJ_TM_CONFIG_ENABLE_TIMEOUT 1
#endif

/* 是否启用同 tid 重复请求识别与应答重放。关闭后不占重放缓存 RAM。 */
#ifndef KJ_TM_CONFIG_ENABLE_DUP_REPLAY
#define KJ_TM_CONFIG_ENABLE_DUP_REPLAY 1
#endif

/* 可缓存应答帧最大字节数（整帧含 sync/CRC）；超过则该应答不缓存。 */
#ifndef KJ_TM_CONFIG_DUP_REPLAY_MAX
#define KJ_TM_CONFIG_DUP_REPLAY_MAX 32
#endif

/* 重放有效期（毫秒）；0 表示不超时（不推荐）。 */
#ifndef KJ_TM_CONFIG_DUP_REPLAY_TIMEOUT_MS
#define KJ_TM_CONFIG_DUP_REPLAY_TIMEOUT_MS 10000
#endif

/* 异步挂起上下文的超时时间（毫秒）。 */
#ifndef KJ_TM_CONFIG_PENDING_TIMEOUT_MS
#define KJ_TM_CONFIG_PENDING_TIMEOUT_MS 3000u
#endif

/* 通道 bulk 上下文无活动超时时间（毫秒）。 */
#ifndef KJ_TM_CONFIG_CHANNEL_TIMEOUT_MS
#define KJ_TM_CONFIG_CHANNEL_TIMEOUT_MS 5000u
#endif

/* 单帧最大字节数（含 sync、头、负载与 CRC16）。P0 默认 128，资源宽松设备可调大。 */
#ifndef KJ_TM_CONFIG_FRAME_MAX_SIZE
#define KJ_TM_CONFIG_FRAME_MAX_SIZE 128
#endif

/* 单帧负载（payload）最大字节数。 */
#ifndef KJ_TM_CONFIG_FRAME_CONTENT_MAX
#define KJ_TM_CONFIG_FRAME_CONTENT_MAX 112
#endif

/* 属性值的最大字节数。超过此长度的数据必须使用通道。 */
#ifndef KJ_TM_CONFIG_PROP_VALUE_MAX
#define KJ_TM_CONFIG_PROP_VALUE_MAX 64
#endif

/* 事件与方法的最大参数个数。 */
#ifndef KJ_TM_CONFIG_MAX_ARGS
#define KJ_TM_CONFIG_MAX_ARGS 2
#endif

/* 事件与方法参数编码后的最大总字节数（不含 count 字节）。 */
#ifndef KJ_TM_CONFIG_ARGS_MAX_BYTES
#define KJ_TM_CONFIG_ARGS_MAX_BYTES 96
#endif

/* 通道 bulk 单块数据的最大字节数。 */
#ifndef KJ_TM_CONFIG_CHANNEL_MAX_CHUNK
#define KJ_TM_CONFIG_CHANNEL_MAX_CHUNK 96
#endif

#endif /* KJ_TM_CONFIG_H */
