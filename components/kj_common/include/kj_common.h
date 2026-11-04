#ifndef KJ_COMMON_H
#define KJ_COMMON_H

/*
 * kj_common - 基础公共信息组件（纯头文件，要求 C99 或更新标准）。
 *
 * 本组件提供：
 * - 统一的无符号错误码（kj_error.h）；
 * - 与编译器无关的通用宏（kj_compiler.h、kj_aux.h）。
 *
 * 依赖：仅 C 标准库。不依赖 FreeRTOS、日志库或任何芯片 SDK。
 *
 * 线程安全：本组件只有类型、枚举和宏，没有共享状态，也不加锁。
 *
 * 使用方式：包含本文件即可使用全部公开内容；如果只需要错误码，也可以
 * 单独包含 kj_error.h。
 *
 * 本组件不使用任何静态变量，因此没有 retention 配置项。KJ_RETENTION 只是
 * 提供给其他组件的段属性原语。
 */

#include "kj_error.h"
#include "kj_aux.h"
#include "kj_compiler.h"

#endif /* KJ_COMMON_H */
