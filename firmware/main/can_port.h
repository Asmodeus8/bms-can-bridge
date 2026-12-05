#pragma once

#include <stdbool.h>

#include "esp_err.h"
#include "pylon.h"

esp_err_t can_port_start(int tx_gpio, int rx_gpio);
bool can_port_receive(can_frame_t *out);
esp_err_t can_port_send_all(const can_frame_t *frames, int n);
void can_port_service(void);
const char *can_port_state(void);
