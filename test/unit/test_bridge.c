#include <stdio.h>

#include "bridge.h"
#include "helpers.h"
#include "unity.h"

static bridge_t b;

static void start(void)
{
    limits_cfg_t c;
    limits_default(&c, 16, 100, 120);
    bridge_init(&b, &c, 0);
}

static void feed_all(uint32_t t)
{
    uint8_t f[DALY_FRAME_LEN];
    daly_soc_frame(53.2f, 10, 64, f);
    bridge_uart_rx(&b, f, sizeof f, t);
    daly_cell_frame(3330, 3310, f);
    bridge_uart_rx(&b, f, sizeof f, t);
    daly_temp_frame(29, 27, f);
    bridge_uart_rx(&b, f, sizeof f, t);
}

static void test_polls_every_command_in_turn(void)
{
    start();
    uint8_t req[DALY_FRAME_LEN];
    uint8_t seen[6] = {0};
    int n = 0;
    for (uint32_t t = 0; t < 900; t += 10) {
        if (bridge_poll(&b, t, req)) seen[n++] = req[2];
    }
    TEST_ASSERT_EQUAL(6, n);
    const uint8_t order[6] = {0x90, 0x91, 0x92, 0x93, 0x98, 0x94};
    TEST_ASSERT_EQUAL_HEX8_ARRAY(order, seen, 6);
}

static void test_sends_six_frames_once_per_second(void)
{
    start();
    can_frame_t f[PYLON_FRAMES];
    int bursts = 0;
    for (uint32_t t = 0; t < 5000; t += 50) {
        if (bridge_tick(&b, t, f)) bursts++;
    }
    TEST_ASSERT_EQUAL(5, bursts);
}

static void test_no_bms_means_no_current_allowed(void)
{
    start();
    can_frame_t f[PYLON_FRAMES];
    bridge_tick(&b, 0, f);
    TEST_ASSERT_FALSE(bridge_fresh(&b, 0));
    TEST_ASSERT_EQUAL_FLOAT(0, b.out.ccl);
    TEST_ASSERT_BITS_HIGH(PYLON_SYSTEM, b.out.alarm);
}

static void test_goes_stale_after_five_seconds(void)
{
    start();
    feed_all(1000);
    TEST_ASSERT_TRUE(bridge_fresh(&b, 6000));
    TEST_ASSERT_FALSE(bridge_fresh(&b, 6001));
}

static void test_inverter_heartbeat(void)
{
    start();
    TEST_ASSERT_FALSE(bridge_inverter_online(&b, 0));
    can_frame_t hb = {.id = PYLON_ID_INVERTER, .len = 8};
    bridge_can_rx(&b, &hb, 500);
    TEST_ASSERT_TRUE(bridge_inverter_online(&b, 10500));
    TEST_ASSERT_FALSE(bridge_inverter_online(&b, 10501));
}

static void test_timer_wraparound(void)
{
    limits_cfg_t c;
    limits_default(&c, 16, 100, 120);
    uint32_t t0 = 0xFFFFF000u;
    bridge_init(&b, &c, t0);
    feed_all(t0);
    can_frame_t f[PYLON_FRAMES];
    int bursts = 0;
    for (uint32_t i = 0; i < 6000; i += 50) {
        uint32_t t = t0 + i;
        if (i % 1000 == 0) feed_all(t);
        if (bridge_tick(&b, t, f)) bursts++;
    }
    TEST_ASSERT_EQUAL(6, bursts);
    TEST_ASSERT_TRUE(bridge_fresh(&b, t0 + 6000));
    TEST_ASSERT_EQUAL_FLOAT(100, b.out.ccl);
}

static void test_json_telemetry(void)
{
    start();
    feed_all(0);
    can_frame_t f[PYLON_FRAMES];
    bridge_tick(&b, 0, f);
    char buf[512];
    int n = bridge_json(&b, 0, buf, sizeof buf);
    TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof buf);
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"soc\":64.0"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"cell_max\":3330"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"fresh\":true"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"inverter\":false"));
}

void run_bridge_tests(void)
{
    RUN_TEST(test_polls_every_command_in_turn);
    RUN_TEST(test_sends_six_frames_once_per_second);
    RUN_TEST(test_no_bms_means_no_current_allowed);
    RUN_TEST(test_goes_stale_after_five_seconds);
    RUN_TEST(test_inverter_heartbeat);
    RUN_TEST(test_timer_wraparound);
    RUN_TEST(test_json_telemetry);
}
