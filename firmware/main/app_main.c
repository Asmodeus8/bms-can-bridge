#include <stdio.h>

#include "bridge.h"
#include "can_port.h"
#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_log.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "net.h"
#include "nvs_flash.h"
#include "sdkconfig.h"

#define BMS_UART UART_NUM_1
#define TELEMETRY_MS 10000

static const char *TAG = "bridge";
static bridge_t s_bridge;

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static void uart_start(void)
{
    const uart_config_t cfg = {
        .baud_rate = 9600,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    ESP_ERROR_CHECK(uart_driver_install(BMS_UART, 256, 0, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(BMS_UART, &cfg));
    ESP_ERROR_CHECK(uart_set_pin(BMS_UART, CONFIG_BRIDGE_UART_TX_GPIO, CONFIG_BRIDGE_UART_RX_GPIO, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
}

static void led(uint32_t t)
{
#if CONFIG_BRIDGE_LED_GPIO >= 0
    bool fresh = bridge_fresh(&s_bridge, t);
    bool inv = bridge_inverter_online(&s_bridge, t);
    uint32_t period = !fresh ? 200 : (inv ? 2000 : 600);
    gpio_set_level(CONFIG_BRIDGE_LED_GPIO, (t % period) < (fresh && inv ? 100 : period / 2));
#else
    (void)t;
#endif
}

static void publish(uint32_t t)
{
    static char json[512];
    bridge_json(&s_bridge, t, json, sizeof json);
    net_publish("bms/bridge/state", json, false);
#ifdef CONFIG_BRIDGE_MQTT
    if (bridge_fresh(&s_bridge, t)) {
        char soc[32];
        snprintf(soc, sizeof soc, "{\"soc\":%.1f}", s_bridge.bms.soc);
        net_publish(CONFIG_BRIDGE_SOC_TOPIC, soc, true);
    }
    net_publish("bms/bridge/status", "online", true);
#endif
    ESP_LOGI(TAG, "%s can=%s", json, can_port_state());
}

static void bridge_task(void *arg)
{
    ESP_ERROR_CHECK(esp_task_wdt_add(NULL));
    uint32_t next_telemetry = now_ms() + 2000;
    uint8_t buf[64];
    for (;;) {
        esp_task_wdt_reset();
        int n = uart_read_bytes(BMS_UART, buf, sizeof buf, pdMS_TO_TICKS(10));
        uint32_t t = now_ms();
        if (n > 0) bridge_uart_rx(&s_bridge, buf, (size_t)n, t);

        can_frame_t rx;
        while (can_port_receive(&rx)) bridge_can_rx(&s_bridge, &rx, t);

        uint8_t req[DALY_FRAME_LEN];
        if (bridge_poll(&s_bridge, t, req)) uart_write_bytes(BMS_UART, req, sizeof req);

        can_frame_t out[PYLON_FRAMES];
        int frames = bridge_tick(&s_bridge, t, out);
        if (frames && can_port_send_all(out, frames) != ESP_OK) ESP_LOGW(TAG, "can tx failed (%s)", can_port_state());
        can_port_service();

        if ((int32_t)(t - next_telemetry) >= 0) {
            next_telemetry = t + TELEMETRY_MS;
            publish(t);
        }
        led(t);
    }
}

void app_main(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
#if CONFIG_BRIDGE_LED_GPIO >= 0
    gpio_reset_pin(CONFIG_BRIDGE_LED_GPIO);
    gpio_set_direction(CONFIG_BRIDGE_LED_GPIO, GPIO_MODE_OUTPUT);
#endif
    limits_cfg_t cfg;
    limits_default(&cfg, CONFIG_BRIDGE_CELLS, CONFIG_BRIDGE_MAX_CHARGE_A, CONFIG_BRIDGE_MAX_DISCHARGE_A);
    bridge_init(&s_bridge, &cfg, now_ms());
    uart_start();
    ESP_ERROR_CHECK(can_port_start(CONFIG_BRIDGE_TWAI_TX_GPIO, CONFIG_BRIDGE_TWAI_RX_GPIO));
    net_start();
    ESP_LOGI(TAG, "%d cells, %d/%d A", CONFIG_BRIDGE_CELLS, CONFIG_BRIDGE_MAX_CHARGE_A, CONFIG_BRIDGE_MAX_DISCHARGE_A);
    xTaskCreatePinnedToCore(bridge_task, "bridge", 6144, NULL, 6, NULL, 1);
}
