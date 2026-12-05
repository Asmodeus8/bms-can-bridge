#pragma once

#include <stdbool.h>
#include <stdint.h>

#define PYLON_ID_LIMITS 0x351
#define PYLON_ID_SOC 0x355
#define PYLON_ID_MEASURE 0x356
#define PYLON_ID_FLAGS 0x359
#define PYLON_ID_REQUEST 0x35C
#define PYLON_ID_NAME 0x35E
#define PYLON_ID_INVERTER 0x305
#define PYLON_FRAMES 6

enum {
    PYLON_CELL_OV = 1u << 1,
    PYLON_CELL_UV = 1u << 2,
    PYLON_OVER_TEMP = 1u << 3,
    PYLON_UNDER_TEMP = 1u << 4,
    PYLON_DISCHARGE_OC = 1u << 7,
    PYLON_CHARGE_OC = 1u << 8,
    PYLON_SYSTEM = 1u << 11,
};

typedef struct {
    uint32_t id;
    uint8_t len;
    uint8_t data[8];
} can_frame_t;

typedef struct {
    float cvl;
    float ccl;
    float dcl;
    float dvl;
    float soc;
    float soh;
    float voltage;
    float current;
    float temp_c;
    uint16_t protection;
    uint16_t alarm;
    uint8_t modules;
    bool charge_enable;
    bool discharge_enable;
    bool force_charge;
    bool full_charge;
} pylon_state_t;

int pylon_encode(const pylon_state_t *s, can_frame_t out[PYLON_FRAMES]);
bool pylon_decode(const can_frame_t *frames, int n, pylon_state_t *s);
