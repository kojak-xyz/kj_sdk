#include "unity.h"
#include "kj_dlink.h"

typedef struct test_item
{
    int value;
    kj_dlink_t node;
} test_item_t;

void setUp(void)
{
}

void tearDown(void)
{
}

static void init_items(test_item_t *items, int count)
{
    int i;

    for (i = 0; i < count; ++i)
    {
        items[i].value = i + 1;
        items[i].node.next = NULL;
        items[i].node.prev = NULL;
    }
}

static void assert_values(kj_dlink_t *head, const int *expected, int count)
{
    test_item_t *pos;
    int index = 0;

    kj_dlink_for_each_entry(pos, head, node)
    {
        TEST_ASSERT_TRUE_MESSAGE(index < count, "list has more nodes than expected");
        TEST_ASSERT_EQUAL_INT(expected[index], pos->value);
        ++index;
    }
    TEST_ASSERT_EQUAL_INT(count, index);
}

static void test_init_makes_empty(void)
{
    kj_dlink_t head;

    kj_dlink_init(&head);

    TEST_ASSERT_TRUE(kj_dlink_empty(&head));
    TEST_ASSERT_TRUE(head.next == &head);
    TEST_ASSERT_TRUE(head.prev == &head);
}

static void test_head_macro_defines_empty_list(void)
{
    KJ_DLINK_HEAD(head);

    TEST_ASSERT_TRUE(kj_dlink_empty(&head));
    TEST_ASSERT_TRUE(head.next == &head);
    TEST_ASSERT_TRUE(head.prev == &head);
}

static void test_add_tail_preserves_order(void)
{
    static const int expected[] = { 1, 2, 3 };
    test_item_t items[3];
    kj_dlink_t head;

    init_items(items, 3);
    kj_dlink_init(&head);

    kj_dlink_add_tail(&items[0].node, &head);
    kj_dlink_add_tail(&items[1].node, &head);
    kj_dlink_add_tail(&items[2].node, &head);

    TEST_ASSERT_FALSE(kj_dlink_empty(&head));
    assert_values(&head, expected, 3);
}

static void test_add_front_reverses_order(void)
{
    static const int expected[] = { 3, 2, 1 };
    test_item_t items[3];
    kj_dlink_t head;

    init_items(items, 3);
    kj_dlink_init(&head);

    kj_dlink_add(&items[0].node, &head);
    kj_dlink_add(&items[1].node, &head);
    kj_dlink_add(&items[2].node, &head);

    assert_values(&head, expected, 3);
}

static void test_add_to_empty_list(void)
{
    static const int expected[] = { 1 };
    test_item_t item;
    kj_dlink_t head;

    init_items(&item, 1);
    kj_dlink_init(&head);

    kj_dlink_add(&item.node, &head);

    TEST_ASSERT_FALSE(kj_dlink_empty(&head));
    assert_values(&head, expected, 1);
}

static void test_del_middle_keeps_neighbors_linked(void)
{
    static const int expected[] = { 1, 3 };
    test_item_t items[3];
    kj_dlink_t head;

    init_items(items, 3);
    kj_dlink_init(&head);
    kj_dlink_add_tail(&items[0].node, &head);
    kj_dlink_add_tail(&items[1].node, &head);
    kj_dlink_add_tail(&items[2].node, &head);

    kj_dlink_del(&items[1].node);

    assert_values(&head, expected, 2);
    TEST_ASSERT_TRUE(items[0].node.next == &items[2].node);
    TEST_ASSERT_TRUE(items[2].node.prev == &items[0].node);
}

static void test_del_poisons_removed_node(void)
{
    test_item_t items[2];
    kj_dlink_t head;

    init_items(items, 2);
    kj_dlink_init(&head);
    kj_dlink_add_tail(&items[0].node, &head);
    kj_dlink_add_tail(&items[1].node, &head);

    kj_dlink_del(&items[0].node);

#if KJ_DLINK_CONFIG_POISON_NODES
    TEST_ASSERT_NULL(items[0].node.next);
    TEST_ASSERT_NULL(items[0].node.prev);
#endif
}

static void test_del_init_leaves_node_as_empty_head(void)
{
    static const int expected[] = { 1, 3 };
    test_item_t items[3];
    kj_dlink_t head;

    init_items(items, 3);
    kj_dlink_init(&head);
    kj_dlink_add_tail(&items[0].node, &head);
    kj_dlink_add_tail(&items[1].node, &head);
    kj_dlink_add_tail(&items[2].node, &head);

    kj_dlink_del_init(&items[1].node);

    assert_values(&head, expected, 2);
    TEST_ASSERT_TRUE(kj_dlink_empty(&items[1].node));
    TEST_ASSERT_TRUE(items[1].node.next == &items[1].node);
    TEST_ASSERT_TRUE(items[1].node.prev == &items[1].node);
}

static void test_del_all_nodes_makes_list_empty(void)
{
    test_item_t items[3];
    kj_dlink_t head;

    init_items(items, 3);
    kj_dlink_init(&head);
    kj_dlink_add_tail(&items[0].node, &head);
    kj_dlink_add_tail(&items[1].node, &head);
    kj_dlink_add_tail(&items[2].node, &head);

    kj_dlink_del(&items[0].node);
    kj_dlink_del(&items[1].node);
    kj_dlink_del(&items[2].node);

    TEST_ASSERT_TRUE(kj_dlink_empty(&head));
}

static void test_move_to_front(void)
{
    static const int expected_a[] = { 2 };
    static const int expected_b[] = { 1, 3, 4 };
    test_item_t items[4];
    kj_dlink_t head_a;
    kj_dlink_t head_b;

    init_items(items, 4);
    kj_dlink_init(&head_a);
    kj_dlink_init(&head_b);
    kj_dlink_add_tail(&items[0].node, &head_a);
    kj_dlink_add_tail(&items[1].node, &head_a);
    kj_dlink_add_tail(&items[2].node, &head_b);
    kj_dlink_add_tail(&items[3].node, &head_b);

    kj_dlink_move(&items[0].node, &head_b);

    assert_values(&head_a, expected_a, 1);
    assert_values(&head_b, expected_b, 3);
}

static void test_move_to_tail(void)
{
    static const int expected_a[] = { 1 };
    static const int expected_b[] = { 3, 4, 2 };
    test_item_t items[4];
    kj_dlink_t head_a;
    kj_dlink_t head_b;

    init_items(items, 4);
    kj_dlink_init(&head_a);
    kj_dlink_init(&head_b);
    kj_dlink_add_tail(&items[0].node, &head_a);
    kj_dlink_add_tail(&items[1].node, &head_a);
    kj_dlink_add_tail(&items[2].node, &head_b);
    kj_dlink_add_tail(&items[3].node, &head_b);

    kj_dlink_move_tail(&items[1].node, &head_b);

    assert_values(&head_a, expected_a, 1);
    assert_values(&head_b, expected_b, 3);
}

static void test_splice_inserts_source_at_front(void)
{
    static const int expected[] = { 3, 4, 1, 2 };
    test_item_t items[4];
    kj_dlink_t head_a;
    kj_dlink_t head_b;

    init_items(items, 4);
    kj_dlink_init(&head_a);
    kj_dlink_init(&head_b);
    kj_dlink_add_tail(&items[0].node, &head_a);
    kj_dlink_add_tail(&items[1].node, &head_a);
    kj_dlink_add_tail(&items[2].node, &head_b);
    kj_dlink_add_tail(&items[3].node, &head_b);

    kj_dlink_splice(&head_b, &head_a);

    assert_values(&head_a, expected, 4);
    /* head_b 拼接后处于未定义状态，不能再使用；需要清空请用 splice_init。 */
}

static void test_splice_init_empties_source(void)
{
    static const int expected[] = { 3, 4, 1, 2 };
    test_item_t items[4];
    kj_dlink_t head_a;
    kj_dlink_t head_b;

    init_items(items, 4);
    kj_dlink_init(&head_a);
    kj_dlink_init(&head_b);
    kj_dlink_add_tail(&items[0].node, &head_a);
    kj_dlink_add_tail(&items[1].node, &head_a);
    kj_dlink_add_tail(&items[2].node, &head_b);
    kj_dlink_add_tail(&items[3].node, &head_b);

    kj_dlink_splice_init(&head_b, &head_a);

    assert_values(&head_a, expected, 4);
    TEST_ASSERT_TRUE(kj_dlink_empty(&head_b));
}

static void test_splice_empty_source_is_noop(void)
{
    static const int expected[] = { 1, 2 };
    test_item_t items[2];
    kj_dlink_t head_a;
    kj_dlink_t head_b;

    init_items(items, 2);
    kj_dlink_init(&head_a);
    kj_dlink_init(&head_b);
    kj_dlink_add_tail(&items[0].node, &head_a);
    kj_dlink_add_tail(&items[1].node, &head_a);

    kj_dlink_splice(&head_b, &head_a);

    assert_values(&head_a, expected, 2);
}

static void test_for_each_visits_nodes_in_order(void)
{
    test_item_t items[3];
    kj_dlink_t head;
    kj_dlink_t *pos;
    int count = 0;

    init_items(items, 3);
    kj_dlink_init(&head);
    kj_dlink_add_tail(&items[0].node, &head);
    kj_dlink_add_tail(&items[1].node, &head);
    kj_dlink_add_tail(&items[2].node, &head);

    kj_dlink_for_each(pos, &head)
    {
        TEST_ASSERT_TRUE(pos == &items[count].node);
        ++count;
    }
    TEST_ASSERT_EQUAL_INT(3, count);
}

static void test_for_each_prev_visits_nodes_in_reverse(void)
{
    static const int expected[] = { 3, 2, 1 };
    test_item_t items[3];
    kj_dlink_t head;
    kj_dlink_t *pos;
    test_item_t *entry;
    int index = 0;

    init_items(items, 3);
    kj_dlink_init(&head);
    kj_dlink_add_tail(&items[0].node, &head);
    kj_dlink_add_tail(&items[1].node, &head);
    kj_dlink_add_tail(&items[2].node, &head);

    kj_dlink_for_each_prev(pos, &head)
    {
        entry = kj_dlink_entry(pos, test_item_t, node);
        TEST_ASSERT_EQUAL_INT(expected[index], entry->value);
        ++index;
    }
    TEST_ASSERT_EQUAL_INT(3, index);
}

static void test_for_each_safe_removes_all_nodes(void)
{
    test_item_t items[4];
    kj_dlink_t head;
    kj_dlink_t *pos;
    kj_dlink_t *next;

    init_items(items, 4);
    kj_dlink_init(&head);
    kj_dlink_add_tail(&items[0].node, &head);
    kj_dlink_add_tail(&items[1].node, &head);
    kj_dlink_add_tail(&items[2].node, &head);
    kj_dlink_add_tail(&items[3].node, &head);

    kj_dlink_for_each_safe(pos, next, &head)
    {
        kj_dlink_del(pos);
    }

    TEST_ASSERT_TRUE(kj_dlink_empty(&head));
}

static void test_for_each_entry_safe_removes_all_nodes(void)
{
    test_item_t items[4];
    kj_dlink_t head;
    test_item_t *pos;
    test_item_t *next;

    init_items(items, 4);
    kj_dlink_init(&head);
    kj_dlink_add_tail(&items[0].node, &head);
    kj_dlink_add_tail(&items[1].node, &head);
    kj_dlink_add_tail(&items[2].node, &head);
    kj_dlink_add_tail(&items[3].node, &head);

    kj_dlink_for_each_entry_safe(pos, next, &head, node)
    {
        kj_dlink_del(&pos->node);
    }

    TEST_ASSERT_TRUE(kj_dlink_empty(&head));
}

static void test_for_each_entry_continue_starts_after_current(void)
{
    static const int expected[] = { 2, 3 };
    test_item_t items[3];
    kj_dlink_t head;
    test_item_t *pos;
    int index = 0;

    init_items(items, 3);
    kj_dlink_init(&head);
    kj_dlink_add_tail(&items[0].node, &head);
    kj_dlink_add_tail(&items[1].node, &head);
    kj_dlink_add_tail(&items[2].node, &head);

    pos = kj_dlink_entry(head.next, test_item_t, node);
    TEST_ASSERT_EQUAL_INT(1, pos->value);

    kj_dlink_for_each_entry_continue(pos, &head, node)
    {
        TEST_ASSERT_EQUAL_INT(expected[index], pos->value);
        ++index;
    }
    TEST_ASSERT_EQUAL_INT(2, index);
}

static void test_entry_macro_returns_containing_struct(void)
{
    test_item_t item;

    init_items(&item, 1);

    TEST_ASSERT_TRUE(&item == kj_dlink_entry(&item.node, test_item_t, node));
}

static void test_single_node_add_and_remove(void)
{
    test_item_t item;
    kj_dlink_t head;

    init_items(&item, 1);
    kj_dlink_init(&head);

    kj_dlink_add_tail(&item.node, &head);
    TEST_ASSERT_FALSE(kj_dlink_empty(&head));
    TEST_ASSERT_TRUE(head.next == &item.node);
    TEST_ASSERT_TRUE(head.prev == &item.node);

    kj_dlink_del(&item.node);
    TEST_ASSERT_TRUE(kj_dlink_empty(&head));
}

static void test_empty_list_iteration_does_nothing(void)
{
    kj_dlink_t head;
    kj_dlink_t *pos;
    int count = 0;

    kj_dlink_init(&head);

    kj_dlink_for_each(pos, &head)
    {
        ++count;
    }
    TEST_ASSERT_EQUAL_INT(0, count);
}

static void test_for_each_entry_type_visits_in_order(void)
{
    static const int expected[] = { 1, 2, 3 };
    test_item_t items[3];
    kj_dlink_t head;
    test_item_t *pos;
    int index = 0;

    init_items(items, 3);
    kj_dlink_init(&head);
    kj_dlink_add_tail(&items[0].node, &head);
    kj_dlink_add_tail(&items[1].node, &head);
    kj_dlink_add_tail(&items[2].node, &head);

    kj_dlink_for_each_entry_type(test_item_t, pos, &head, node)
    {
        TEST_ASSERT_EQUAL_INT(expected[index], pos->value);
        ++index;
    }
    TEST_ASSERT_EQUAL_INT(3, index);
}

static void test_for_each_entry_safe_type_removes_all_nodes(void)
{
    test_item_t items[4];
    kj_dlink_t head;
    test_item_t *pos;
    test_item_t *next;

    init_items(items, 4);
    kj_dlink_init(&head);
    kj_dlink_add_tail(&items[0].node, &head);
    kj_dlink_add_tail(&items[1].node, &head);
    kj_dlink_add_tail(&items[2].node, &head);
    kj_dlink_add_tail(&items[3].node, &head);

    kj_dlink_for_each_entry_safe_type(test_item_t, pos, next, &head, node)
    {
        kj_dlink_del(&pos->node);
    }

    TEST_ASSERT_TRUE(kj_dlink_empty(&head));
}

static void test_for_each_entry_continue_type_starts_after_current(void)
{
    static const int expected[] = { 2, 3 };
    test_item_t items[3];
    kj_dlink_t head;
    test_item_t *pos;
    int index = 0;

    init_items(items, 3);
    kj_dlink_init(&head);
    kj_dlink_add_tail(&items[0].node, &head);
    kj_dlink_add_tail(&items[1].node, &head);
    kj_dlink_add_tail(&items[2].node, &head);

    pos = kj_dlink_entry(head.next, test_item_t, node);
    TEST_ASSERT_EQUAL_INT(1, pos->value);

    kj_dlink_for_each_entry_continue_type(test_item_t, pos, &head, node)
    {
        TEST_ASSERT_EQUAL_INT(expected[index], pos->value);
        ++index;
    }
    TEST_ASSERT_EQUAL_INT(2, index);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_init_makes_empty);
    RUN_TEST(test_head_macro_defines_empty_list);
    RUN_TEST(test_add_tail_preserves_order);
    RUN_TEST(test_add_front_reverses_order);
    RUN_TEST(test_add_to_empty_list);
    RUN_TEST(test_del_middle_keeps_neighbors_linked);
    RUN_TEST(test_del_poisons_removed_node);
    RUN_TEST(test_del_init_leaves_node_as_empty_head);
    RUN_TEST(test_del_all_nodes_makes_list_empty);
    RUN_TEST(test_move_to_front);
    RUN_TEST(test_move_to_tail);
    RUN_TEST(test_splice_inserts_source_at_front);
    RUN_TEST(test_splice_init_empties_source);
    RUN_TEST(test_splice_empty_source_is_noop);
    RUN_TEST(test_for_each_visits_nodes_in_order);
    RUN_TEST(test_for_each_prev_visits_nodes_in_reverse);
    RUN_TEST(test_for_each_safe_removes_all_nodes);
    RUN_TEST(test_for_each_entry_safe_removes_all_nodes);
    RUN_TEST(test_for_each_entry_continue_starts_after_current);
    RUN_TEST(test_entry_macro_returns_containing_struct);
    RUN_TEST(test_single_node_add_and_remove);
    RUN_TEST(test_empty_list_iteration_does_nothing);
    RUN_TEST(test_for_each_entry_type_visits_in_order);
    RUN_TEST(test_for_each_entry_safe_type_removes_all_nodes);
    RUN_TEST(test_for_each_entry_continue_type_starts_after_current);
    return UNITY_END();
}
