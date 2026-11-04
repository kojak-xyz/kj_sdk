#ifndef KJ_COMMON_CONFIG_H
#define KJ_COMMON_CONFIG_H

/*
 * kj_common 组件配置。
 *
 * 本文件是组件自带的默认配置，参与构建与测试。实际使用时请把
 * kj_common_config_template.h 复制为 kj_common_config.h 放到自己的工程中，
 * 并保证该目录在 include 路径中优先于本组件目录。
 */

/*
 * 低功耗 retention 段名。
 *
 * KJ_RETENTION 会把变量放到这个段中。段名必须和工程的链接脚本一致；
 * 如果工程使用别的名字（例如 ".retention"），在这里覆盖。
 */
#ifndef KJ_COMMON_CONFIG_RETENTION_SECTION
#define KJ_COMMON_CONFIG_RETENTION_SECTION ".retention_data"
#endif

/*
 * 编译器属性覆盖。
 *
 * 默认值由 kj_compiler.h 根据编译器自动选择，通常不需要定义下面的宏。
 * 只有在默认写法不适用于当前工具链时才覆盖：
 *
 *   KJ_COMMON_CONFIG_ATTR(x)      统一属性入口，默认 __attribute__((x))
 *   KJ_COMMON_CONFIG_PACKED       packed 语义，默认 KJ_ATTR(packed)
 *   KJ_COMMON_CONFIG_ALIGNED(n)   aligned(n) 语义，默认 KJ_ATTR(aligned(n))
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
