#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "daly.h"
#include "pylon.h"

typedef struct {
    uint8_t cells;
    uint16_t cvl_cell_mv;
    uint16_t dvl_cell_mv;
    uint16_t taper_start_mv;
    uint16_t full_mv;
    uint16_t full_release_mv;
    uint16_t dis_taper_mv;
    uint16_t empty_mv;
    uint16_t empty_release_mv;
    float max_charge_a;
    float max_discharge_a;
    float ramp_a_per_s;
    int8_t charge_t_min;
    int8_t charge_t_derate;
    int8_t charge_t_max;
    int8_t discharge_t_min;
    int8_t discharge_t_max;
    float cold_charge_factor;
    float force_charge_soc;
    float absorb_current_a;
    float absorb_margin_v;
    uint32_t absorb_ms;
    float full_release_soc;
    uint32_t stale_ms;
} limits_cfg_t;

typedef struct {
    bool full_latch;
    bool empty_latch;
    bool absorbing;
    uint32_t absorb_start_ms;
    float ccl;
    float dcl;
    uint32_t last_ms;
    bool started;
} limits_state_t;

void limits_default(limits_cfg_t *c, uint8_t cells, float max_charge_a, float max_discharge_a);
void limits_compute(const limits_cfg_t *c, limits_state_t *st, const daly_data_t *d, bool fresh, uint32_t now_ms, pylon_state_t *out);
