#include "can_port.h"

#include <string.h>

#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_twai.h"
#include "esp_twai_onchip.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

static const char *TAG = "can";
static twai_node_handle_t s_node;
static QueueHandle_t s_rx;
static volatile twai_error_state_t s_state = TWAI_ERROR_ACTIVE;
static uint8_t s_tx_buf[PYLON_FRAMES][8];
static twai_frame_t s_tx[PYLON_FRAMES];
static int64_t s_last_recover_us;

static bool IRAM_ATTR on_rx(twai_node_handle_t node, const twai_rx_done_event_data_t *e, void *ctx)
{
    uint8_t buf[8];
    twai_frame_t f = {.buffer = buf, .buffer_len = sizeof buf};
    if (twai_node_receive_from_isr(node, &f) != ESP_OK || f.header.ide || f.header.rtr) return false;
    can_frame_t out = {.id = f.header.id, .len = (uint8_t)(f.header.dlc > 8 ? 8 : f.header.dlc)};
    memcpy(out.data, buf, out.len);
    BaseType_t woken = pdFALSE;
    xQueueSendFromISR(s_rx, &out, &woken);
    return woken == pdTRUE;
}

static bool IRAM_ATTR on_state(twai_node_handle_t node, const twai_state_change_event_data_t *e, void *ctx)
{
    s_state = e->new_sta;
    return false;
}

esp_err_t can_port_start(int tx_gpio, int rx_gpio)
{
    s_rx = xQueueCreate(16, sizeof(can_frame_t));
    twai_onchip_node_config_t cfg = {
        .io_cfg = {.tx = tx_gpio, .rx = rx_gpio, .quanta_clk_out = -1, .bus_off_indicator = -1},
        .bit_timing = {.bitrate = 500000},
        .fail_retry_cnt = 3,
        .tx_queue_depth = PYLON_FRAMES + 2,
    };
    ESP_RETURN_ON_ERROR(twai_new_node_onchip(&cfg, &s_node), TAG, "new node");
    twai_event_callbacks_t cbs = {.on_rx_done = on_rx, .on_state_change = on_state};
    ESP_RETURN_ON_ERROR(twai_node_register_event_callbacks(s_node, &cbs, NULL), TAG, "callbacks");
    ESP_LOGI(TAG, "500 kbit/s on tx=%d rx=%d", tx_gpio, rx_gpio);
    return twai_node_enable(s_node);
}

bool can_port_receive(can_frame_t *out)
{
    return xQueueReceive(s_rx, out, 0) == pdTRUE;
}

esp_err_t can_port_send_all(const can_frame_t *frames, int n)
{
    if (s_state == TWAI_ERROR_BUS_OFF) return ESP_ERR_INVALID_STATE;
    twai_node_transmit_wait_all_done(s_node, 50);
    esp_err_t err = ESP_OK;
    for (int i = 0; i < n && i < PYLON_FRAMES; i++) {
        memcpy(s_tx_buf[i], frames[i].data, 8);
        s_tx[i] = (twai_frame_t){.header = {.id = frames[i].id, .dlc = frames[i].len}, .buffer = s_tx_buf[i], .buffer_len = frames[i].len};
        esp_err_t e = twai_node_transmit(s_node, &s_tx[i], 0);
        if (e != ESP_OK) err = e;
    }
    return err;
}

void can_port_service(void)
{
    if (s_state != TWAI_ERROR_BUS_OFF) return;
    int64_t now = esp_timer_get_time();
    if (now - s_last_recover_us < 2000000) return;
    s_last_recover_us = now;
    ESP_LOGW(TAG, "bus off, recovering");
    twai_node_recover(s_node);
}

const char *can_port_state(void)
{
    switch (s_state) {
    case TWAI_ERROR_ACTIVE: return "active";
    case TWAI_ERROR_WARNING: return "warning";
    case TWAI_ERROR_PASSIVE: return "passive";
    default: return "bus-off";
    }
}
