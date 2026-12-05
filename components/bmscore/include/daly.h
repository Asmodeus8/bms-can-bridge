#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define DALY_FRAME_LEN 13
#define DALY_START 0xA5
#define DALY_HOST_ADDR 0x40
#define DALY_BMS_ADDR 0x01

enum {
    DALY_CMD_SOC = 0x90,
    DALY_CMD_CELL_MINMAX = 0x91,
    DALY_CMD_TEMP = 0x92,
    DALY_CMD_MOS = 0x93,
    DALY_CMD_STATUS = 0x94,
    DALY_CMD_FAULTS = 0x98,
};

enum {
    DALY_HAVE_SOC = 1u << 0,
    DALY_HAVE_CELLS = 1u << 1,
    DALY_HAVE_TEMP = 1u << 2,
    DALY_HAVE_MOS = 1u << 3,
    DALY_HAVE_STATUS = 1u << 4,
    DALY_HAVE_FAULTS = 1u << 5,
};

enum {
    DALY_ERR_LEN = -1,
    DALY_ERR_START = -2,
    DALY_ERR_ADDR = -3,
    DALY_ERR_CHECKSUM = -4,
    DALY_ERR_CMD = -5,
    DALY_ERR_RANGE = -6,
};

typedef struct {
    float pack_v;
    float current_a;
    float soc;
    uint16_t cell_max_mv;
    uint16_t cell_min_mv;
    uint8_t cell_max_no;
    uint8_t cell_min_no;
    int8_t temp_max_c;
    int8_t temp_min_c;
    uint8_t state;
    bool charge_mos;
    bool discharge_mos;
    uint32_t remaining_mah;
    uint8_t cells;
    uint8_t temp_sensors;
    uint16_t cycles;
    uint8_t faults[7];
    uint32_t have;
} daly_data_t;

typedef struct {
    uint8_t buf[DALY_FRAME_LEN];
    size_t len;
    uint32_t bad_frames;
} daly_rx_t;

uint8_t daly_checksum(const uint8_t *p, size_t n);
void daly_build_request(uint8_t cmd, uint8_t out[DALY_FRAME_LEN]);
int daly_parse(const uint8_t *frame, size_t len, daly_data_t *d);
void daly_rx_reset(daly_rx_t *rx);
int daly_rx_push(daly_rx_t *rx, uint8_t byte, daly_data_t *d);
