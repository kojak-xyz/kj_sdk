#ifndef FAKE_FREERTOS_H
#define FAKE_FREERTOS_H

/*
 * 仅供 host 测试使用的最小 FreeRTOS 类型定义。
 * 不参与组件的正常构建，也不模拟 FreeRTOS 的调度和阻塞行为。
 */

#include <stdint.h>

typedef uint32_t TickType_t;
typedef uint32_t UBaseType_t;
typedef long BaseType_t;

#define pdFALSE 0
#define pdTRUE  1
#define pdPASS  1
#define pdFAIL  0

#define portMAX_DELAY ((TickType_t)0xFFFFFFFFu)

#define configSUPPORT_STATIC_ALLOCATION 1
#define configUSE_MUTEXES               1

#endif /* FAKE_FREERTOS_H */
