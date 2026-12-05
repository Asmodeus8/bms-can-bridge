#include "pylon.h"

#include <math.h>
#include <string.h>

static int16_t clamp16(float v)
{
    float r = roundf(v);
    if (r > 32767.0f) return 32767;
    if (r < -32768.0f) return -32768;
    return (int16_t)r;
}

static uint16_t clampu16(float v)
{
    float r = roundf(v);
    if (r > 65535.0f) return 65535;
    if (r < 0.0f) return 0;
    return (uint16_t)r;
}

static void le16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)(v >> 8);
}

static uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

static can_frame_t *frame(can_frame_t *f, uint32_t id, uint8_t len)
{
    memset(f, 0, sizeof(*f));
    f->id = id;
    f->len = len;
    return f;
}

int pylon_encode(const pylon_state_t *s, can_frame_t out[PYLON_FRAMES])
{
    can_frame_t *f = frame(&out[0], PYLON_ID_LIMITS, 8);
    le16(f->data, clampu16(s->cvl * 10));
    le16(f->data + 2, (uint16_t)clamp16(s->ccl * 10));
    le16(f->data + 4, (uint16_t)clamp16(s->dcl * 10));
    le16(f->data + 6, clampu16(s->dvl * 10));

    f = frame(&out[1], PYLON_ID_SOC, 4);
    le16(f->data, clampu16(s->soc));
    le16(f->data + 2, clampu16(s->soh));

    f = frame(&out[2], PYLON_ID_MEASURE, 6);
    le16(f->data, (uint16_t)clamp16(s->voltage * 100));
    le16(f->data + 2, (uint16_t)clamp16(s->current * 10));
    le16(f->data + 4, (uint16_t)clamp16(s->temp_c * 10));

    f = frame(&out[3], PYLON_ID_FLAGS, 7);
    le16(f->data, s->protection);
    le16(f->data + 2, s->alarm);
    f->data[4] = s->modules;
    f->data[5] = 'P';
    f->data[6] = 'N';

    f = frame(&out[4], PYLON_ID_REQUEST, 2);
    f->data[0] = (uint8_t)((s->charge_enable ? 0x80 : 0) | (s->discharge_enable ? 0x40 : 0) | (s->force_charge ? 0x20 : 0) |
                           (s->full_charge ? 0x08 : 0));

    f = frame(&out[5], PYLON_ID_NAME, 8);
    memcpy(f->data, "PYLON   ", 8);
    return PYLON_FRAMES;
}

bool pylon_decode(const can_frame_t *frames, int n, pylon_state_t *s)
{
    int seen = 0;
    for (int i = 0; i < n; i++) {
        const uint8_t *d = frames[i].data;
        switch (frames[i].id) {
        case PYLON_ID_LIMITS:
            s->cvl = rd16(d) / 10.0f;
            s->ccl = (int16_t)rd16(d + 2) / 10.0f;
            s->dcl = (int16_t)rd16(d + 4) / 10.0f;
            s->dvl = rd16(d + 6) / 10.0f;
            seen |= 1;
            break;
        case PYLON_ID_SOC:
            s->soc = rd16(d);
            s->soh = rd16(d + 2);
            seen |= 2;
            break;
        case PYLON_ID_MEASURE:
            s->voltage = (int16_t)rd16(d) / 100.0f;
            s->current = (int16_t)rd16(d + 2) / 10.0f;
            s->temp_c = (int16_t)rd16(d + 4) / 10.0f;
            seen |= 4;
            break;
        case PYLON_ID_FLAGS:
            s->protection = rd16(d);
            s->alarm = rd16(d + 2);
            s->modules = d[4];
            seen |= 8;
            break;
        case PYLON_ID_REQUEST:
            s->charge_enable = d[0] & 0x80;
            s->discharge_enable = d[0] & 0x40;
            s->force_charge = d[0] & 0x20;
            s->full_charge = d[0] & 0x08;
            seen |= 16;
            break;
        default:
            break;
        }
    }
    return seen == 31;
}
