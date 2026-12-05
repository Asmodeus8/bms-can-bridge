#include "daly.h"

#include <string.h>

static uint16_t be16(const uint8_t *p)
{
    return (uint16_t)((p[0] << 8) | p[1]);
}

static uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

uint8_t daly_checksum(const uint8_t *p, size_t n)
{
    uint8_t sum = 0;
    for (size_t i = 0; i < n; i++) sum += p[i];
    return sum;
}

void daly_build_request(uint8_t cmd, uint8_t out[DALY_FRAME_LEN])
{
    memset(out, 0, DALY_FRAME_LEN);
    out[0] = DALY_START;
    out[1] = DALY_HOST_ADDR;
    out[2] = cmd;
    out[3] = 8;
    out[12] = daly_checksum(out, 12);
}

int daly_parse(const uint8_t *f, size_t len, daly_data_t *d)
{
    if (len != DALY_FRAME_LEN || f[3] != 8) return DALY_ERR_LEN;
    if (f[0] != DALY_START) return DALY_ERR_START;
    if (f[1] != DALY_BMS_ADDR) return DALY_ERR_ADDR;
    if (daly_checksum(f, 12) != f[12]) return DALY_ERR_CHECKSUM;
    const uint8_t *p = f + 4;
    switch (f[2]) {
    case DALY_CMD_SOC: {
        uint16_t v = be16(p), soc = be16(p + 6);
        if (soc > 1000 || v == 0) return DALY_ERR_RANGE;
        d->pack_v = v / 10.0f;
        d->current_a = ((int32_t)be16(p + 4) - 30000) / 10.0f;
        d->soc = soc / 10.0f;
        d->have |= DALY_HAVE_SOC;
        break;
    }
    case DALY_CMD_CELL_MINMAX: {
        uint16_t hi = be16(p), lo = be16(p + 3);
        if (hi < lo || hi > 5000 || lo < 500) return DALY_ERR_RANGE;
        d->cell_max_mv = hi;
        d->cell_max_no = p[2];
        d->cell_min_mv = lo;
        d->cell_min_no = p[5];
        d->have |= DALY_HAVE_CELLS;
        break;
    }
    case DALY_CMD_TEMP:
        if (p[0] < p[2]) return DALY_ERR_RANGE;
        d->temp_max_c = (int8_t)(p[0] - 40);
        d->temp_min_c = (int8_t)(p[2] - 40);
        d->have |= DALY_HAVE_TEMP;
        break;
    case DALY_CMD_MOS:
        d->state = p[0];
        d->charge_mos = p[1] != 0;
        d->discharge_mos = p[2] != 0;
        d->remaining_mah = be32(p + 4);
        d->have |= DALY_HAVE_MOS;
        break;
    case DALY_CMD_STATUS:
        d->cells = p[0];
        d->temp_sensors = p[1];
        d->cycles = be16(p + 5);
        d->have |= DALY_HAVE_STATUS;
        break;
    case DALY_CMD_FAULTS:
        memcpy(d->faults, p, 7);
        d->have |= DALY_HAVE_FAULTS;
        break;
    default:
        return DALY_ERR_CMD;
    }
    return f[2];
}

void daly_rx_reset(daly_rx_t *rx)
{
    rx->len = 0;
}

int daly_rx_push(daly_rx_t *rx, uint8_t byte, daly_data_t *d)
{
    if (rx->len == 0 && byte != DALY_START) return 0;
    rx->buf[rx->len++] = byte;
    if (rx->len < DALY_FRAME_LEN) return 0;
    int r = daly_parse(rx->buf, DALY_FRAME_LEN, d);
    if (r > 0) {
        rx->len = 0;
        return r;
    }
    rx->bad_frames++;
    size_t next = 1;
    while (next < DALY_FRAME_LEN && rx->buf[next] != DALY_START) next++;
    memmove(rx->buf, rx->buf + next, DALY_FRAME_LEN - next);
    rx->len = DALY_FRAME_LEN - next;
    return r;
}
