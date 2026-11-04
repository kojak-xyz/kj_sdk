#ifndef KJ_ERROR_H
#define KJ_ERROR_H

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/*
 * kj_error - 统一错误码。
 *
 * 返回值类型为无符号 32 位整数：0 表示成功，非 0 表示错误。
 *
 * 本组件只定义 basic 段（0x00 - 0x10），不定义组件私有段。其他组件如果
 * 需要自己的错误码，不要追加到本枚举中；请使用其它数值空间，并避免与这里
 * 的基本错误码混淆。
 */
typedef uint32_t kj_ret_t;

enum kj_error_e
{
    KJ_OK                   = 0x00, /* 成功 */
    KJ_ERR_INTERNAL         = 0x01, /* 内部错误 */
    KJ_ERR_NO_MEM           = 0x02, /* 内存不足 */
    KJ_ERR_NOT_FOUND        = 0x03, /* 未找到 */
    KJ_ERR_NOT_SUPPORTED    = 0x04, /* 不支持该操作 */
    KJ_ERR_INVALID_PARAM    = 0x05, /* 参数非法 */
    KJ_ERR_INVALID_STATE    = 0x06, /* 状态非法，当前状态不允许该操作 */
    KJ_ERR_INVALID_LENGTH   = 0x07, /* 长度非法 */
    KJ_ERR_INVALID_FLAGS    = 0x08, /* 标志位非法 */
    KJ_ERR_INVALID_DATA     = 0x09, /* 数据非法 */
    KJ_ERR_DATA_SIZE        = 0x0A, /* 数据长度超出限制 */
    KJ_ERR_TIMEOUT          = 0x0B, /* 操作超时 */
    KJ_ERR_NULL             = 0x0C, /* 空指针 */
    KJ_ERR_FORBIDDEN        = 0x0D, /* 操作被禁止 */
    KJ_ERR_INVALID_ADDR     = 0x0E, /* 地址非法 */
    KJ_ERR_BUSY             = 0x0F, /* 忙 */
    KJ_ERR_ALREADY_EXISTS   = 0x10, /* 对象已存在 */
};

/*
 * 若 ret 不是 KJ_OK，立即从当前函数返回该错误码。
 * 只能用在返回 kj_ret_t 的函数中。
 * 参数只会被求值一次。
 */
#define KJ_RETURN_ON_FAIL(ret)          \
    do                                  \
    {                                   \
        kj_ret_t kj_common_ret_ = (ret); \
        if (kj_common_ret_ != KJ_OK)    \
        {                               \
            return kj_common_ret_;      \
        }                               \
    } while (0)

#ifdef __cplusplus
}
#endif

#endif /* KJ_ERROR_H */
