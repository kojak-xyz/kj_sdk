#ifndef KJ_DLINK_H
#define KJ_DLINK_H

#include <stddef.h>

#include "kj_common.h"
#include "kj_dlink_config.h"

/*
 * kj_dlink - 侵入式双向循环链表（纯头文件组件，要求 C99 或更新标准）。
 *
 * 节点类型 kj_dlink_t 由调用方嵌入自己的结构体中，不额外分配内存：
 *
 *   typedef struct
 *   {
 *       int id;
 *       kj_dlink_t node;
 *   } my_item_t;
 *
 *   my_item_t item;
 *   kj_dlink_add_tail(&item.node, &head);
 *   my_item_t *p = kj_dlink_entry(head.next, my_item_t, node);
 *
 * 线程安全：
 * - 所有函数和宏都不加锁、不做原子操作，链表本身没有任何同步机制。
 * - 同一个链表上的并发修改，或“一个线程遍历、另一个线程修改”，都是不安全的，
 *   必须由调用方用锁、临界区或关中断保护。
 * - 不同链表（且没有节点被多个链表共享）上的操作互不影响。
 * - 只读遍历（如 kj_dlink_for_each_entry）在遍历期间不允许任何写操作。
 *
 * 静态内存：本组件不定义任何全局或文件级静态变量，所有函数均为内联函数。
 *
 * 编译器支持（要求 C99 或更新标准）：
 * - GCC / Clang / armclang（ARM Compiler 6）：直接支持。
 * - ARM Compiler 5（armcc）：使用 --c99；基于 __typeof__ 的
 *   kj_dlink_for_each_entry 等便捷宏还需要 --gnu，否则请改用带 _type 后缀的
 *   显式类型宏。
 */

typedef struct kj_dlink_node
{
    struct kj_dlink_node *next;
    struct kj_dlink_node *prev;
} kj_dlink_t;

/*
 * 节点布局固定为两个指针，内部插入/摘除和 POISON_NODES 逻辑都依赖这一点。
 * 在编译期确认结构体没有被意外加入其它成员或填充。
 */
KJ_STATIC_ASSERT(sizeof(kj_dlink_t) == (2u * sizeof(void *)));

/* 静态初始化一个链表头：KJ_DLINK_HEAD(my_head); */
#define KJ_DLINK_HEAD_INIT(name) { &(name), &(name) }

#define KJ_DLINK_HEAD(name) \
    kj_dlink_t name = KJ_DLINK_HEAD_INIT(name)

/* 运行时初始化链表头。 */
static inline void kj_dlink_init(kj_dlink_t *head)
{
    KJ_DLINK_CONFIG_ASSERT(head != NULL);
    head->next = head;
    head->prev = head;
}

/*
 * 内部辅助：把 node 插入到 prev 与 next 之间。
 * 调用前 prev 与 next 必须相邻。
 */
static inline void kj_dlink_insert_between(kj_dlink_t *node,
                                           kj_dlink_t *prev,
                                           kj_dlink_t *next)
{
    KJ_DLINK_CONFIG_ASSERT(node != NULL);
    KJ_DLINK_CONFIG_ASSERT(prev != NULL);
    KJ_DLINK_CONFIG_ASSERT(next != NULL);
    next->prev = node;
    node->next = next;
    node->prev = prev;
    prev->next = node;
}

/*
 * 内部辅助：让 prev 与 next 直接相连，把原先位于两者之间的节点摘出。
 */
static inline void kj_dlink_unlink(kj_dlink_t *prev, kj_dlink_t *next)
{
    KJ_DLINK_CONFIG_ASSERT(prev != NULL);
    KJ_DLINK_CONFIG_ASSERT(next != NULL);
    next->prev = prev;
    prev->next = next;
}

/**
 * kj_dlink_add - 把 node 插入到 head 之后（列表头部）。
 * @node: 待插入节点，插入前必须不属于任何链表。
 * @head: 链表头。
 *
 * 适合实现栈（LIFO）。O(1)。
 */
static inline void kj_dlink_add(kj_dlink_t *node, kj_dlink_t *head)
{
    kj_dlink_insert_between(node, head, head->next);
}

/**
 * kj_dlink_add_tail - 把 node 插入到 head 之前（列表尾部）。
 * @node: 待插入节点，插入前必须不属于任何链表。
 * @head: 链表头。
 *
 * 适合实现队列（FIFO）。O(1)。
 */
static inline void kj_dlink_add_tail(kj_dlink_t *node, kj_dlink_t *head)
{
    kj_dlink_insert_between(node, head->prev, head);
}

/**
 * kj_dlink_del - 把 entry 从链表中摘除。
 * @entry: 待删除节点，必须在一个有效链表中。
 *
 * 摘除后 entry 处于不可用状态，不能再次传入本函数。若
 * KJ_DLINK_CONFIG_POISON_NODES 为 1，entry 的 next/prev 会被置为 NULL。
 * O(1)。
 */
static inline void kj_dlink_del(kj_dlink_t *entry)
{
    KJ_DLINK_CONFIG_ASSERT(entry != NULL);
    kj_dlink_unlink(entry->prev, entry->next);
#if KJ_DLINK_CONFIG_POISON_NODES
    entry->next = NULL;
    entry->prev = NULL;
#endif
}

/**
 * kj_dlink_del_init - 把 entry 从链表中摘除，并把 entry 初始化为空链表头。
 * @entry: 待删除节点，必须在一个有效链表中。
 *
 * 与 kj_dlink_del() 不同，之后仍可安全地对 entry 使用 kj_dlink_empty()
 * 或再次插入。O(1)。
 */
static inline void kj_dlink_del_init(kj_dlink_t *entry)
{
    KJ_DLINK_CONFIG_ASSERT(entry != NULL);
    kj_dlink_unlink(entry->prev, entry->next);
    kj_dlink_init(entry);
}

/**
 * kj_dlink_move - 把 list 从原链表摘下，插入到 head 之后。
 * @list: 待移动节点，必须在一个有效链表中，且不能是链表头本身。
 * @head: 目标链表头；可以是 list 当前所在链表的头。
 */
static inline void kj_dlink_move(kj_dlink_t *list, kj_dlink_t *head)
{
    kj_dlink_unlink(list->prev, list->next);
    kj_dlink_add(list, head);
}

/**
 * kj_dlink_move_tail - 把 list 从原链表摘下，插入到 head 之前。
 * @list: 待移动节点，必须在一个有效链表中，且不能是链表头本身。
 * @head: 目标链表头；可以是 list 当前所在链表的头。
 */
static inline void kj_dlink_move_tail(kj_dlink_t *list, kj_dlink_t *head)
{
    kj_dlink_unlink(list->prev, list->next);
    kj_dlink_add_tail(list, head);
}

/**
 * kj_dlink_empty - 判断链表是否为空。
 * @head: 链表头。
 * @return 1 表示空，0 表示非空。
 */
static inline int kj_dlink_empty(const kj_dlink_t *head)
{
    KJ_DLINK_CONFIG_ASSERT(head != NULL);
    return head->next == head;
}

/*
 * 内部辅助：把 list 中的节点插入到 prev 与 next 之间。
 * list 不能为空，调用方负责检查。
 */
static inline void kj_dlink_splice_between(kj_dlink_t *list,
                                           kj_dlink_t *prev,
                                           kj_dlink_t *next)
{
    kj_dlink_t *first = list->next;
    kj_dlink_t *last = list->prev;

    first->prev = prev;
    prev->next = first;

    last->next = next;
    next->prev = last;
}

/**
 * kj_dlink_splice - 把 list 中的所有节点插入到 head 之后。
 * @list: 源链表。
 * @head: 目标链表头。
 *
 * 源链表为空时不做任何事。拼接后源链表 list 处于未定义状态，必须重新初始化
 * 或丢弃后才能再次使用；若希望拼接后自动清空源链表，请用
 * kj_dlink_splice_init()。O(1)。
 */
static inline void kj_dlink_splice(kj_dlink_t *list, kj_dlink_t *head)
{
    KJ_DLINK_CONFIG_ASSERT(list != NULL);
    KJ_DLINK_CONFIG_ASSERT(head != NULL);
    if (!kj_dlink_empty(list))
    {
        kj_dlink_splice_between(list, head, head->next);
    }
}

/**
 * kj_dlink_splice_init - 把 list 中的所有节点插入到 head 之后，并把 list 清空。
 * @list: 源链表；拼接后成为空链表头。
 * @head: 目标链表头。
 *
 * 源链表为空时不做任何事。O(1)。
 */
static inline void kj_dlink_splice_init(kj_dlink_t *list, kj_dlink_t *head)
{
    KJ_DLINK_CONFIG_ASSERT(list != NULL);
    KJ_DLINK_CONFIG_ASSERT(head != NULL);
    if (!kj_dlink_empty(list))
    {
        kj_dlink_splice_between(list, head, head->next);
        kj_dlink_init(list);
    }
}

/**
 * kj_dlink_entry - 由节点指针得到外层结构体指针。
 * @ptr:   指向 kj_dlink_t 的指针。
 * @type:  外层结构体类型。
 * @member: 外层结构体中 kj_dlink_t 成员的名称。
 */
#define kj_dlink_entry(ptr, type, member) \
    ((type *)((char *)(ptr) - offsetof(type, member)))

/**
 * kj_dlink_for_each - 正向遍历链表节点。
 * @pos:  kj_dlink_t * 类型的循环变量。
 * @head: 链表头。
 */
#define kj_dlink_for_each(pos, head) \
    for ((pos) = (head)->next; (pos) != (head); (pos) = (pos)->next)

/**
 * kj_dlink_for_each_prev - 反向遍历链表节点。
 * @pos:  kj_dlink_t * 类型的循环变量。
 * @head: 链表头。
 */
#define kj_dlink_for_each_prev(pos, head) \
    for ((pos) = (head)->prev; (pos) != (head); (pos) = (pos)->prev)

/**
 * kj_dlink_for_each_safe - 正向遍历链表，遍历中允许删除当前节点。
 * @pos:  kj_dlink_t * 类型的循环变量。
 * @n:    kj_dlink_t * 类型的临时变量。
 * @head: 链表头。
 */
#define kj_dlink_for_each_safe(pos, n, head) \
    for ((pos) = (head)->next, (n) = (pos)->next; (pos) != (head); \
         (pos) = (n), (n) = (pos)->next)

/**
 * kj_dlink_for_each_entry_type - 按显式指定的外层类型正向遍历链表。
 * @type:   外层结构体类型名。
 * @pos:    外层结构体指针类型的循环变量。
 * @head:   链表头。
 * @member: 外层结构体中 kj_dlink_t 成员的名称。
 *
 * 不依赖 __typeof__，适用于不支持该扩展的 C99 编译器（如 armcc 未启用 --gnu）。
 */
#define kj_dlink_for_each_entry_type(type, pos, head, member) \
    for ((pos) = kj_dlink_entry((head)->next, type, member); \
         &(pos)->member != (head); \
         (pos) = kj_dlink_entry((pos)->member.next, type, member))

/**
 * kj_dlink_for_each_entry - 按外层结构体类型正向遍历链表。
 * @pos:    外层结构体指针类型的循环变量。
 * @head:   链表头。
 * @member: 外层结构体中 kj_dlink_t 成员的名称。
 *
 * 需要编译器支持 __typeof__（GCC/Clang，或 armcc 的 --gnu 模式）。
 * 不支持时改用 kj_dlink_for_each_entry_type()。
 */
#define kj_dlink_for_each_entry(pos, head, member) \
    kj_dlink_for_each_entry_type(__typeof__(*(pos)), pos, head, member)

/**
 * kj_dlink_for_each_entry_safe_type - 按显式类型正向遍历，遍历中允许删除当前节点。
 * @type:   外层结构体类型名。
 * @pos:    外层结构体指针类型的循环变量。
 * @n:      外层结构体指针类型的临时变量。
 * @head:   链表头。
 * @member: 外层结构体中 kj_dlink_t 成员的名称。
 *
 * 不依赖 __typeof__，适用于不支持该扩展的 C99 编译器（如 armcc 未启用 --gnu）。
 */
#define kj_dlink_for_each_entry_safe_type(type, pos, n, head, member) \
    for ((pos) = kj_dlink_entry((head)->next, type, member), \
         (n) = kj_dlink_entry((pos)->member.next, type, member); \
         &(pos)->member != (head); \
         (pos) = (n), (n) = kj_dlink_entry((n)->member.next, type, member))

/**
 * kj_dlink_for_each_entry_safe - 按外层结构体类型正向遍历，遍历中允许删除当前节点。
 * @pos:    外层结构体指针类型的循环变量。
 * @n:      外层结构体指针类型的临时变量。
 * @head:   链表头。
 * @member: 外层结构体中 kj_dlink_t 成员的名称。
 *
 * 需要编译器支持 __typeof__（GCC/Clang，或 armcc 的 --gnu 模式）。
 * 不支持时改用 kj_dlink_for_each_entry_safe_type()。
 */
#define kj_dlink_for_each_entry_safe(pos, n, head, member) \
    kj_dlink_for_each_entry_safe_type(__typeof__(*(pos)), pos, n, head, member)

/**
 * kj_dlink_for_each_entry_continue_type - 从 pos 的下一个元素继续遍历。
 * @type:   外层结构体类型名。
 * @pos:    外层结构体指针类型的循环变量；进入时指向已访问过的元素。
 * @head:   链表头。
 * @member: 外层结构体中 kj_dlink_t 成员的名称。
 *
 * 不依赖 __typeof__，适用于不支持该扩展的 C99 编译器（如 armcc 未启用 --gnu）。
 */
#define kj_dlink_for_each_entry_continue_type(type, pos, head, member) \
    for ((pos) = kj_dlink_entry((pos)->member.next, type, member); \
         &(pos)->member != (head); \
         (pos) = kj_dlink_entry((pos)->member.next, type, member))

/**
 * kj_dlink_for_each_entry_continue - 从 pos 的下一个元素继续正向遍历。
 * @pos:    外层结构体指针类型的循环变量；进入时指向已访问过的元素。
 * @head:   链表头。
 * @member: 外层结构体中 kj_dlink_t 成员的名称。
 *
 * 常用于“找到某个元素后继续处理剩余元素”。需要编译器支持 __typeof__
 * （GCC/Clang，或 armcc 的 --gnu 模式）。不支持时改用
 * kj_dlink_for_each_entry_continue_type()。
 */
#define kj_dlink_for_each_entry_continue(pos, head, member) \
    kj_dlink_for_each_entry_continue_type(__typeof__(*(pos)), pos, head, member)

#endif /* KJ_DLINK_H */
