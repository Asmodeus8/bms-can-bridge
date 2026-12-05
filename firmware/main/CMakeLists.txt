idf_component_register(SRCS "app_main.c" "can_port.c" "net.c"
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES bmscore esp_driver_twai esp_driver_uart esp_driver_gpio esp_wifi esp_netif
                                     esp_event nvs_flash esp_timer)
