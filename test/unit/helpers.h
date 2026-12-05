#pragma once

#include <stdint.h>
#include <string.h>

#include "daly.h"

static inline void daly_reply(uint8_t cmd, const uint8_t data[8], uint8_t out[DALY_FRAME_LEN])
{
    out[0] = DALY_START;
    out[1] = DALY_BMS_ADDR;
    out[2] = cmd;
    out[3] = 8;
    memcpy(out + 4, data, 8);
    out[12] = daly_checksum(out, 12);
}

static inline void daly_soc_frame(float v, float a, float soc, uint8_t out[DALY_FRAME_LEN])
{
    uint16_t vv = (uint16_t)(v * 10 + 0.5f), aa = (uint16_t)(30000 + (int)(a * 10)), ss = (uint16_t)(soc * 10 + 0.5f);
    uint8_t d[8] = {(uint8_t)(vv >> 8), (uint8_t)vv, (uint8_t)(vv >> 8), (uint8_t)vv, (uint8_t)(aa >> 8), (uint8_t)aa, (uint8_t)(ss >> 8), (uint8_t)ss};
    daly_reply(DALY_CMD_SOC, d, out);
}

static inline void daly_cell_frame(uint16_t hi, uint16_t lo, uint8_t out[DALY_FRAME_LEN])
{
    uint8_t d[8] = {(uint8_t)(hi >> 8), (uint8_t)hi, 3, (uint8_t)(lo >> 8), (uint8_t)lo, 11, 0, 0};
    daly_reply(DALY_CMD_CELL_MINMAX, d, out);
}

static inline void daly_temp_frame(int hi, int lo, uint8_t out[DALY_FRAME_LEN])
{
    uint8_t d[8] = {(uint8_t)(hi + 40), 1, (uint8_t)(lo + 40), 2, 0, 0, 0, 0};
    daly_reply(DALY_CMD_TEMP, d, out);
}

static inline daly_data_t healthy(void)
{
    daly_data_t d = {0};
    d.pack_v = 53.1f;
    d.current_a = 0;
    d.soc = 60;
    d.cell_max_mv = 3320;
    d.cell_min_mv = 3305;
    d.temp_max_c = 28;
    d.temp_min_c = 26;
    d.charge_mos = true;
    d.discharge_mos = true;
    d.have = DALY_HAVE_SOC | DALY_HAVE_CELLS | DALY_HAVE_TEMP | DALY_HAVE_MOS | DALY_HAVE_FAULTS;
    return d;
}
