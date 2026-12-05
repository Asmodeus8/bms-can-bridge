#include "pylon.h"
#include "unity.h"

static pylon_state_t sample(void)
{
    pylon_state_t s = {0};
    s.cvl = 55.2f;
    s.ccl = 80.0f;
    s.dcl = 100.0f;
    s.dvl = 46.4f;
    s.soc = 87;
    s.soh = 100;
    s.voltage = 53.27f;
    s.current = -12.4f;
    s.temp_c = 27.0f;
    s.protection = PYLON_CELL_OV;
    s.alarm = PYLON_SYSTEM | PYLON_CHARGE_OC;
    s.modules = 1;
    s.charge_enable = true;
    s.discharge_enable = true;
    return s;
}

static void test_exact_bytes(void)
{
    pylon_state_t s = sample();
    can_frame_t f[PYLON_FRAMES];
    TEST_ASSERT_EQUAL(PYLON_FRAMES, pylon_encode(&s, f));

    TEST_ASSERT_EQUAL_HEX32(0x351, f[0].id);
    const uint8_t limits[8] = {0x28, 0x02, 0x20, 0x03, 0xE8, 0x03, 0xD0, 0x01};
    TEST_ASSERT_EQUAL_HEX8_ARRAY(limits, f[0].data, 8);

    TEST_ASSERT_EQUAL_HEX32(0x355, f[1].id);
    TEST_ASSERT_EQUAL(4, f[1].len);
    const uint8_t soc[4] = {87, 0, 100, 0};
    TEST_ASSERT_EQUAL_HEX8_ARRAY(soc, f[1].data, 4);

    const uint8_t meas[6] = {0xCF, 0x14, 0x84, 0xFF, 0x0E, 0x01};
    TEST_ASSERT_EQUAL_HEX8_ARRAY(meas, f[2].data, 6);

    const uint8_t flags[7] = {0x02, 0x00, 0x00, 0x09, 0x01, 'P', 'N'};
    TEST_ASSERT_EQUAL_HEX8_ARRAY(flags, f[3].data, 7);

    TEST_ASSERT_EQUAL_HEX8(0xC0, f[4].data[0]);
    TEST_ASSERT_EQUAL_MEMORY("PYLON   ", f[5].data, 8);
}

static void test_round_trip(void)
{
    pylon_state_t s = sample(), back = {0};
    s.force_charge = true;
    can_frame_t f[PYLON_FRAMES];
    pylon_encode(&s, f);
    TEST_ASSERT_TRUE(pylon_decode(f, PYLON_FRAMES, &back));
    TEST_ASSERT_EQUAL_FLOAT(s.ccl, back.ccl);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, s.voltage, back.voltage);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, s.current, back.current);
    TEST_ASSERT_EQUAL_HEX16(s.alarm, back.alarm);
    TEST_ASSERT_TRUE(back.force_charge);
}

static void test_values_saturate_instead_of_wrapping(void)
{
    pylon_state_t s = sample(), back = {0};
    s.ccl = 5000;
    s.voltage = 400;
    s.soc = -3;
    can_frame_t f[PYLON_FRAMES];
    pylon_encode(&s, f);
    pylon_decode(f, PYLON_FRAMES, &back);
    TEST_ASSERT_EQUAL_FLOAT(3276.7f, back.ccl);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 327.67f, back.voltage);
    TEST_ASSERT_EQUAL_FLOAT(0, back.soc);
}

static void test_decode_needs_all_frames(void)
{
    pylon_state_t s = sample(), back = {0};
    can_frame_t f[PYLON_FRAMES];
    pylon_encode(&s, f);
    TEST_ASSERT_FALSE(pylon_decode(f, 3, &back));
}

void run_pylon_tests(void)
{
    RUN_TEST(test_exact_bytes);
    RUN_TEST(test_round_trip);
    RUN_TEST(test_values_saturate_instead_of_wrapping);
    RUN_TEST(test_decode_needs_all_frames);
}
