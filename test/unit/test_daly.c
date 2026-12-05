#include "daly.h"
#include "helpers.h"
#include "unity.h"

static void test_request_frame(void)
{
    uint8_t f[DALY_FRAME_LEN];
    daly_build_request(DALY_CMD_SOC, f);
    const uint8_t expect[DALY_FRAME_LEN] = {0xA5, 0x40, 0x90, 0x08, 0, 0, 0, 0, 0, 0, 0, 0, 0x7D};
    TEST_ASSERT_EQUAL_HEX8_ARRAY(expect, f, DALY_FRAME_LEN);
}

static void test_parse_soc_frame(void)
{
    const uint8_t f[DALY_FRAME_LEN] = {0xA5, 0x01, 0x90, 0x08, 0x02, 0x14, 0x00, 0x00, 0x75, 0x3A, 0x02, 0x6C, 0x00};
    uint8_t ff[DALY_FRAME_LEN];
    memcpy(ff, f, sizeof ff);
    ff[12] = daly_checksum(ff, 12);
    daly_data_t d = {0};
    TEST_ASSERT_EQUAL(DALY_CMD_SOC, daly_parse(ff, DALY_FRAME_LEN, &d));
    TEST_ASSERT_EQUAL_FLOAT(53.2f, d.pack_v);
    TEST_ASSERT_EQUAL_FLOAT(1.0f, d.current_a);
    TEST_ASSERT_EQUAL_FLOAT(62.0f, d.soc);
}

static void test_discharge_current_is_negative(void)
{
    uint8_t f[DALY_FRAME_LEN];
    daly_soc_frame(51.2f, -42.5f, 40, f);
    daly_data_t d = {0};
    TEST_ASSERT_EQUAL(DALY_CMD_SOC, daly_parse(f, DALY_FRAME_LEN, &d));
    TEST_ASSERT_FLOAT_WITHIN(0.05f, -42.5f, d.current_a);
}

static void test_cells_temps_mos_status_faults(void)
{
    uint8_t f[DALY_FRAME_LEN];
    daly_data_t d = {0};
    daly_cell_frame(3412, 3388, f);
    TEST_ASSERT_EQUAL(DALY_CMD_CELL_MINMAX, daly_parse(f, DALY_FRAME_LEN, &d));
    TEST_ASSERT_EQUAL_UINT16(3412, d.cell_max_mv);
    TEST_ASSERT_EQUAL_UINT8(11, d.cell_min_no);
    daly_temp_frame(31, -5, f);
    TEST_ASSERT_EQUAL(DALY_CMD_TEMP, daly_parse(f, DALY_FRAME_LEN, &d));
    TEST_ASSERT_EQUAL_INT8(31, d.temp_max_c);
    TEST_ASSERT_EQUAL_INT8(-5, d.temp_min_c);
    const uint8_t mos[8] = {1, 1, 0, 200, 0x00, 0x01, 0x86, 0xA0};
    daly_reply(DALY_CMD_MOS, mos, f);
    TEST_ASSERT_EQUAL(DALY_CMD_MOS, daly_parse(f, DALY_FRAME_LEN, &d));
    TEST_ASSERT_TRUE(d.charge_mos);
    TEST_ASSERT_FALSE(d.discharge_mos);
    TEST_ASSERT_EQUAL_UINT32(100000, d.remaining_mah);
    const uint8_t st[8] = {16, 2, 0, 0, 0, 0x01, 0x2C, 0};
    daly_reply(DALY_CMD_STATUS, st, f);
    TEST_ASSERT_EQUAL(DALY_CMD_STATUS, daly_parse(f, DALY_FRAME_LEN, &d));
    TEST_ASSERT_EQUAL_UINT8(16, d.cells);
    TEST_ASSERT_EQUAL_UINT16(300, d.cycles);
    const uint8_t fl[8] = {0x02, 0, 0, 0, 0, 0, 0, 0};
    daly_reply(DALY_CMD_FAULTS, fl, f);
    TEST_ASSERT_EQUAL(DALY_CMD_FAULTS, daly_parse(f, DALY_FRAME_LEN, &d));
    TEST_ASSERT_EQUAL_HEX8(0x02, d.faults[0]);
    TEST_ASSERT_EQUAL_HEX32(DALY_HAVE_CELLS | DALY_HAVE_TEMP | DALY_HAVE_MOS | DALY_HAVE_STATUS | DALY_HAVE_FAULTS, d.have);
}

static void test_rejects_bad_frames(void)
{
    uint8_t f[DALY_FRAME_LEN];
    daly_data_t d = {0};
    daly_soc_frame(53, 0, 50, f);
    f[12] ^= 1;
    TEST_ASSERT_EQUAL(DALY_ERR_CHECKSUM, daly_parse(f, DALY_FRAME_LEN, &d));
    daly_soc_frame(53, 0, 50, f);
    f[1] = 0x40;
    f[12] = daly_checksum(f, 12);
    TEST_ASSERT_EQUAL(DALY_ERR_ADDR, daly_parse(f, DALY_FRAME_LEN, &d));
    daly_soc_frame(53, 0, 50, f);
    TEST_ASSERT_EQUAL(DALY_ERR_LEN, daly_parse(f, 12, &d));
    daly_cell_frame(3300, 3400, f);
    TEST_ASSERT_EQUAL(DALY_ERR_RANGE, daly_parse(f, DALY_FRAME_LEN, &d));
    const uint8_t soc_over[8] = {0x02, 0x14, 0, 0, 0x75, 0x30, 0x03, 0xE9};
    daly_reply(DALY_CMD_SOC, soc_over, f);
    TEST_ASSERT_EQUAL(DALY_ERR_RANGE, daly_parse(f, DALY_FRAME_LEN, &d));
    TEST_ASSERT_EQUAL_HEX32(0, d.have);
}

static void test_stream_resyncs_after_garbage(void)
{
    daly_rx_t rx = {0};
    daly_data_t d = {0};
    uint8_t good[DALY_FRAME_LEN], bad[DALY_FRAME_LEN];
    daly_soc_frame(52.8f, 3.2f, 71.5f, good);
    memcpy(bad, good, sizeof bad);
    bad[7] ^= 0x55;
    uint8_t stream[3 + 2 * DALY_FRAME_LEN] = {0x00, 0xFF, 0x13};
    memcpy(stream + 3, bad, DALY_FRAME_LEN);
    memcpy(stream + 3 + DALY_FRAME_LEN, good, DALY_FRAME_LEN);
    int got = 0;
    for (size_t i = 0; i < sizeof stream; i++) {
        if (daly_rx_push(&rx, stream[i], &d) == DALY_CMD_SOC) got++;
    }
    TEST_ASSERT_EQUAL(1, got);
    TEST_ASSERT_EQUAL_UINT32(1, rx.bad_frames);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 71.5f, d.soc);
}

static void test_frame_with_a5_inside_payload(void)
{
    daly_rx_t rx = {0};
    daly_data_t d = {0};
    uint8_t f[DALY_FRAME_LEN];
    daly_cell_frame(0x0DA5, 0x0CA5, f);
    int r = 0;
    for (int i = 0; i < DALY_FRAME_LEN; i++) r = daly_rx_push(&rx, f[i], &d);
    TEST_ASSERT_EQUAL(DALY_CMD_CELL_MINMAX, r);
    TEST_ASSERT_EQUAL_UINT16(0x0DA5, d.cell_max_mv);
}

void run_daly_tests(void)
{
    RUN_TEST(test_request_frame);
    RUN_TEST(test_parse_soc_frame);
    RUN_TEST(test_discharge_current_is_negative);
    RUN_TEST(test_cells_temps_mos_status_faults);
    RUN_TEST(test_rejects_bad_frames);
    RUN_TEST(test_stream_resyncs_after_garbage);
    RUN_TEST(test_frame_with_a5_inside_payload);
}
