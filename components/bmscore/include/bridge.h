#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "daly.h"
#include "limits.h"
#include "pylon.h"

#define BRIDGE_POLL_MS 150
#define BRIDGE_TX_MS 1000
#define BRIDGE_INVERTER_TIMEOUT_MS 10000

typedef struct {
    limits_cfg_t cfg;
    limits_state_t lim;
    daly_data_t bms;
    daly_rx_t rx;
    uint32_t seen_ms[6];
    uint32_t inverter_ms;
    bool inverter_seen;
    uint32_t next_poll_ms;
    uint32_t next_tx_ms;
    uint8_t poll_idx;
    pylon_state_t out;
    uint32_t bms_frames;
    uint32_t tx_cycles;
} bridge_t;

void bridge_init(bridge_t *b, const limits_cfg_t *cfg, uint32_t now_ms);
bool bridge_poll(bridge_t *b, uint32_t now_ms, uint8_t req[DALY_FRAME_LEN]);
void bridge_uart_rx(bridge_t *b, const uint8_t *data, size_t n, uint32_t now_ms);
void bridge_can_rx(bridge_t *b, const can_frame_t *f, uint32_t now_ms);
int bridge_tick(bridge_t *b, uint32_t now_ms, can_frame_t out[PYLON_FRAMES]);
bool bridge_fresh(const bridge_t *b, uint32_t now_ms);
bool bridge_inverter_online(const bridge_t *b, uint32_t now_ms);
int bridge_json(const bridge_t *b, uint32_t now_ms, char *buf, size_t n);
