#include "bridge.h"

#include <stdio.h>
#include <string.h>

static const uint8_t poll_order[] = {DALY_CMD_SOC, DALY_CMD_CELL_MINMAX, DALY_CMD_TEMP, DALY_CMD_MOS, DALY_CMD_FAULTS, DALY_CMD_STATUS};

static int slot(int cmd)
{
    switch (cmd) {
    case DALY_CMD_SOC: return 0;
    case DALY_CMD_CELL_MINMAX: return 1;
    case DALY_CMD_TEMP: return 2;
    case DALY_CMD_MOS: return 3;
    case DALY_CMD_FAULTS: return 4;
    case DALY_CMD_STATUS: return 5;
    default: return -1;
    }
}

static bool due(uint32_t now, uint32_t at)
{
    return (int32_t)(now - at) >= 0;
}

void bridge_init(bridge_t *b, const limits_cfg_t *cfg, uint32_t now_ms)
{
    memset(b, 0, sizeof(*b));
    b->cfg = *cfg;
    b->next_poll_ms = now_ms;
    b->next_tx_ms = now_ms;
}

bool bridge_poll(bridge_t *b, uint32_t now_ms, uint8_t req[DALY_FRAME_LEN])
{
    if (!due(now_ms, b->next_poll_ms)) return false;
    b->next_poll_ms = now_ms + BRIDGE_POLL_MS;
    daly_rx_reset(&b->rx);
    daly_build_request(poll_order[b->poll_idx], req);
    b->poll_idx = (uint8_t)((b->poll_idx + 1) % sizeof(poll_order));
    return true;
}

void bridge_uart_rx(bridge_t *b, const uint8_t *data, size_t n, uint32_t now_ms)
{
    for (size_t i = 0; i < n; i++) {
        int r = daly_rx_push(&b->rx, data[i], &b->bms);
        int s = slot(r);
        if (s >= 0) {
            b->seen_ms[s] = now_ms;
            b->bms_frames++;
        }
    }
}

void bridge_can_rx(bridge_t *b, const can_frame_t *f, uint32_t now_ms)
{
    if (f->id == PYLON_ID_INVERTER) {
        b->inverter_ms = now_ms;
        b->inverter_seen = true;
    }
}

bool bridge_fresh(const bridge_t *b, uint32_t now_ms)
{
    const uint32_t need = DALY_HAVE_SOC | DALY_HAVE_CELLS | DALY_HAVE_TEMP;
    if ((b->bms.have & need) != need) return false;
    for (int s = 0; s < 3; s++) {
        if (now_ms - b->seen_ms[s] > b->cfg.stale_ms) return false;
    }
    return true;
}

bool bridge_inverter_online(const bridge_t *b, uint32_t now_ms)
{
    return b->inverter_seen && now_ms - b->inverter_ms <= BRIDGE_INVERTER_TIMEOUT_MS;
}

int bridge_tick(bridge_t *b, uint32_t now_ms, can_frame_t out[PYLON_FRAMES])
{
    if (!due(now_ms, b->next_tx_ms)) return 0;
    b->next_tx_ms = now_ms + BRIDGE_TX_MS;
    limits_compute(&b->cfg, &b->lim, &b->bms, bridge_fresh(b, now_ms), now_ms, &b->out);
    b->tx_cycles++;
    return pylon_encode(&b->out, out);
}

int bridge_json(const bridge_t *b, uint32_t now_ms, char *buf, size_t n)
{
    const daly_data_t *d = &b->bms;
    const pylon_state_t *o = &b->out;
    return snprintf(buf, n,
                    "{\"soc\":%.1f,\"v\":%.2f,\"i\":%.1f,\"cell_max\":%u,\"cell_min\":%u,\"t_max\":%d,\"t_min\":%d,"
                    "\"ccl\":%.1f,\"dcl\":%.1f,\"cvl\":%.1f,\"dvl\":%.1f,\"prot\":%u,\"alarm\":%u,"
                    "\"charge\":%s,\"discharge\":%s,\"fresh\":%s,\"inverter\":%s,\"bms_frames\":%lu,\"bad_frames\":%lu}",
                    d->soc, d->pack_v, d->current_a, d->cell_max_mv, d->cell_min_mv, d->temp_max_c, d->temp_min_c, o->ccl, o->dcl, o->cvl,
                    o->dvl, o->protection, o->alarm, o->charge_enable ? "true" : "false", o->discharge_enable ? "true" : "false",
                    bridge_fresh(b, now_ms) ? "true" : "false", bridge_inverter_online(b, now_ms) ? "true" : "false",
                    (unsigned long)b->bms_frames, (unsigned long)b->rx.bad_frames);
}
