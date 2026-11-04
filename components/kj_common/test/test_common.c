#include <stdint.h>

#include "unity.h"
#include "kj_common.h"

KJ_STATIC_ASSERT(KJ_OK == 0);
KJ_STATIC_ASSERT(KJ_ERR_INTERNAL == 0x01);
KJ_STATIC_ASSERT(KJ_ERR_INVALID_PARAM == 0x05);
KJ_STATIC_ASSERT(KJ_ERR_BUSY == 0x0F);
KJ_STATIC_ASSERT(KJ_ERR_ALREADY_EXISTS == 0x10);
KJ_STATIC_ASSERT(sizeof(kj_ret_t) == 4);

#define KJ_TEST_CONCAT_TARGET   42
#define KJ_TEST_CONCAT_LEFT     KJ_TEST_CONCAT_
#define KJ_TEST_CONCAT_RIGHT    TARGET
#define KJ_TEST_ABC             123
#define KJ_TEST_STRING_VALUE    1234

struct KJ_PACKED kj_test_packed
{
    uint8_t first;
    uint32_t second;
};

KJ_ALIGNED(16) static uint8_t kj_test_aligned_buffer[16];
KJ_SECTION(".kjtest") static uint32_t kj_test_section_value;
KJ_RETENTION static uint32_t kj_test_retention_value;

/* 故意不调用：KJ_ATTR_UNUSED 应消除 -Wunused-function。 */
KJ_ATTR_UNUSED static void kj_test_unused_function(void)
{
}

typedef struct
{
    int id;
    int payload;
} kj_test_container_t;

void setUp(void)
{
}

void tearDown(void)
{
}

static kj_ret_t return_on_fail_success(void)
{
    KJ_RETURN_ON_FAIL(KJ_OK);
    return KJ_ERR_INTERNAL;
}

static kj_ret_t return_on_fail_failure(void)
{
    KJ_RETURN_ON_FAIL(KJ_ERR_TIMEOUT);
    return KJ_OK;
}

static void test_error_code_values(void)
{
    TEST_ASSERT_EQUAL_UINT32(0u, (uint32_t)KJ_OK);
    TEST_ASSERT_EQUAL_UINT32(0x01u, (uint32_t)KJ_ERR_INTERNAL);
    TEST_ASSERT_EQUAL_UINT32(0x05u, (uint32_t)KJ_ERR_INVALID_PARAM);
    TEST_ASSERT_EQUAL_UINT32(0x0Fu, (uint32_t)KJ_ERR_BUSY);
    TEST_ASSERT_EQUAL_UINT32(0x10u, (uint32_t)KJ_ERR_ALREADY_EXISTS);
}

static void test_concat_2_expands_arguments_before_pasting(void)
{
    TEST_ASSERT_EQUAL_INT(42, KJ_CONCAT_2(KJ_TEST_CONCAT_LEFT, KJ_TEST_CONCAT_RIGHT));
}

static void test_concat_3_pastes_three_tokens(void)
{
    TEST_ASSERT_EQUAL_INT(123, KJ_CONCAT_3(KJ_TEST_, AB, C));
}

static void test_stringify_expands_macros(void)
{
    TEST_ASSERT_EQUAL_STRING("1234", KJ_STRINGIFY(KJ_TEST_STRING_VALUE));
    TEST_ASSERT_EQUAL_STRING("42", KJ_STRINGIFY(42));
}

static void test_max_returns_larger_value(void)
{
    TEST_ASSERT_EQUAL_INT(9, KJ_MAX(9, -3));
    TEST_ASSERT_EQUAL_INT(4, KJ_MAX(4, 4));
}

static void test_min_returns_smaller_value(void)
{
    TEST_ASSERT_EQUAL_INT(-3, KJ_MIN(9, -3));
    TEST_ASSERT_EQUAL_INT(4, KJ_MIN(4, 4));
}

static void test_array_size_returns_element_count(void)
{
    int values[7];

    TEST_ASSERT_EQUAL_INT(7, (int)KJ_ARRAY_SIZE(values));
}

static void test_container_of_returns_enclosing_object(void)
{
    kj_test_container_t item = { 7, 99 };
    kj_test_container_t *restored;

    restored = KJ_CONTAINER_OF(&item.payload, kj_test_container_t, payload);

    TEST_ASSERT_TRUE(restored == &item);
    TEST_ASSERT_EQUAL_INT(7, restored->id);
    TEST_ASSERT_EQUAL_INT(99, restored->payload);
}

static void test_unused_evaluates_its_argument(void)
{
    int value = 0;

    KJ_UNUSED(value++);

    TEST_ASSERT_EQUAL_INT(1, value);
}

static void test_static_assert_works_at_block_scope(void)
{
    KJ_STATIC_ASSERT(sizeof(uint8_t) == 1);

    TEST_ASSERT_TRUE(1);
}

static void test_packed_removes_padding(void)
{
    TEST_ASSERT_EQUAL_INT(5, (int)sizeof(struct kj_test_packed));
}

static void test_aligned_sets_declaration_alignment(void)
{
    TEST_ASSERT_EQUAL_UINT32(0u,
        (uint32_t)((uintptr_t)kj_test_aligned_buffer % 16u));
}

static void test_section_and_retention_variables_are_usable(void)
{
    kj_test_section_value = 1u;
    kj_test_retention_value = 2u;

    TEST_ASSERT_EQUAL_UINT32(1u, kj_test_section_value);
    TEST_ASSERT_EQUAL_UINT32(2u, kj_test_retention_value);
}

static void test_return_on_fail_returns_error_code(void)
{
    TEST_ASSERT_EQUAL_UINT32((uint32_t)KJ_ERR_TIMEOUT,
        (uint32_t)return_on_fail_failure());
}

static void test_return_on_fail_continues_on_success(void)
{
    TEST_ASSERT_EQUAL_UINT32((uint32_t)KJ_ERR_INTERNAL,
        (uint32_t)return_on_fail_success());
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_error_code_values);
    RUN_TEST(test_concat_2_expands_arguments_before_pasting);
    RUN_TEST(test_concat_3_pastes_three_tokens);
    RUN_TEST(test_stringify_expands_macros);
    RUN_TEST(test_max_returns_larger_value);
    RUN_TEST(test_min_returns_smaller_value);
    RUN_TEST(test_array_size_returns_element_count);
    RUN_TEST(test_container_of_returns_enclosing_object);
    RUN_TEST(test_unused_evaluates_its_argument);
    RUN_TEST(test_static_assert_works_at_block_scope);
    RUN_TEST(test_packed_removes_padding);
    RUN_TEST(test_aligned_sets_declaration_alignment);
    RUN_TEST(test_section_and_retention_variables_are_usable);
    RUN_TEST(test_return_on_fail_returns_error_code);
    RUN_TEST(test_return_on_fail_continues_on_success);
    return UNITY_END();
}
