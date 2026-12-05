#include "net.h"

#include "sdkconfig.h"

#ifdef CONFIG_BRIDGE_MQTT

#include <string.h>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "mqtt_client.h"

static const char *TAG = "net";
static esp_mqtt_client_handle_t s_mqtt;
static esp_timer_handle_t s_retry_timer;
static volatile bool s_connected;
static int s_retry;

static void retry(void *arg)
{
    esp_wifi_connect();
}

static void on_wifi(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (id == WIFI_EVENT_STA_CONNECTED) {
        s_retry = 0;
    } else if (id == WIFI_EVENT_STA_DISCONNECTED) {
        int delay_s = 1 << (s_retry < 5 ? s_retry : 5);
        s_retry++;
        ESP_LOGW(TAG, "wifi lost, retry in %ds", delay_s);
        esp_timer_start_once(s_retry_timer, (uint64_t)delay_s * 1000000);
    }
}

static void on_ip(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    ip_event_got_ip_t *e = data;
    ESP_LOGI(TAG, "got ip " IPSTR, IP2STR(&e->ip_info.ip));
}

static void on_mqtt(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (id == MQTT_EVENT_CONNECTED) {
        s_connected = true;
        ESP_LOGI(TAG, "mqtt connected");
    } else if (id == MQTT_EVENT_DISCONNECTED) {
        s_connected = false;
    }
}

void net_start(void)
{
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_t *netif = esp_netif_create_default_wifi_sta();
    esp_netif_set_hostname(netif, "bms-bridge");
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    const esp_timer_create_args_t targs = {.callback = retry, .name = "wifi_retry"};
    ESP_ERROR_CHECK(esp_timer_create(&targs, &s_retry_timer));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_wifi, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_ip, NULL));
    wifi_config_t wc = {0};
    strlcpy((char *)wc.sta.ssid, CONFIG_BRIDGE_WIFI_SSID, sizeof wc.sta.ssid);
    strlcpy((char *)wc.sta.password, CONFIG_BRIDGE_WIFI_PASS, sizeof wc.sta.password);
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wc));
    ESP_ERROR_CHECK(esp_wifi_start());

    esp_mqtt_client_config_t mc = {
        .broker.address.uri = CONFIG_BRIDGE_MQTT_URI,
        .credentials = {.username = CONFIG_BRIDGE_MQTT_USER, .authentication.password = CONFIG_BRIDGE_MQTT_PASS},
        .session.last_will = {.topic = "bms/bridge/status", .msg = "offline", .qos = 1, .retain = 1},
        .network.reconnect_timeout_ms = 5000,
    };
    s_mqtt = esp_mqtt_client_init(&mc);
    esp_mqtt_client_register_event(s_mqtt, ESP_EVENT_ANY_ID, on_mqtt, NULL);
    esp_mqtt_client_start(s_mqtt);
}

bool net_ready(void)
{
    return s_connected;
}

void net_publish(const char *topic, const char *payload, bool retain)
{
    if (s_connected) esp_mqtt_client_enqueue(s_mqtt, topic, payload, 0, 0, retain, true);
}

#else

void net_start(void) {}

bool net_ready(void)
{
    return false;
}

void net_publish(const char *topic, const char *payload, bool retain)
{
    (void)topic;
    (void)payload;
    (void)retain;
}

#endif
