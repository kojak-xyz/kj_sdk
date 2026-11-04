#ifndef LWRB_CONFIG_H
#define LWRB_CONFIG_H

/*
 * lwrb 配置头。
 *
 * lwrb 是第三方组件（Tilen MAJERLE，v3.2.0），实现代码未做修改；本文件只把
 * 上游的编译选项集中到配置头，由 lwrb.h 包含。所有宏都带 #ifndef 保护，
 * 可在包含 lwrb.h 之前或用 -D 覆盖。
 */

/*
 * 1 = 禁用 C11 原子操作，读写指针使用普通 unsigned long；
 * 0 = 使用 <stdatomic.h> 的原子类型和内存序。
 *
 * 默认 1：兼容 C99 和没有 C11 原子库的嵌入式工具链。只有确认工具链完整
 * 支持 C11 原子操作时才改为 0。
 */
#ifndef LWRB_CONFIG_DISABLE_ATOMIC
#define LWRB_CONFIG_DISABLE_ATOMIC 1
#endif

#if LWRB_CONFIG_DISABLE_ATOMIC
#ifndef LWRB_DISABLE_ATOMIC
#define LWRB_DISABLE_ATOMIC 1
#endif
#elif defined(LWRB_DISABLE_ATOMIC)
#error "LWRB_CONFIG_DISABLE_ATOMIC=0 conflicts with LWRB_DISABLE_ATOMIC"
#endif

/*
 * 1 = 编译 lwrb_ex.c 中的扩展函数（lwrb_overwrite、lwrb_move）；
 * 0 = 不编译扩展函数，调用方链接时不会看到这两个符号。
 *
 * 对应上游的 LWRB_DEV 宏。默认 0，保持上游默认构建范围。
 */
#ifndef LWRB_CONFIG_DEV
#define LWRB_CONFIG_DEV 0
#endif

#if LWRB_CONFIG_DEV
#ifndef LWRB_DEV
#define LWRB_DEV
#endif
#endif

#endif /* LWRB_CONFIG_H */
