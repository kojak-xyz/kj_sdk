#include "unity.h"
#include "openfsm.h"
#include <string.h>

enum
{
    ST_A = 0,
    ST_B,
    ST_C,
    ST_TOTAL
};

static int m_a_count;
static int m_b_count;
static int m_c_count;

static void *funct_a(void *arg)
{
    m_a_count++;
    set_next_state((FSM *)arg, ST_B);
    return NULL;
}

static void *funct_b(void *arg)
{
    m_b_count++;
    set_next_state((FSM *)arg, ST_C);
    return NULL;
}

static void *funct_c(void *arg)
{
    m_c_count++;
    set_next_state((FSM *)arg, ST_A);
    return NULL;
}

static Procedure m_procedures[ST_TOTAL] = {funct_a, funct_b, funct_c};

static void init_fsm(FSM *fsm)
{
    memset(fsm, 0, sizeof(*fsm));
    set_procedures(fsm, m_procedures);
    set_default_state(fsm, ST_A);
    reset_state_machine(fsm);
}

void setUp(void)
{
    m_a_count = 0;
    m_b_count = 0;
    m_c_count = 0;
}

void tearDown(void)
{
}

static void test_state_progression(void)
{
    FSM fsm;

    init_fsm(&fsm);

    /* reset 之后、首次 run 之前，当前状态是未定的（-1）。 */
    TEST_ASSERT_EQUAL_INT(-1, get_curr_state(&fsm));
    TEST_ASSERT_EQUAL_INT(ST_A, get_next_state(&fsm));

    TEST_ASSERT_EQUAL_INT(ST_A, run_state_machine_once(&fsm));
    TEST_ASSERT_EQUAL_INT(ST_A, get_curr_state(&fsm));
    TEST_ASSERT_EQUAL_INT(ST_B, get_next_state(&fsm));
    TEST_ASSERT_EQUAL_INT(1, m_a_count);

    TEST_ASSERT_EQUAL_INT(ST_B, run_state_machine_once(&fsm));
    TEST_ASSERT_EQUAL_INT(ST_B, get_curr_state(&fsm));
    TEST_ASSERT_EQUAL_INT(ST_A, get_preview_state(&fsm));
    TEST_ASSERT_EQUAL_INT(ST_C, get_next_state(&fsm));
    TEST_ASSERT_EQUAL_INT(1, m_b_count);

    TEST_ASSERT_EQUAL_INT(ST_C, run_state_machine_once(&fsm));
    TEST_ASSERT_EQUAL_INT(ST_C, get_curr_state(&fsm));
    TEST_ASSERT_EQUAL_INT(ST_A, get_next_state(&fsm));
    TEST_ASSERT_EQUAL_INT(1, m_c_count);
}

static void test_state_queries(void)
{
    FSM fsm;

    init_fsm(&fsm);

    TEST_ASSERT_TRUE(is_curr_state(&fsm, -1));
    TEST_ASSERT_FALSE(is_curr_state(&fsm, ST_B));
    TEST_ASSERT_TRUE(is_next_state(&fsm, ST_A));

    set_next_state(&fsm, ST_B);
    TEST_ASSERT_TRUE(is_next_state(&fsm, ST_B));

    run_state_machine_once(&fsm);
    TEST_ASSERT_TRUE(is_curr_state(&fsm, ST_B));
}

static void test_reset_state_machine(void)
{
    FSM fsm;

    init_fsm(&fsm);

    run_state_machine_once(&fsm);
    run_state_machine_once(&fsm);
    TEST_ASSERT_EQUAL_INT(ST_B, get_curr_state(&fsm));

    reset_state_machine(&fsm);
    TEST_ASSERT_EQUAL_INT(-1, get_curr_state(&fsm));
    TEST_ASSERT_EQUAL_INT(ST_A, get_next_state(&fsm));
}

static void test_error_flags(void)
{
    FSM fsm;
    int err_var = 0;

    init_fsm(&fsm);

    TEST_ASSERT_EQUAL_INT(0, is_fsm_error(&fsm));

    set_err_var(&fsm, &err_var);
    TEST_ASSERT_EQUAL_PTR(&err_var, get_err_var(&fsm));

    TEST_ASSERT_EQUAL_INT(0, set_fsm_error_flag(&fsm));
    TEST_ASSERT_EQUAL_INT(1, is_fsm_error(&fsm));

    TEST_ASSERT_EQUAL_INT(0, clr_fsm_error_flag(&fsm));
    TEST_ASSERT_EQUAL_INT(0, is_fsm_error(&fsm));

    set_fsm_error_flag(&fsm);
    reset_state_machine(&fsm);
    TEST_ASSERT_EQUAL_INT(0, is_fsm_error(&fsm));
}

static void test_null_safety(void)
{
    TEST_ASSERT_EQUAL_INT(-1, run_state_machine_once(NULL));
    TEST_ASSERT_EQUAL_INT(-1, set_fsm_error_flag(NULL));
    TEST_ASSERT_EQUAL_INT(-1, clr_fsm_error_flag(NULL));

    set_err_var(NULL, NULL);
    set_default_state(NULL, ST_A);
    set_next_state(NULL, ST_A);
    reset_state_machine(NULL);
    set_procedures(NULL, m_procedures);
    set_data_entry(NULL, NULL);
}

static void test_data_entry(void)
{
    FSM fsm;
    int data = 42;

    init_fsm(&fsm);
    set_data_entry(&fsm, &data);
    TEST_ASSERT_EQUAL_PTR(&data, get_data_entry(&fsm));
}

int main(void)
{
    UNITY_BEGIN();

    RUN_TEST(test_state_progression);
    RUN_TEST(test_state_queries);
    RUN_TEST(test_reset_state_machine);
    RUN_TEST(test_error_flags);
    RUN_TEST(test_null_safety);
    RUN_TEST(test_data_entry);

    return UNITY_END();
}
