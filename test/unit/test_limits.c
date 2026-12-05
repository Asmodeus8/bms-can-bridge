#include "helpers.h"
#include "limits.h"
#include "unity.h"

static limits_cfg_t cfg;
static limits_state_t st;
static pylon_state_t out;

static void reset(void)
{
    limits_default(&cfg, 16, 100, 120);
    memset(&st, 0, sizeof st);
}

static void settle(const daly_data_t *d)
{
    for (uint32_t t = 0; t <= 20000; t += 1000) limits_compute(&cfg, &st, d, true, t, &out);
}

static void test_healthy_pack_gets_full_limits(void)
{
    reset();
    daly_data_t d = healthy();
    settle(&d);
    TEST_ASSERT_EQUAL_FLOAT(100, out.ccl);
    TEST_ASSERT_EQUAL_FLOAT(120, out.dcl);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 55.2f, out.cvl);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 46.4f, out.dvl);
    TEST_ASSERT_TRUE(out.charge_enable && out.discharge_enable);
    TEST_ASSERT_EQUAL_HEX16(0, out.protection | out.alarm);
}

static void test_limits_ramp_up_but_drop_instantly(void)
{
    reset();
    daly_data_t d = healthy();
    limits_compute(&cfg, &st, &d, true, 0, &out);
    TEST_ASSERT_EQUAL_FLOAT(0, out.ccl);
    limits_compute(&cfg, &st, &d, true, 1000, &out);
    TEST_ASSERT_EQUAL_FLOAT(20, out.ccl);
    limits_compute(&cfg, &st, &d, true, 2000, &out);
    TEST_ASSERT_EQUAL_FLOAT(40, out.ccl);
    d.temp_max_c = 50;
    limits_compute(&cfg, &st, &d, true, 3000, &out);
    TEST_ASSERT_EQUAL_FLOAT(0, out.ccl);
}

static void test_charge_tapers_near_full(void)
{
    reset();
    daly_data_t d = healthy();
    d.cell_max_mv = 3475;
    settle(&d);
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 50, out.ccl);
    d.cell_max_mv = 3530;
    settle(&d);
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 13.3f, out.ccl);
}

static void test_full_latch_has_hysteresis(void)
{
    reset();
    daly_data_t d = healthy();
    d.cell_max_mv = 3551;
    settle(&d);
    TEST_ASSERT_EQUAL_FLOAT(0, out.ccl);
    TEST_ASSERT_FALSE(out.charge_enable);
    d.cell_max_mv = 3420;
    settle(&d);
    TEST_ASSERT_EQUAL_FLOAT(0, out.ccl);
    d.cell_max_mv = 3370;
    settle(&d);
    TEST_ASSERT_EQUAL_FLOAT(100, out.ccl);
}

static void test_absorption_ends_the_charge(void)
{
    reset();
    daly_data_t d = healthy();
    d.pack_v = 55.15f;
    d.cell_max_mv = 3460;
    d.soc = 99;
    d.current_a = 30;
    settle(&d);
    TEST_ASSERT_TRUE(out.ccl > 0);
    d.current_a = 3;
    for (uint32_t t = 21000; t <= 80000; t += 1000) limits_compute(&cfg, &st, &d, true, t, &out);
    TEST_ASSERT_TRUE(out.ccl > 0);
    limits_compute(&cfg, &st, &d, true, 81000, &out);
    TEST_ASSERT_EQUAL_FLOAT(0, out.ccl);
    TEST_ASSERT_FALSE(out.charge_enable);
    d.pack_v = 53.6f;
    d.current_a = -10;
    d.cell_max_mv = 3350;
    d.soc = 97;
    limits_compute(&cfg, &st, &d, true, 82000, &out);
    TEST_ASSERT_EQUAL_FLOAT(0, out.ccl);
    d.soc = 94;
    limits_compute(&cfg, &st, &d, true, 83000, &out);
    TEST_ASSERT_TRUE(out.charge_enable);
}

static void test_absorption_timer_resets_if_current_rises(void)
{
    reset();
    daly_data_t d = healthy();
    d.pack_v = 55.15f;
    d.soc = 99;
    d.current_a = 3;
    settle(&d);
    d.current_a = 20;
    limits_compute(&cfg, &st, &d, true, 21000, &out);
    d.current_a = 3;
    for (uint32_t t = 22000; t <= 80000; t += 1000) limits_compute(&cfg, &st, &d, true, t, &out);
    TEST_ASSERT_TRUE(out.charge_enable);
}

static void test_discharge_tapers_and_latches_empty(void)
{
    reset();
    daly_data_t d = healthy();
    d.cell_min_mv = 2950;
    d.cell_max_mv = 2990;
    settle(&d);
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 60, out.dcl);
    d.cell_min_mv = 2840;
    settle(&d);
    TEST_ASSERT_EQUAL_FLOAT(0, out.dcl);
    d.cell_min_mv = 3100;
    settle(&d);
    TEST_ASSERT_EQUAL_FLOAT(0, out.dcl);
    d.cell_min_mv = 3200;
    d.cell_max_mv = 3210;
    settle(&d);
    TEST_ASSERT_EQUAL_FLOAT(120, out.dcl);
}

static void test_temperature_windows(void)
{
    reset();
    daly_data_t d = healthy();
    d.temp_min_c = 5;
    settle(&d);
    TEST_ASSERT_EQUAL_FLOAT(20, out.ccl);
    TEST_ASSERT_EQUAL_FLOAT(120, out.dcl);
    d.temp_min_c = -2;
    settle(&d);
    TEST_ASSERT_EQUAL_FLOAT(0, out.ccl);
    TEST_ASSERT_EQUAL_FLOAT(120, out.dcl);
    TEST_ASSERT_BITS_HIGH(PYLON_UNDER_TEMP, out.alarm);
    d.temp_min_c = -15;
    settle(&d);
    TEST_ASSERT_EQUAL_FLOAT(0, out.dcl);
    TEST_ASSERT_BITS_HIGH(PYLON_UNDER_TEMP, out.protection);
    d = healthy();
    d.temp_max_c = 58;
    settle(&d);
    TEST_ASSERT_EQUAL_FLOAT(0, out.ccl);
    TEST_ASSERT_EQUAL_FLOAT(0, out.dcl);
}

static void test_bms_faults_map_to_pylon_flags(void)
{
    reset();
    daly_data_t d = healthy();
    d.faults[0] = 0x02;
    settle(&d);
    TEST_ASSERT_BITS_HIGH(PYLON_CELL_OV, out.protection);
    TEST_ASSERT_EQUAL_FLOAT(0, out.ccl);
    TEST_ASSERT_EQUAL_FLOAT(120, out.dcl);
    d = healthy();
    d.faults[2] = 0x04;
    d.faults[5] = 0x10;
    settle(&d);
    TEST_ASSERT_BITS_HIGH(PYLON_DISCHARGE_OC | PYLON_SYSTEM, out.alarm);
    TEST_ASSERT_EQUAL_FLOAT(120, out.dcl);
    d.faults[2] = 0x08;
    settle(&d);
    TEST_ASSERT_EQUAL_FLOAT(0, out.dcl);
}

static void test_mosfets_off_block_current(void)
{
    reset();
    daly_data_t d = healthy();
    d.charge_mos = false;
    settle(&d);
    TEST_ASSERT_EQUAL_FLOAT(0, out.ccl);
    TEST_ASSERT_EQUAL_FLOAT(120, out.dcl);
}

static void test_stale_data_zeroes_everything(void)
{
    reset();
    daly_data_t d = healthy();
    settle(&d);
    limits_compute(&cfg, &st, &d, false, 21000, &out);
    TEST_ASSERT_EQUAL_FLOAT(0, out.ccl);
    TEST_ASSERT_EQUAL_FLOAT(0, out.dcl);
    TEST_ASSERT_FALSE(out.charge_enable || out.discharge_enable);
    TEST_ASSERT_BITS_HIGH(PYLON_SYSTEM, out.alarm);
    limits_compute(&cfg, &st, &d, true, 22000, &out);
    TEST_ASSERT_EQUAL_FLOAT(20, out.ccl);
}

static void test_force_charge_when_nearly_empty(void)
{
    reset();
    daly_data_t d = healthy();
    d.soc = 3;
    settle(&d);
    TEST_ASSERT_TRUE(out.force_charge);
    d.charge_mos = false;
    settle(&d);
    TEST_ASSERT_FALSE(out.force_charge);
}

void run_limits_tests(void)
{
    RUN_TEST(test_healthy_pack_gets_full_limits);
    RUN_TEST(test_limits_ramp_up_but_drop_instantly);
    RUN_TEST(test_charge_tapers_near_full);
    RUN_TEST(test_full_latch_has_hysteresis);
    RUN_TEST(test_absorption_ends_the_charge);
    RUN_TEST(test_absorption_timer_resets_if_current_rises);
    RUN_TEST(test_discharge_tapers_and_latches_empty);
    RUN_TEST(test_temperature_windows);
    RUN_TEST(test_bms_faults_map_to_pylon_flags);
    RUN_TEST(test_mosfets_off_block_current);
    RUN_TEST(test_stale_data_zeroes_everything);
    RUN_TEST(test_force_charge_when_nearly_empty);
}
