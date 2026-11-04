#ifndef KJ_COMPILER_H
#define KJ_COMPILER_H

#include "kj_common_config.h"

#ifdef __cplusplus
extern "C"
{
#endif

/*
 * kj_compiler - 编译器差异封装。
 *
 * 负责识别编译器，并提供统一的属性、段、static assert 等语义：
 * - KJ_ATTR(x)      统一属性入口；
 * - KJ_ATTR_UNUSED  标记函数或变量允许未使用；
 * - KJ_PACKED       struct/union 的紧凑布局；
 * - KJ_ALIGNED(n)   按 n 字节对齐；
 * - KJ_SECTION(name) 把变量放到指定段；
 * - KJ_RETENTION    把变量放到低功耗 retention 段；
 * - KJ_STATIC_ASSERT(cond) C99 风格的静态断言。
 *
 * 默认实现使用 GNU 风格的 __attribute__。ARMCC 5、armclang、GCC、Clang
 * 都支持该语法。如果某个工具链需要不同的写法，可以在工程的
 * kj_common_config.h 中覆盖 KJ_COMMON_CONFIG_ATTR、KJ_COMMON_CONFIG_PACKED
 * 或 KJ_COMMON_CONFIG_ALIGNED。
 */

#if defined(__ARMCC_VERSION) && (__ARMCC_VERSION >= 6000000)
#define KJ_COMPILER_ARMCLANG 1
#elif defined(__CC_ARM) || (defined(__ARMCC_VERSION) && (__ARMCC_VERSION < 6000000))
#define KJ_COMPILER_ARMCC5 1
#elif defined(__clang__)
#define KJ_COMPILER_CLANG 1
#elif defined(__GNUC__)
#define KJ_COMPILER_GCC 1
#else
#error "kj_compiler: unsupported compiler; expected ARMCC 5, armclang, GCC or Clang"
#endif

/*
 * 统一属性入口。
 *
 * 用法：KJ_ATTR(noreturn)、KJ_ATTR(unused) 等，展开为
 * __attribute__((noreturn)) 或工程覆盖后的等价写法。
 */
#ifndef KJ_COMMON_CONFIG_ATTR
#define KJ_COMMON_CONFIG_ATTR(x) __attribute__((x))
#endif
#define KJ_ATTR(x) KJ_COMMON_CONFIG_ATTR(x)

/*
 * packed 语义。
 *
 * 用法：放在 struct/union 关键字之后、类型名之前，例如：
 *
 *   struct KJ_PACKED my_header
 *   {
 *       uint8_t  type;
 *       uint32_t value;
 *   };
 *
 * 紧凑布局会取消成员之间的填充。跨平台传输的结构体可以这样定义，但在
 * 不支持非对齐访问的处理器上，直接访问 packed 结构体的多字节成员可能
 * 触发异常或降低性能；需要用 memcpy 或逐字节访问时请自行处理。
 */
#ifndef KJ_COMMON_CONFIG_PACKED
#define KJ_COMMON_CONFIG_PACKED KJ_ATTR(packed)
#endif
#define KJ_PACKED KJ_COMMON_CONFIG_PACKED

/*
 * aligned 语义。
 *
 * 用法：放在声明之前，例如：
 *
 *   KJ_ALIGNED(16) static uint8_t dma_buffer[64];
 *
 * 对齐值应当是 2 的幂，并且不小于类型自身的自然对齐。
 */
#ifndef KJ_COMMON_CONFIG_ALIGNED
#define KJ_COMMON_CONFIG_ALIGNED(n) KJ_ATTR(aligned(n))
#endif
#define KJ_ALIGNED(n) KJ_COMMON_CONFIG_ALIGNED(n)

/** @brief 标记函数或变量允许未被使用，避免编译器告警。 */
#define KJ_ATTR_UNUSED KJ_ATTR(unused)

/*
 * 把变量放到指定段。name 必须是字符串字面量，且该段需在链接脚本中存在。
 * 用法：KJ_SECTION(".my_section") static uint32_t value;
 */
#define KJ_SECTION(name) KJ_ATTR(section(name))

/*
 * 把变量放到低功耗 retention 段。段名由
 * KJ_COMMON_CONFIG_RETENTION_SECTION 配置。
 * 用法：KJ_RETENTION static uint32_t state;
 */
#define KJ_RETENTION KJ_SECTION(KJ_COMMON_CONFIG_RETENTION_SECTION)

/*
 * C99 静态断言。
 *
 * cond 为假时，数组长度变为 -1，编译失败。实现使用 enum 常量，不会产生
 * “未使用的局部 typedef/变量”告警，因此可以在文件作用域和函数作用域使用。
 * 使用时需要像普通声明一样加分号。
 *
 * 同一个作用域内不要在同一行写两个 KJ_STATIC_ASSERT，否则会生成同名
 * 枚举常量。
 */
#define KJ_COMPILER_CAT_(a, b)  a##b
#define KJ_COMPILER_CAT(a, b)   KJ_COMPILER_CAT_(a, b)

#define KJ_COMPILER_STATIC_ASSERT_IMPL(cond, line) \
    enum { KJ_COMPILER_CAT(kj_static_assert_at_line_, line) = sizeof(char[(cond) ? 1 : -1]) }

#define KJ_COMPILER_STATIC_ASSERT_EXPAND(cond, line) \
    KJ_COMPILER_STATIC_ASSERT_IMPL(cond, line)

#define KJ_STATIC_ASSERT(cond) \
    KJ_COMPILER_STATIC_ASSERT_EXPAND(cond, __LINE__)

#ifdef __cplusplus
}
#endif

#endif /* KJ_COMPILER_H */
