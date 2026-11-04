#ifndef KJ_COMMON_CONFIG_H
#define KJ_COMMON_CONFIG_H

/*
 * kj_common 配置头模板。
 *
 * 使用方法：把本文件复制为 kj_common_config.h，放到你的工程中，并按需
 * 修改下面的宏。组件自带的 config/kj_common_config.h 是组件测试使用的
 * 默认配置，修改模板不会影响组件本身。
 */

/*
 * 低功耗 retention 段名。
 *
 * KJ_RETENTION 会把变量放到这个段中。段名必须和工程的链接脚本一致。
 */
#ifndef KJ_COMMON_CONFIG_RETENTION_SECTION
#define KJ_COMMON_CONFIG_RETENTION_SECTION ".retention_data"
#endif

/*
 * 编译器属性覆盖。
 *
 * 默认值由 kj_compiler.h 根据编译器自动选择，通常不需要取消注释。
 * 只有当前工具链不接受默认写法时才使用：
 *
 *   #define KJ_COMMON_CONFIG_ATTR(x)     __attribute__((x))
 *   #define KJ_COMMON_CONFIG_PACKED      __attribute__((packed))
 *   #define KJ_COMMON_CONFIG_ALIGNED(n)  __attribute__((aligned(n)))
 *
 * ARMCC 5 的非 GNU 模式如果必须使用原生关键字，可以改为：
 *
 *   #define KJ_COMMON_CONFIG_PACKED      __packed
 *   #define KJ_COMMON_CONFIG_ALIGNED(n)  __align(n)
 *
 * 注意：ARMCC 原生的 __packed 放置位置与 __attribute__((packed)) 不同，
 * 覆盖前请先确认该工具链的语法要求。
 *
 * 注意：如果把 KJ_COMMON_CONFIG_ATTR 覆盖为空，KJ_PACKED 和 KJ_ALIGNED
 * 的默认实现也会一起失效；此时必须同时覆盖 KJ_COMMON_CONFIG_PACKED 和
 * KJ_COMMON_CONFIG_ALIGNED。
 */

/*
 * 本组件没有全局或文件级静态变量，因此没有组件内部的 retention 开关。
 * KJ_RETENTION 只是提供给其他组件使用的原语。
 */

#endif /* KJ_COMMON_CONFIG_H */
