#ifndef SIHOO_AUXILIARY_H
#define SIHOO_AUXILIARY_H

/*
 * nr_micro_shell 兼容头。
 *
 * 上游的 ansi.c 和 nr_micro_shell.c 无条件包含 "sihoo_auxiliary.h"，并使用
 * RETENTION_DEF 修饰静态变量。为了让第三方源码保持原样，本组件提供这个最小
 * 兼容头：RETENTION_DEF 默认展开为空。
 *
 * 需要把 nr_ansi / nr_shell 放到低功耗 retention 段时，在工程中定义
 * RETENTION_DEF 为对应的段属性即可，例如：
 *   #define RETENTION_DEF __attribute__((section(".retention")))
 */

#ifndef RETENTION_DEF
#define RETENTION_DEF
#endif

#endif /* SIHOO_AUXILIARY_H */
