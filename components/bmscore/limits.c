#include "limits.h"

#include <string.h>

void limits_default(limits_cfg_t *c, uint8_t cells, float max_charge_a, float max_discharge_a)
{
    *c = (limits_cfg_t){
        .cells = cells,
        .cvl_cell_mv = 3450,
        .dvl_cell_mv = 2900,
        .taper_start_mv = 3400,
        .full_mv = 3550,
        .full_release_mv = 3380,
        .dis_taper_mv = 3050,
        .empty_mv = 2850,
        .empty_release_mv = 3150,
        .max_charge_a = max_charge_a,
        .max_discharge_a = max_discharge_a,
        .ramp_a_per_s = 20.0f,
        .charge_t_min = 0,
        .charge_t_derate = 10,
        .charge_t_max = 45,
        .discharge_t_min = -10,
        .discharge_t_max = 55,
        .cold_charge_factor = 0.2f,
        .force_charge_soc = 5.0f,
        .absorb_current_a = max_charge_a * 0.05f,
        .absorb_margin_v = 0.2f,
        .absorb_ms = 60000,
        .full_release_soc = 95.0f,
        .stale_ms = 5000,
    };
}

static float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static float ramp(float now, float target, float step)
{
    if (target <= now) return target;
    return now + step < target ? now + step : target;
}

static void fault_flags(const daly_data_t *d, uint16_t *prot, uint16_t *alarm)
{
    const uint8_t *f = d->faults;
    if (f[0] & 0x01) *alarm |= PYLON_CELL_OV;
    if (f[0] & 0x02) *prot |= PYLON_CELL_OV;
    if (f[0] & 0x04) *alarm |= PYLON_CELL_UV;
    if (f[0] & 0x08) *prot |= PYLON_CELL_UV;
    if (f[1] & 0x11) *alarm |= PYLON_OVER_TEMP;
    if (f[1] & 0x22) *prot |= PYLON_OVER_TEMP;
    if (f[1] & 0x44) *alarm |= PYLON_UNDER_TEMP;
    if (f[1] & 0x88) *prot |= PYLON_UNDER_TEMP;
    if (f[2] & 0x01) *alarm |= PYLON_CHARGE_OC;
    if (f[2] & 0x02) *prot |= PYLON_CHARGE_OC;
    if (f[2] & 0x04) *alarm |= PYLON_DISCHARGE_OC;
    if (f[2] & 0x08) *prot |= PYLON_DISCHARGE_OC;
    if (f[4] | f[5] | f[6]) *alarm |= PYLON_SYSTEM;
}

void limits_compute(const limits_cfg_t *c, limits_state_t *st, const daly_data_t *d, bool fresh, uint32_t now_ms, pylon_state_t *out)
{
    float dt = st->started ? (float)(uint32_t)(now_ms - st->last_ms) / 1000.0f : 0.0f;
    st->last_ms = now_ms;
    st->started = true;

    memset(out, 0, sizeof(*out));
    out->cvl = c->cells * c->cvl_cell_mv / 1000.0f;
    out->dvl = c->cells * c->dvl_cell_mv / 1000.0f;
    out->soh = 100;
    out->modules = 1;

    if (!fresh) {
        st->ccl = st->dcl = 0;
        out->alarm = PYLON_SYSTEM;
        out->soc = d->soc;
        return;
    }

    out->soc = clampf(d->soc, 0, 100);
    out->voltage = d->pack_v;
    out->current = d->current_a;
    out->temp_c = d->temp_max_c;

    bool at_cvl = d->pack_v >= out->cvl - c->absorb_margin_v && d->current_a >= 0 && d->current_a < c->absorb_current_a;
    if (!st->full_latch && at_cvl) {
        if (!st->absorbing) {
            st->absorbing = true;
            st->absorb_start_ms = now_ms;
        } else if (now_ms - st->absorb_start_ms >= c->absorb_ms) {
            st->full_latch = true;
        }
    } else {
        st->absorbing = false;
    }
    if (d->cell_max_mv >= c->full_mv) st->full_latch = true;
    else if (d->cell_max_mv < c->full_release_mv && d->soc < c->full_release_soc) st->full_latch = false;
    if (d->cell_min_mv <= c->empty_mv) st->empty_latch = true;
    else if (d->cell_min_mv > c->empty_release_mv) st->empty_latch = false;

    float ccl = c->max_charge_a;
    if (st->full_latch) {
        ccl = 0;
    } else if (d->cell_max_mv > c->taper_start_mv) {
        ccl *= clampf((float)(c->full_mv - d->cell_max_mv) / (c->full_mv - c->taper_start_mv), 0, 1);
    }
    if (d->temp_min_c < c->charge_t_min) {
        ccl = 0;
        out->alarm |= PYLON_UNDER_TEMP;
    } else if (d->temp_min_c < c->charge_t_derate) {
        float cap = c->max_charge_a * c->cold_charge_factor;
        if (ccl > cap) ccl = cap;
    }
    if (d->temp_max_c > c->charge_t_max) {
        ccl = 0;
        out->alarm |= PYLON_OVER_TEMP;
    }

    float dcl = c->max_discharge_a;
    if (st->empty_latch) {
        dcl = 0;
    } else if (d->cell_min_mv < c->dis_taper_mv) {
        dcl *= clampf((float)(d->cell_min_mv - c->empty_mv) / (c->dis_taper_mv - c->empty_mv), 0, 1);
    }
    if (d->temp_min_c < c->discharge_t_min) {
        dcl = 0;
        out->protection |= PYLON_UNDER_TEMP;
    }
    if (d->temp_max_c > c->discharge_t_max) {
        dcl = 0;
        out->protection |= PYLON_OVER_TEMP;
    }

    if (d->have & DALY_HAVE_MOS) {
        if (!d->charge_mos) ccl = 0;
        if (!d->discharge_mos) dcl = 0;
    }
    if (d->have & DALY_HAVE_FAULTS) fault_flags(d, &out->protection, &out->alarm);
    if (out->protection & (PYLON_CELL_OV | PYLON_CHARGE_OC)) ccl = 0;
    if (out->protection & (PYLON_CELL_UV | PYLON_DISCHARGE_OC)) dcl = 0;
    if (out->protection & (PYLON_OVER_TEMP | PYLON_UNDER_TEMP)) ccl = dcl = 0;

    st->ccl = ramp(st->ccl, ccl, c->ramp_a_per_s * dt);
    st->dcl = ramp(st->dcl, dcl, c->ramp_a_per_s * dt);
    out->ccl = st->ccl;
    out->dcl = st->dcl;
    out->charge_enable = ccl > 0;
    out->discharge_enable = dcl > 0;
    out->force_charge = out->charge_enable && out->soc < c->force_charge_soc;
}
