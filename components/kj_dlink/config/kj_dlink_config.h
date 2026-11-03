#ifndef KJ_DLINK_CONFIG_H
#define KJ_DLINK_CONFIG_H

/*
 * kj_dlink 组件配置。
 *
 * 本文件是组件自带的默认配置，参与构建与测试。实际使用时请把
 * kj_dlink_config_template.h 复制为 kj_dlink_config.h 放到自己的工程中，
 * 并保证该目录在 include 路径中优先于本组件目录。
 */

/*
 * 断言钩子。默认展开为空，不产生任何代码。
 *
 * 可定义为工程自己的断言，例如：
 *   #define KJ_DLINK_CONFIG_ASSERT(cond) assert(cond)
 * 用于在调试阶段发现 NULL 指针等非法调用。
 */
#ifndef KJ_DLINK_CONFIG_ASSERT
#define KJ_DLINK_CONFIG_ASSERT(cond) ((void)0)
#endif

/*
 * 0 = kj_dlink_del() 只把节点从链表摘除，不清理节点自身指针（省两次写）。
 * 1 = 摘除后把节点 next/prev 置为 NULL（默认）。
 *
 * 置 1 时，重复删除同一节点会立即触发断言或空指针访问，便于定位错误；
 * 置 0 时节点仍指向原邻居，误用可能造成静默的数据损坏。
 */
#ifndef KJ_DLINK_CONFIG_POISON_NODES
#define KJ_DLINK_CONFIG_POISON_NODES 1
#endif

#if (KJ_DLINK_CONFIG_POISON_NODES != 0) && (KJ_DLINK_CONFIG_POISON_NODES != 1)
#error "KJ_DLINK_CONFIG_POISON_NODES must be 0 or 1"
#endif

/*
 * 低功耗 retention：本组件没有任何静态变量，所有函数均为 static inline，
 * 因此不存在需要声明 retention 属性的组件内部状态。链表节点由调用方提供，
 * 节点本身放在哪块内存、是否需要 retention，由调用方决定。
 */

#endif /* KJ_DLINK_CONFIG_H */
