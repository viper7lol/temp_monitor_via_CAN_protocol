idf_component_register(
    SRCS "main.c" "can_processor.c" "wifi_http_client.c"
    INCLUDE_DIRS "."
    REQUIRES esp_driver_twai esp_driver_gpio esp_wifi esp_netif esp_event nvs_flash esp_http_client esp_timer
)
