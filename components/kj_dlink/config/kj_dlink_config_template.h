#ifndef KJ_DLINK_CONFIG_H
#define KJ_DLINK_CONFIG_H

/*
 * kj_dlink 配置头模板。
 *
 * 使用方法：把本文件复制为 kj_dlink_config.h，放到你的工程中，并按需修改
 * 下面的宏。组件自带的 config/kj_dlink_config.h 是组件测试使用的默认配置，
 * 修改模板不会影响组件本身。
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

#endif /* KJ_DLINK_CONFIG_H */
